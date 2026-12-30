// Skate 2 multiplayer session transport, protocol version 2.
//
// Derived from Project Session (SSTGxf, MIT) session.hpp: the same UDP
// hello/welcome/pose/leave state machine, room filtering, sender/sequence
// replay rules, 250 ms join retry, ~30 Hz pose pacing and 5 s inactivity
// timeout. The wire format is extended with authentication and encryption:
//
//   bytes  0..19  plaintext big-endian header:
//                  version, room, sender, type, sequence
//   bytes 20..35  HMAC-SHA256 tag (first 16 bytes) over header + ciphertext
//   bytes 36..51  ChaCha20-encrypted payload (4 big-endian words)
//
// Keys come from DeriveKeys(passphrase, room): a wrong passphrase or wrong
// room produces invalid tags, so foreign packets are dropped exactly like a
// version or room mismatch. The sequence number doubles as the ChaCha20 block
// counter, so every packet uses a fresh keystream and replays are rejected by
// the monotonic-sequence rule.
//
// Include <winsock2.h> (and <ws2tcpip.h>) BEFORE this header on Windows.
#pragma once
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <unistd.h>
#endif

#include "mp_crypto.h"

#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <optional>
#include <stdexcept>
#include <string>

namespace mp {

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
using Time = Clock::time_point;
using Pose = std::array<float, 4>;  // x, y, z, yaw in radians

constexpr uint32_t kVersion = 0x50530002;  // "PS" v2 (v1 was the 36-byte test protocol)
constexpr size_t kHeaderBytes = 20;
constexpr size_t kTagBytes = 16;
constexpr size_t kPayloadBytes = 16;
constexpr size_t kPacketBytes = kHeaderBytes + kTagBytes + kPayloadBytes;
constexpr size_t kWireWords = kPacketBytes / 4;  // 13

enum class State { waiting, joining, connected, closed, timed_out };
enum Kind : uint32_t { hello = 1, welcome, pose, leave };

class Peer {
 public:
  struct Config {
    const char* bind_ip = nullptr;      // explicit local IPv4
    uint16_t port = 0;                  // 0 picks an ephemeral port
    uint32_t room = 0;
    uint32_t local_id = 0;              // nonzero, unique in the room
    std::string passphrase;             // shared secret; empty disables encryption? no: required
    const char* destination = nullptr;  // host IPv4 for joiners; null = host
    uint16_t target_port = 0;
    Time now = Clock::now();
  };

  explicit Peer(const Config& config) {
    // bind_ip may be 0.0.0.0 (INADDR_ANY) for a host listening on all
    // interfaces; join destinations must still name a concrete address.
    if (!config.bind_ip ||
        inet_pton(AF_INET, config.bind_ip, &bind_addr_) != 1 ||
        !config.room || !config.local_id)
      throw std::invalid_argument("Invalid session settings");
    room_ = config.room;
    local_id_ = config.local_id;
    keys_ = DeriveKeys(config.passphrase, config.room);
    host_ = config.destination == nullptr;
    if (!host_) {
      if (!config.target_port ||
          inet_pton(AF_INET, config.destination, &remote_.sin_addr) != 1 ||
          !remote_.sin_addr.s_addr)
        throw std::invalid_argument("Invalid join destination");
      state_ = State::joining;
    } else {
      state_ = State::waiting;
    }
    bind_addr_.sin_family = remote_.sin_family = AF_INET;
    bind_addr_.sin_port = htons(config.port);
    remote_.sin_port = htons(config.target_port);

#ifdef _WIN32
    WSADATA data{};
    if (WSAStartup(MAKEWORD(2, 2), &data)) throw std::runtime_error("Winsock startup");
#endif
    fd_ = ::socket(AF_INET, SOCK_DGRAM, 0);
#ifdef _WIN32
    u_long enabled = 1;
    bool ready = fd_ != invalid && ioctlsocket(fd_, FIONBIO, &enabled) == 0;
#else
    bool ready = fd_ != invalid && fcntl(fd_, F_SETFL, O_NONBLOCK) == 0;
#endif
    if (!ready || ::bind(fd_, reinterpret_cast<sockaddr*>(&bind_addr_), sizeof(bind_addr_))) {
      Release();
      throw std::runtime_error("UDP bind or setup failed");
    }
    last_receive_ = config.now;
    next_send_ = config.now;
  }

