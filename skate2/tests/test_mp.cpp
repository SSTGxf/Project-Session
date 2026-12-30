// Loopback tests for the Skate 2 multiplayer session layer.
//
// Covers the crypto known-answer vectors (SHA-256 FIPS 180-4, HMAC-SHA256
// RFC 4231 case 1, ChaCha20 RFC 7539 section 2.4.2) and the v2 session
// protocol over real UDP sockets: authenticated handshake, bidirectional
// pose exchange, wrong-key and wrong-room rejection, and leave handling.
//
// Build via the skate2 CMake target "skate2_mp_tests". No game files needed.
#include "multiplayer/session_net.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <thread>
#include <vector>

using namespace mp;
using namespace std::chrono_literals;

namespace {

int g_failures = 0;

void Check(bool condition, const char* what) {
  if (condition) {
    std::printf("  ok   %s\n", what);
  } else {
    std::printf("  FAIL %s\n", what);
    ++g_failures;
  }
}

std::string Hex(const uint8_t* data, size_t size) {
  static const char* kDigits = "0123456789abcdef";
  std::string out;
  out.reserve(size * 2);
  for (size_t i = 0; i < size; ++i) {
    out += kDigits[data[i] >> 4];
    out += kDigits[data[i] & 0xf];
  }
  return out;
}

//===========================================================================
// Crypto known-answer tests
//===========================================================================
void TestSha256() {
  std::printf("SHA-256 known answer\n");
  uint8_t digest[32];
  Sha256::Hash("abc", digest);
  Check(Hex(digest, 32) ==
            "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
        "SHA-256(\"abc\") matches FIPS 180-4");

  // Multi-part hashing must equal single-part hashing.
  Sha256 split;
  split.Update("a");
  split.Update("b");
  split.Update("c");
  split.Final(digest);
  Check(Hex(digest, 32) ==
            "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
        "SHA-256 streaming matches single-shot");

  // Multi-block vector (FIPS 180-4 example), unlike "abc" this spans two
  // blocks and exercises the padding path.
  Sha256::Hash("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", digest);
  Check(Hex(digest, 32) ==
            "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1",
        "SHA-256 multi-block matches FIPS 180-4");
}

void TestHmacSha256() {
  std::printf("HMAC-SHA256 known answer\n");
  uint8_t key[32]{};
  std::memset(key, 0x0b, 20);  // RFC 4231 case 1 key (32 bytes, first 20 = 0x0b)
  uint8_t tag[32];
  HmacSha256(key, reinterpret_cast<const uint8_t*>("Hi There"), 8, tag);
  Check(Hex(tag, 32) ==
            "b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7",
        "HMAC-SHA256 RFC 4231 case 1 matches");
}

void TestChaCha20() {
  std::printf("ChaCha20 known answer\n");
  uint8_t key[32];
  for (int i = 0; i < 32; ++i) key[i] = uint8_t(i);  // 00..1f
  const uint8_t nonce[12] = {0x00, 0x00, 0x00, 0x09, 0x00, 0x00,
                             0x00, 0x4a, 0x00, 0x00, 0x00, 0x00};
  // RFC 7539 section 2.3.2 block-function vector: the serialized block
  // begins with these 16 bytes.
  ChaCha20 cipher(key, 1, nonce);
  uint8_t block[64]{};
  cipher.Apply(block, sizeof(block));
  static const uint8_t kExpected[16] = {
      0x10, 0xf1, 0xe7, 0xe4, 0xd1, 0x3b, 0x59, 0x15, 0x50, 0x0f,
      0xdd, 0x1f, 0xa3, 0x20, 0x71, 0xc4};
  Check(std::memcmp(block, kExpected, sizeof(kExpected)) == 0,
        "ChaCha20 RFC 7539 2.3.2 serialized block matches");

  // Round trip: encrypting and decrypting with fresh ciphers at the same
  // counter restores the input. (Reusing one cipher would correctly advance
  // the keystream, so the decrypt side needs its own instance.)
  uint8_t data[100];
  for (int i = 0; i < 100; ++i) data[i] = uint8_t(i * 7 + 3);
  uint8_t copy[100];
  std::memcpy(copy, data, sizeof(data));
  ChaCha20 encrypt(key, 1, nonce);
  encrypt.Apply(data, sizeof(data));
  ChaCha20 decrypt(key, 1, nonce);
  decrypt.Apply(data, sizeof(data));
  Check(std::memcmp(data, copy, sizeof(data)) == 0, "ChaCha20 round trip is identity");

  // Section 2.4.2 uses a different nonce (word 13 is zero, not 9) and the
  // "Ladies and Gentlemen" plaintext; verify the known first ciphertext
  // bytes so the nonce plumbing is covered as well.
  const uint8_t nonce242[12] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                                0x00, 0x4a, 0x00, 0x00, 0x00, 0x00};
  static const char* kPlainText =
      "Ladies and Gentlemen of the class of '99: If I could offer you only "
      "one tip for the future, sunscreen would be it.";
  uint8_t ct[114];
  std::memcpy(ct, kPlainText, sizeof(ct));
  ChaCha20 ct_cipher(key, 1, nonce242);
  ct_cipher.Apply(ct, sizeof(ct));
  static const uint8_t kExpectedCt[16] = {
      0x6e, 0x2e, 0x35, 0x9a, 0x25, 0x68, 0xf9, 0x80, 0x41, 0xba,
      0x07, 0x28, 0xdd, 0x0d, 0x69, 0x81};
  Check(std::memcmp(ct, kExpectedCt, sizeof(kExpectedCt)) == 0,
        "ChaCha20 RFC 7539 2.4.2 ciphertext matches");
}

