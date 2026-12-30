// Self-contained crypto primitives for the Skate 2 multiplayer session layer:
// SHA-256, HMAC-SHA256 and ChaCha20 (RFC 2144 / 8439 style). No dependencies.
//
// The session protocol uses these to derive separate encryption and
// authentication keys from a shared passphrase and room code, encrypt pose
// payloads with ChaCha20, and authenticate every packet with a truncated
// HMAC-SHA256 tag. Peers that do not know the passphrase produce invalid tags
// and are silently dropped, which is the authentication boundary for LAN play.
#pragma once

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace mp {

//=============================================================================
// SHA-256
//=============================================================================
class Sha256 {
 public:
  void Update(const uint8_t* data, size_t size) {
    for (size_t i = 0; i < size; ++i) {
      buffer_[buffer_size_++] = data[i];
      if (buffer_size_ == 64) {
        Transform(buffer_);
        total_ += 64;
        buffer_size_ = 0;
      }
    }
  }
  void Update(std::string_view s) {
    Update(reinterpret_cast<const uint8_t*>(s.data()), s.size());
  }

  // Appends final padding and writes the 32-byte digest to out.
  void Final(uint8_t out[32]) {
    // total_ counts whole blocks consumed by Update; buffer_size_ counts the
    // pending bytes. Both are byte counts, so scale the sum by 8.
    uint64_t bits = (total_ + buffer_size_) * 8;
    buffer_[buffer_size_++] = 0x80;
    if (buffer_size_ > 56) {
      while (buffer_size_ < 64) buffer_[buffer_size_++] = 0;
      Transform(buffer_);
      buffer_size_ = 0;
    }
    while (buffer_size_ < 56) buffer_[buffer_size_++] = 0;
    for (int i = 7; i >= 0; --i) buffer_[buffer_size_++] = uint8_t(bits >> (i * 8));
    Transform(buffer_);
    for (int i = 0; i < 8; ++i) {
      out[i * 4 + 0] = uint8_t(state_[i] >> 24);
      out[i * 4 + 1] = uint8_t(state_[i] >> 16);
      out[i * 4 + 2] = uint8_t(state_[i] >> 8);
      out[i * 4 + 3] = uint8_t(state_[i]);
    }
  }

  static void Hash(std::string_view input, uint8_t out[32]) {
    Sha256 h;
    h.Update(input);
    h.Final(out);
  }
  // Convenience: hash the concatenation of parts without allocating.
  static void Hash(std::initializer_list<std::string_view> parts, uint8_t out[32]) {
    Sha256 h;
    for (auto part : parts) h.Update(part);
    h.Final(out);
  }

 private:
  static uint32_t RightRotate(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }

  void Transform(const uint8_t block[64]) {
    static constexpr uint32_t k[64] = {
        0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4,
        0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe,
        0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f,
        0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7,
        0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc,
        0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b,
        0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116,
        0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
        0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7,
        0xc67178f2};
    uint32_t w[64];
    for (int i = 0; i < 16; ++i) {
      w[i] = (uint32_t(block[i * 4]) << 24) | (uint32_t(block[i * 4 + 1]) << 16) |
             (uint32_t(block[i * 4 + 2]) << 8) | uint32_t(block[i * 4 + 3]);
    }
    for (int i = 16; i < 64; ++i) {
      uint32_t s0 = RightRotate(w[i - 15], 7) ^ RightRotate(w[i - 15], 18) ^ (w[i - 15] >> 3);
      uint32_t s1 = RightRotate(w[i - 2], 17) ^ RightRotate(w[i - 2], 19) ^ (w[i - 2] >> 10);
      w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    uint32_t a = state_[0], b = state_[1], c = state_[2], d = state_[3];
    uint32_t e = state_[4], f = state_[5], g = state_[6], h = state_[7];
    for (int i = 0; i < 64; ++i) {
      uint32_t s1 = RightRotate(e, 6) ^ RightRotate(e, 11) ^ RightRotate(e, 25);
      uint32_t ch = (e & f) ^ (~e & g);
      uint32_t t1 = h + s1 + ch + k[i] + w[i];
      uint32_t s0 = RightRotate(a, 2) ^ RightRotate(a, 13) ^ RightRotate(a, 22);
      uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
      uint32_t t2 = s0 + maj;
      h = g; g = f; f = e; e = d + t1;
      d = c; c = b; b = a; a = t1 + t2;
    }
    state_[0] += a; state_[1] += b; state_[2] += c; state_[3] += d;
    state_[4] += e; state_[5] += f; state_[6] += g; state_[7] += h;
  }

  uint32_t state_[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                        0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
  uint64_t total_ = 0;
  uint8_t buffer_[64]{};
  size_t buffer_size_ = 0;
};

//=============================================================================
// HMAC-SHA256 (RFC 2104)
//=============================================================================
inline void HmacSha256(const uint8_t key[32], const uint8_t* data, size_t size, uint8_t out[32]) {
  uint8_t k[64]{};
  std::memcpy(k, key, 32);
  uint8_t ipad[64], opad[64];
  for (int i = 0; i < 64; ++i) {
    ipad[i] = uint8_t(k[i] ^ 0x36);
    opad[i] = uint8_t(k[i] ^ 0x5c);
  }
  Sha256 inner;
  inner.Update(ipad, 64);
  inner.Update(data, size);
  uint8_t inner_hash[32];
  inner.Final(inner_hash);
  Sha256 outer;
  outer.Update(opad, 64);
  outer.Update(inner_hash, 32);
  outer.Final(out);
}

inline bool ConstantTimeEquals(const uint8_t* a, const uint8_t* b, size_t size) {
  uint8_t diff = 0;
  for (size_t i = 0; i < size; ++i) diff |= uint8_t(a[i] ^ b[i]);
  return diff == 0;
}

//=============================================================================
// ChaCha20 (256-bit key, 96-bit nonce split into 32-bit counter + nonce base;
// we use counter = sequence number and a zero nonce base, so each packet with
// a unique seq gets a unique keystream. No nonce negotiation required.)
//=============================================================================
class ChaCha20 {
 public:
  // The session layer uses a zero nonce base and the packet sequence number
  // as the block counter, so uniqueness comes from the sequence. The optional
  // nonce exists for RFC 7539 known-answer testing.
  ChaCha20(const uint8_t key[32], uint32_t initial_counter = 0,
           const uint8_t nonce[12] = nullptr) {
    // RFC 7539 state layout: constants in words 0..3, key in words 4..11,
    // block counter in word 12, 96-bit nonce in words 13..15.
    state_[0] = 0x61707865; state_[1] = 0x3320646e;
    state_[2] = 0x79622d32; state_[3] = 0x6b206574;
    std::memcpy(state_ + 4, key, 32);
    state_[12] = 0; state_[13] = 0; state_[14] = 0; state_[15] = 0;
    if (nonce) std::memcpy(&state_[13], nonce, 12);
    block_counter_ = initial_counter;
    keystream_index_ = 64;  // forces a block generation on first use
  }

  // XORs size bytes from the running keystream onto data (in place).
  void Apply(uint8_t* data, size_t size) {
    for (size_t i = 0; i < size; ++i) {
      if (keystream_index_ == 64) GenerateBlock();
      data[i] ^= uint8_t((keystream_[keystream_index_ >> 2] >> ((keystream_index_ & 3) * 8)) & 0xff);
      ++keystream_index_;
    }
  }

 private:
  static uint32_t Rotl(uint32_t x, int n) { return (x << n) | (x >> (32 - n)); }

  void GenerateBlock() {
    uint32_t w[16];
    std::memcpy(w, state_, 64);
    w[12] = block_counter_++;
    uint32_t x[16];
    std::memcpy(x, w, 64);
    for (int round = 0; round < 10; ++round) {
      // Column rounds.
      #define QR(a, b, c, d) \
        x[a] += x[b]; x[d] ^= x[a]; x[d] = Rotl(x[d], 16); \
        x[c] += x[d]; x[b] ^= x[c]; x[b] = Rotl(x[b], 12); \
        x[a] += x[b]; x[d] ^= x[a]; x[d] = Rotl(x[d], 8); \
        x[c] += x[d]; x[b] ^= x[c]; x[b] = Rotl(x[b], 7);
      QR(0, 4, 8, 12); QR(1, 5, 9, 13); QR(2, 6, 10, 14); QR(3, 7, 11, 15);
      // Diagonal rounds.
      QR(0, 5, 10, 15); QR(1, 6, 11, 12); QR(2, 7, 8, 13); QR(3, 4, 9, 14);
      #undef QR
      for (int i = 0; i < 16; ++i) keystream_[i] = x[i] + w[i];
    }
    keystream_index_ = 0;
  }

  uint32_t state_[16];
  uint32_t block_counter_ = 0;
  uint32_t keystream_[16];
  size_t keystream_index_ = 64;  // forces a block generation on first use
};

//=============================================================================
// Key derivation
//=============================================================================
struct SessionKeys {
  uint8_t encryption[32];  // ChaCha20 key
  uint8_t authentication[32];  // HMAC-SHA256 key
};

// Derives independent encryption and authentication keys from a passphrase and
// room code. Both peers must derive the same pair; either mismatch (wrong key
// or wrong room) invalidates every packet tag.
inline SessionKeys DeriveKeys(std::string_view passphrase, uint32_t room) {
  char room_text[16];
  std::snprintf(room_text, sizeof(room_text), "%u", room);
  uint8_t master[32];
  Sha256::Hash({"skate2-mp-v2|", passphrase, "|", room_text}, master);
  auto as_view = [](const uint8_t* bytes) {
    return std::string_view(reinterpret_cast<const char*>(bytes), 32);
  };
  uint8_t enc_seed[32];
  Sha256::Hash({as_view(master), "|enc"}, enc_seed);
  uint8_t mac_seed[32];
  Sha256::Hash({as_view(master), "|mac"}, mac_seed);
  SessionKeys keys;
  std::memcpy(keys.encryption, enc_seed, 32);
  std::memcpy(keys.authentication, mac_seed, 32);
  return keys;
}

}  // namespace mp