  ~Peer() { Release(); }
  Peer(const Peer&) = delete;
  Peer& operator=(const Peer&) = delete;

  uint16_t port() const {
    sockaddr_in addr{};
    socklen_t len = sizeof(addr);
    if (getsockname(fd_, reinterpret_cast<sockaddr*>(&addr), &len))
      throw std::runtime_error("UDP address unavailable");
    return ntohs(addr.sin_port);
  }

  State state() const { return state_; }
  bool connected() const { return state_ == State::connected; }
  uint32_t remote_id() const { return remote_id_; }
  std::optional<Pose> remote_pose() const { return latest_; }
  // True while the peer is waiting for or retrying a join, for UI/status use.
  bool pending() const { return state_ == State::joining || state_ == State::waiting; }

  void disconnect() {
    if (state_ == State::connected) Send(Kind::leave, {});
    state_ = State::closed;
    latest_.reset();
  }

  // Drives receive, timeouts and paced sends. p is the local pose, used only
  // when connected. Returns normally; throws on send failure.
  void tick(const Pose& p, Time now = Clock::now()) {
    for (int i = 0; i < 32; ++i) {
      if (state_ == State::closed || state_ == State::timed_out) return;
      uint8_t packet[kPacketBytes];
      sockaddr_in from{};
      socklen_t len = sizeof(from);
      auto n = ::recvfrom(fd_, reinterpret_cast<char*>(packet), sizeof(packet), 0,
                          reinterpret_cast<sockaddr*>(&from), &len);
      if (n < 0) break;
      if (size_t(n) == kPacketBytes) Accept(packet, from, now);
    }
    if ((state_ == State::joining || state_ == State::connected) && now - last_receive_ >= 5s) {
      state_ = State::timed_out;
      latest_.reset();
      return;
    }
    if (now < next_send_) return;
    if (state_ == State::joining) {
      Send(Kind::hello, {});
      next_send_ = now + 250ms;
    } else if (state_ == State::connected) {
      Send(Kind::pose, p);
      next_send_ = now + 33333us;
    }
  }

 private:
#ifdef _WIN32
  using Handle = SOCKET;
  static constexpr Handle invalid = INVALID_SOCKET;
#else
  using Handle = int;
  static constexpr Handle invalid = -1;
#endif
  Handle fd_ = invalid;
  sockaddr_in bind_addr_{}, remote_{};
  SessionKeys keys_{};
  bool host_ = false;
  State state_ = State::waiting;
  uint32_t room_ = 0, local_id_ = 0, remote_id_ = 0, sent_seq_ = 0, received_seq_ = 0;
  Time last_receive_{}, next_send_{};
  std::optional<Pose> latest_;

  void Release() {
#ifdef _WIN32
    if (fd_ != invalid) closesocket(fd_);
    WSACleanup();
#else
    if (fd_ != invalid) ::close(fd_);
#endif
  }

  void ComputeTag(const uint8_t* header, const uint8_t* payload, uint8_t out[kTagBytes]) const {
    // HMAC-SHA256 over the contiguous header||ciphertext buffer.
    uint8_t combined[kHeaderBytes + kPayloadBytes];
    std::memcpy(combined, header, kHeaderBytes);
    std::memcpy(combined + kHeaderBytes, payload, kPayloadBytes);
    uint8_t full[32];
    HmacSha256(keys_.authentication, combined, sizeof(combined), full);
    std::memcpy(out, full, kTagBytes);
  }

