#pragma once
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <unistd.h>
#endif
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <optional>
#include <stdexcept>

namespace session {
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
using Time = Clock::time_point;
using Pose = std::array<float, 4>; // x, y, z, yaw in radians
// One spare receive word detects oversized datagrams. Only nine words go on the wire.
using Packet = std::array<uint32_t, 10>;
enum class State { waiting, joining, connected, closed, timed_out };
enum Kind : uint32_t { hello=1, welcome, pose, leave };
constexpr uint32_t version = 0x50530001;

class Peer {
    friend class Relay;
#ifdef _WIN32
    using Handle = SOCKET;
    static constexpr Handle invalid = INVALID_SOCKET;
    using Length = int;
#else
    using Handle = int;
    static constexpr Handle invalid = -1;
    using Length = socklen_t;
#endif
    Handle fd = invalid;
    sockaddr_in remote{};
    uint32_t room, local, other = 0, sent = 0, received = 0;
    State state_;
    Time last, due;
    std::optional<Pose> latest;
    bool host;

    void release() {
#ifdef _WIN32
        if (fd != invalid) closesocket(fd);
        WSACleanup();
#else
        if (fd != invalid) ::close(fd);
#endif
    }

    void send(Kind type, const Pose& p = {}) {
        Packet packet{version, room, local, type, ++sent};
        for (size_t i=0; i<p.size(); ++i)
            packet[5+i] = std::bit_cast<uint32_t>(p[i]);
        for (auto& word : packet) word = htonl(word);
        if (::sendto(fd, reinterpret_cast<const char*>(packet.data()), 36, 0,
                     reinterpret_cast<const sockaddr*>(&remote), sizeof(remote)) != 36)
            throw std::runtime_error("UDP send failed");
    }

    void accept(Packet packet, sockaddr_in from, Time now) {
        for (auto& word : packet) word = ntohl(word);
        auto id = packet[2], type = packet[3], seq = packet[4];
        if (packet[0]!=version || packet[1]!=room || !id || id==local) return;
        if (state_ != State::waiting &&
            (from.sin_addr.s_addr != remote.sin_addr.s_addr ||
             from.sin_port != remote.sin_port)) return;
        if (other && (id!=other || seq==received || seq-received >= 0x80000000u)) return;
        if (host && type==hello) {
            remote = from;
            send(welcome);
        } else if (!host && type==welcome) {
            // The host can repeat its reply after packet loss.
        } else if (state_==State::connected && type==pose) {
            Pose p{};
            for (size_t i=0; i<p.size(); ++i) {
                p[i] = std::bit_cast<float>(packet[5+i]);
                if (!std::isfinite(p[i])) return;
            }
            latest = p;
        } else if (state_==State::connected && type==leave) {
            state_ = State::closed;
            latest.reset();
            return;
        } else return;
        received = seq;
        other = id;
        last = now;
        state_ = State::connected;
    }

public:
    // Supply an explicit local IPv4 address. An absent destination means Host.
    Peer(const char* bind_ip, uint16_t port, uint32_t code, uint32_t id,
         const char* destination=nullptr, uint16_t target=0, Time now=Clock::now())
        : room(code), local(id), state_(destination ? State::joining : State::waiting),
          last(now), due(now), host(!destination) {
        sockaddr_in addr{};
        addr.sin_family = remote.sin_family = AF_INET;
        addr.sin_port = htons(port);
        remote.sin_port = htons(target);
        if (!code || !id || !bind_ip || inet_pton(AF_INET, bind_ip, &addr.sin_addr)!=1 ||
            !addr.sin_addr.s_addr ||
            (destination && (!target || inet_pton(AF_INET,destination,&remote.sin_addr)!=1 ||
                             !remote.sin_addr.s_addr)))
            throw std::invalid_argument("Invalid session settings");
#ifdef _WIN32
        WSADATA data{};
        if (WSAStartup(MAKEWORD(2,2), &data)) throw std::runtime_error("Winsock startup");
#endif
        fd = ::socket(AF_INET, SOCK_DGRAM, 0);
#ifdef _WIN32
        u_long enabled = 1;
        bool ready = fd!=invalid && ioctlsocket(fd,FIONBIO,&enabled)==0;
#else
        bool ready = fd!=invalid && fcntl(fd,F_SETFL,O_NONBLOCK)==0;
#endif
        if (!ready || ::bind(fd,reinterpret_cast<sockaddr*>(&addr),sizeof(addr))) {
            release();
            throw std::runtime_error("UDP bind or setup failed");
        }
    }
    ~Peer() { release(); }
    Peer(const Peer&) = delete;
    Peer& operator=(const Peer&) = delete;
    uint16_t port() const {
        sockaddr_in addr{};
        Length len = sizeof(addr);
        if (getsockname(fd,reinterpret_cast<sockaddr*>(&addr),&len))
            throw std::runtime_error("UDP address unavailable");
        return ntohs(addr.sin_port);
    }
    State state() const { return state_; }
    std::optional<Pose> remote_pose() const { return latest; }
    void disconnect() {
        if (state_==State::connected) send(leave);
        state_ = State::closed;
        latest.reset();
    }
    void tick(const Pose& p, Time now=Clock::now()) {
        for (int i=0; i<32; ++i) {
            if (state_==State::closed || state_==State::timed_out) return;
            Packet packet{};
            sockaddr_in from{};
            Length len = sizeof(from);
            auto n = recvfrom(fd,reinterpret_cast<char*>(packet.data()),sizeof(packet),0,
                              reinterpret_cast<sockaddr*>(&from),&len);
            if (n<0) break;
            if (n==36) accept(packet,from,now);
        }
        if ((state_==State::joining || state_==State::connected) && now-last>=5s) {
            state_ = State::timed_out;
            latest.reset();
        }
        if (now<due) return;
        if (state_==State::joining) {
            send(hello);
            due = now+250ms;
        } else if (state_==State::connected) {
            send(pose,p);
            due = now+33333us;
        }
    }
};
}
