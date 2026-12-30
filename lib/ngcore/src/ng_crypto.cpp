#include "ng_crypto.h"
#include <cstring>
#include "ng_util.h"

namespace ng {
static const uint32_t K[64] = {
0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
static inline uint32_t rr(uint32_t x, int n) { return x >> n | x << (32 - n); }

Sha256::Sha256() { static const uint32_t i[8] = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19}; memcpy(h, i, 32); }
void Sha256::block(const uint8_t* p) {
  uint32_t w[64], v[8];
  for (int i = 0; i < 16; i++) w[i] = uint32_t(p[i*4]) << 24 | p[i*4+1] << 16 | p[i*4+2] << 8 | p[i*4+3];
  for (int i = 16; i < 64; i++) w[i] = w[i-16] + (rr(w[i-15],7) ^ rr(w[i-15],18) ^ w[i-15] >> 3) + w[i-7] + (rr(w[i-2],17) ^ rr(w[i-2],19) ^ w[i-2] >> 10);
  memcpy(v, h, 32);
  for (int i = 0; i < 64; i++) {
    uint32_t a = v[7] + (rr(v[4],6) ^ rr(v[4],11) ^ rr(v[4],25)) + ((v[4] & v[5]) ^ (~v[4] & v[6])) + K[i] + w[i];
    uint32_t b = (rr(v[0],2) ^ rr(v[0],13) ^ rr(v[0],22)) + ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
    memmove(v + 1, v, 28); v[4] += a; v[0] = a + b;
  }
  for (int i = 0; i < 8; i++) h[i] += v[i];
}
void Sha256::update(const void* d, size_t n) {
  auto p = (const uint8_t*)d; len += n;
  while (n) { size_t k = std::min(n, 64 - fill); memcpy(buf + fill, p, k); fill += k; p += k; n -= k; if (fill == 64) { block(buf); fill = 0; } }
}
void Sha256::finish(uint8_t out[32]) {
  uint64_t bits = len * 8; uint8_t b = 0x80; update(&b, 1); b = 0; while (fill != 56) update(&b, 1);
  uint8_t l[8]; for (int i = 0; i < 8; i++) l[i] = bits >> (56 - 8 * i); update(l, 8);
  for (int i = 0; i < 32; i++) out[i] = h[i / 4] >> (24 - 8 * (i % 4));
}
void hmacSha256(const uint8_t* key, size_t kn, const void* msg, size_t mn, uint8_t out[32]) {
  uint8_t k[64] = {0}, x[64];
  if (kn > 64) { Sha256 s; s.update(key, kn); s.finish(k); } else memcpy(k, key, kn);
  for (int i = 0; i < 64; i++) x[i] = k[i] ^ 0x36;
  Sha256 a; a.update(x, 64); a.update(msg, mn); a.finish(out);
  for (int i = 0; i < 64; i++) x[i] = k[i] ^ 0x5c;
  Sha256 b; b.update(x, 64); b.update(out, 32); b.finish(out);
}
std::string hashPassword(const std::string& pw, const std::string& salt) {
  std::string s = salt + std::string("\0\0\0\1", 4);
  uint8_t u[32], t[32];
  hmacSha256((const uint8_t*)pw.data(), pw.size(), s.data(), s.size(), u); memcpy(t, u, 32);
  for (int i = 1; i < 4000; i++) { hmacSha256((const uint8_t*)pw.data(), pw.size(), u, 32, u); for (int k = 0; k < 32; k++) t[k] ^= u[k]; }
  return hex(t, 32);
}
bool sameSecret(const std::string& a, const std::string& b) {
  uint8_t d = a.size() != b.size();
  for (size_t i = 0; i < a.size(); i++) d |= a[i] ^ (b.empty() ? 1 : b[i % b.size()]);
  return !d;
}

// --- AES-128 ---
static uint8_t SB[256], IS[256]; static bool sbReady = false;
static uint8_t xt(uint8_t x) { return x << 1 ^ (x >> 7) * 0x1b; }
static void mkSbox() {
  uint8_t p = 1, q = 1;
  do {
    p = p ^ (p << 1) ^ (p & 0x80 ? 0x1B : 0);
    q ^= q << 1; q ^= q << 2; q ^= q << 4; if (q & 0x80) q ^= 0x09;
    auto rl = [](uint8_t v, int n) { return uint8_t(v << n | v >> (8 - n)); };
    SB[p] = q ^ rl(q, 1) ^ rl(q, 2) ^ rl(q, 3) ^ rl(q, 4) ^ 0x63;
  } while (p != 1);
  SB[0] = 0x63;
  for (int i = 0; i < 256; i++) IS[SB[i]] = i;
  sbReady = true;
}
Aes128::Aes128(const uint8_t key[16]) {
  if (!sbReady) mkSbox();
  memcpy(rk, key, 16);
  uint8_t rc = 1;
  for (int i = 16; i < 176; i += 4) {
    uint8_t t[4]; memcpy(t, rk + i - 4, 4);
    if (i % 16 == 0) { uint8_t a = t[0]; t[0] = SB[t[1]] ^ rc; t[1] = SB[t[2]]; t[2] = SB[t[3]]; t[3] = SB[a]; rc = xt(rc); }
    for (int k = 0; k < 4; k++) rk[i + k] = rk[i + k - 16] ^ t[k];
  }
}
void Aes128::encrypt(uint8_t b[16]) const {
  for (int i = 0; i < 16; i++) b[i] ^= rk[i];
  for (int r = 1; r <= 10; r++) {
    uint8_t t[16];
    for (int i = 0; i < 16; i++) t[i] = SB[b[(i + 4 * (i % 4)) % 16]];
    if (r < 10) for (int c = 0; c < 16; c += 4) {
      uint8_t x = t[c] ^ t[c+1] ^ t[c+2] ^ t[c+3], f = t[c];
      for (int k = 0; k < 4; k++) t[c + k] ^= x ^ xt(t[c + k] ^ (k == 3 ? f : t[c + k + 1]));
    }
    for (int i = 0; i < 16; i++) b[i] = t[i] ^ rk[r * 16 + i];
  }
}
void Aes128::decrypt(uint8_t b[16]) const {
  for (int i = 0; i < 16; i++) b[i] ^= rk[160 + i];
  for (int r = 9; r >= 0; r--) {
    uint8_t t[16];
    for (int i = 0; i < 16; i++) t[(i + 4 * (i % 4)) % 16] = IS[b[i]];
    for (int i = 0; i < 16; i++) t[i] ^= rk[r * 16 + i];
    if (r) for (int c = 0; c < 16; c += 4) {
      uint8_t a[4]; memcpy(a, t + c, 4);
      for (int k = 0; k < 4; k++) {
        auto m = [](uint8_t x, int f) { uint8_t o = 0; for (; f; f >>= 1, x = xt(x)) if (f & 1) o ^= x; return o; };
        t[c + k] = m(a[k], 14) ^ m(a[(k + 1) % 4], 11) ^ m(a[(k + 2) % 4], 13) ^ m(a[(k + 3) % 4], 9);
      }
    }
    memcpy(b, t, 16);
  }
}
void Aes128::cmac(const uint8_t* m, size_t n, uint8_t out[16]) const {
  uint8_t k[16] = {0};
  encrypt(k);
  auto dbl = [](uint8_t* v) { uint8_t c = v[0] >> 7; for (int i = 0; i < 16; i++) v[i] = v[i] << 1 | (i < 15 ? v[i + 1] >> 7 : 0); if (c) v[15] ^= 0x87; };
  dbl(k);
  bool full = n && n % 16 == 0;
  if (!full) dbl(k);
  memset(out, 0, 16);
  size_t blocks = n ? (n + 15) / 16 : 1;
  for (size_t b = 0; b < blocks; b++) {
    for (size_t i = 0; i < 16; i++) {
      size_t p = b * 16 + i;
      uint8_t x = p < n ? m[p] : p == n ? 0x80 : 0;
      if (b == blocks - 1) x ^= k[i];
      out[i] ^= x;
    }
    encrypt(out);
  }
}
}  // namespace ng
