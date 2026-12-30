#pragma once
// Small portable crypto: passwords and LoRaWAN need it on the board and in tests.
#include <string>
#include "ng_hal.h"

namespace ng {
struct Sha256 {
  Sha256();
  void update(const void* d, size_t n);
  void finish(uint8_t out[32]);
 private:
  void block(const uint8_t*);
  uint32_t h[8]; uint8_t buf[64]; uint64_t len = 0; size_t fill = 0;
};
void hmacSha256(const uint8_t* key, size_t kn, const void* msg, size_t mn, uint8_t out[32]);
std::string hashPassword(const std::string& pw, const std::string& salt);  // PBKDF2-HMAC-SHA256, hex
bool sameSecret(const std::string& a, const std::string& b);              // constant time

struct Aes128 {
  explicit Aes128(const uint8_t key[16]);
  void encrypt(uint8_t b[16]) const;
  void decrypt(uint8_t b[16]) const;
  void cmac(const uint8_t* m, size_t n, uint8_t out[16]) const;
 private:
  uint8_t rk[176];
};
}  // namespace ng