  void Send(Kind type, const Pose& p) {
    uint8_t packet[kPacketBytes];
    auto put_word = [&](size_t offset, uint32_t value) {
      uint32_t be = htonl(value);
      std::memcpy(packet + offset, &be, 4);
    };
    put_word(0, kVersion);
    put_word(4, room_);
    put_word(8, local_id_);
    put_word(12, uint32_t(type));
    put_word(16, ++sent_seq_);

    // Build the plaintext payload, then encrypt with ChaCha20 keyed by seq.
    uint8_t payload[kPayloadBytes]{};
    if (type == Kind::pose) {
      for (size_t i = 0; i < p.size(); ++i) {
        uint32_t bits = std::bit_cast<uint32_t>(p[i]);
        uint32_t be = htonl(bits);
        std::memcpy(payload + i * 4, &be, 4);
      }
    } else {
      // Handshake payload carries the protocol version; the rest stays zero.
      uint32_t be = htonl(kVersion);
      std::memcpy(payload, &be, 4);
    }
    ChaCha20 cipher(keys_.encryption, sent_seq_);
    cipher.Apply(payload, kPayloadBytes);

    ComputeTag(packet, payload, packet + kHeaderBytes);
    std::memcpy(packet + kHeaderBytes + kTagBytes, payload, kPayloadBytes);

    if (::sendto(fd_, reinterpret_cast<const char*>(packet), kPacketBytes, 0,
                 reinterpret_cast<sockaddr*>(&remote_), sizeof(remote_)) !=
        int(kPacketBytes))
      throw std::runtime_error("UDP send failed");
  }

  void Accept(const uint8_t* packet, const sockaddr_in& from, Time now) {
    auto get_word = [&](size_t offset) {
      uint32_t be;
      std::memcpy(&be, packet + offset, 4);
      return ntohl(be);
    };
    uint32_t version = get_word(0), room = get_word(4), sender = get_word(8);
    uint32_t type = get_word(12), seq = get_word(16);
    if (version != kVersion || room != room_ || !sender || sender == local_id_) return;

    // Authenticate before trusting anything else.
    const uint8_t* payload = packet + kHeaderBytes + kTagBytes;
    uint8_t expected[kTagBytes];
    ComputeTag(packet, payload, expected);
    if (!ConstantTimeEquals(packet + kHeaderBytes, expected, kTagBytes)) return;

    // Decrypt the payload.
    uint8_t plain[kPayloadBytes];
    std::memcpy(plain, payload, kPayloadBytes);
    ChaCha20 cipher(keys_.encryption, seq);
    cipher.Apply(plain, kPayloadBytes);

    // Pin the remote endpoint after the first accepted packet.
    if (state_ != State::waiting &&
        (from.sin_addr.s_addr != remote_.sin_addr.s_addr ||
         from.sin_port != remote_.sin_port))
      return;
    // Replay and duplicate-sequence rules from the original protocol.
    if (remote_id_ && (sender != remote_id_ || seq == received_seq_ ||
                       seq - received_seq_ >= 0x80000000u))
      return;

    if (host_ && type == uint32_t(Kind::hello)) {
      remote_ = from;
      remote_id_ = sender;
      Send(Kind::welcome, {});
    } else if (!host_ && type == uint32_t(Kind::welcome)) {
      // The host may repeat its reply after packet loss; nothing to do.
    } else if (state_ == State::connected && type == uint32_t(Kind::pose)) {
      Pose p{};
      for (size_t i = 0; i < p.size(); ++i) {
        uint32_t be;
        std::memcpy(&be, plain + i * 4, 4);
        p[i] = std::bit_cast<float>(ntohl(be));
        if (!std::isfinite(p[i])) return;
      }
      latest_ = p;
    } else if (state_ == State::connected && type == uint32_t(Kind::leave)) {
      state_ = State::closed;
      latest_.reset();
      return;
    } else {
      return;
    }

    received_seq_ = seq;
    remote_id_ = sender;
    last_receive_ = now;
    state_ = State::connected;
  }
};

}  // namespace mp