//===========================================================================
// Session protocol tests
//===========================================================================
Peer::Config BaseConfig(const char* ip, uint16_t port, uint32_t room, uint32_t id,
                        const std::string& key) {
  Peer::Config config;
  config.bind_ip = ip;
  config.port = port;
  config.room = room;
  config.local_id = id;
  config.passphrase = key;
  return config;
}

// Ticks both peers until total elapsed or both stop being pending.
void Pump(Peer& a, Peer& b, std::chrono::milliseconds total, const Pose& pa,
          const Pose& pb) {
  const auto end = Clock::now() + total;
  while (Clock::now() < end) {
    if (a.state() != State::closed && a.state() != State::timed_out) a.tick(pa);
    if (b.state() != State::closed && b.state() != State::timed_out) b.tick(pb);
    std::this_thread::sleep_for(5ms);
  }
}

void TestConnectAndExchange() {
  std::printf("Connect and bidirectional pose exchange\n");
  Peer host(BaseConfig("127.0.0.1", 0, 777, 1, "localtest"));
  const uint16_t host_port = host.port();
  auto join_config = BaseConfig("127.0.0.1", 0, 777, 2, "localtest");
  join_config.destination = "127.0.0.1";
  join_config.target_port = host_port;
  Peer joiner(join_config);

  Check(host.state() == State::waiting, "host starts waiting");
  Check(joiner.state() == State::joining, "joiner starts joining");

  const Pose host_pose{1.0f, 2.0f, 3.0f, 0.5f};
  const Pose joiner_pose{-4.0f, -5.0f, -6.0f, -0.25f};
  Pump(host, joiner, 1500ms, host_pose, joiner_pose);

  Check(host.connected(), "host reaches connected");
  Check(joiner.connected(), "joiner reaches connected");
  Check(host.remote_id() == 2, "host records remote id 2");
  Check(joiner.remote_id() == 1, "joiner records remote id 1");

  const auto remote_on_host = host.remote_pose();
  const auto remote_on_joiner = joiner.remote_pose();
  Check(remote_on_host.has_value() &&
            std::fabs((*remote_on_host)[0] - joiner_pose[0]) < 0.5f &&
            std::fabs((*remote_on_host)[2] - joiner_pose[2]) < 0.5f,
        "joiner pose arrives at host");
  Check(remote_on_joiner.has_value() &&
            std::fabs((*remote_on_joiner)[0] - host_pose[0]) < 0.5f &&
            std::fabs((*remote_on_joiner)[3] - host_pose[3]) < 0.5f,
        "host pose arrives at joiner");

  // Leave: the joiner leaves; the host must observe closed.
  joiner.disconnect();
  Pump(host, joiner, 500ms, host_pose, joiner_pose);
  Check(host.state() == State::closed, "host observes leave as closed");
  Check(joiner.state() == State::closed, "joiner is closed after disconnect");
}

void TestWrongKey() {
  std::printf("Wrong key rejection\n");
  Peer host(BaseConfig("127.0.0.1", 0, 777, 1, "localtest"));
  auto join_config = BaseConfig("127.0.0.1", 0, 777, 2, "wrongkey");
  join_config.destination = "127.0.0.1";
  join_config.target_port = host.port();
  Peer joiner(join_config);

  Pump(host, joiner, 800ms, {}, {});
  Check(!host.connected(), "host stays unconnected against wrong key");
  Check(!joiner.connected(), "joiner stays unconnected against wrong key");
  Check(!host.remote_pose().has_value(), "no pose leaks to the host");
}

void TestWrongRoom() {
  std::printf("Wrong room rejection\n");
  Peer host(BaseConfig("127.0.0.1", 0, 777, 1, "localtest"));
  auto join_config = BaseConfig("127.0.0.1", 0, 888, 2, "localtest");
  join_config.destination = "127.0.0.1";
  join_config.target_port = host.port();
  Peer joiner(join_config);

  Pump(host, joiner, 800ms, {}, {});
  Check(!host.connected(), "host stays unconnected in a different room");
  Check(!joiner.connected(), "joiner stays unconnected in a different room");
}

void TestKeyDerivationIsDeterministic() {
  std::printf("Key derivation\n");
  auto a = DeriveKeys("localtest", 777);
  auto b = DeriveKeys("localtest", 777);
  auto c = DeriveKeys("localtest", 778);
  Check(std::memcmp(a.encryption, b.encryption, 32) == 0 &&
            std::memcmp(a.authentication, b.authentication, 32) == 0,
        "same passphrase+room derives identical keys");
  Check(std::memcmp(a.encryption, c.encryption, 32) != 0,
        "room mismatch changes derived keys");
}

}  // namespace

int main() {
  TestSha256();
  TestHmacSha256();
  TestChaCha20();
  TestKeyDerivationIsDeterministic();
  TestConnectAndExchange();
  TestWrongKey();
  TestWrongRoom();

  if (g_failures == 0) {
    std::printf("PASS: all multiplayer session tests succeeded\n");
    return 0;
  }
  std::printf("FAIL: %d check(s) failed\n", g_failures);
  return 1;
}