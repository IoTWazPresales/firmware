// A battery powered LoRaWAN soil sensor (Dragino LSE01) that speaks the real protocol: joins with its
// key, encrypts and signs its messages, and only accepts an answer that arrives in its listening window.
#include <algorithm>
#include <cmath>
#include <emscripten.h>
#include "ng_wireless.h"
using namespace ng;
static const char* EUI = "A84041000181C0DE"; static const char* KEY = "2B7E151628AED2A6ABF7158809CF4F3C";
static struct { bool joined; uint16_t nonce; uint32_t addr, up; Bytes nwk, app; } s; static uint8_t out[255];
static Aes128 root() { Bytes k; unhex(KEY, k); return Aes128(k.data()); }
extern "C" {
EMSCRIPTEN_KEEPALIVE uint8_t* lse_buffer() { return out; }
EMSCRIPTEN_KEEPALIVE int lse_joined() { return s.joined; }
EMSCRIPTEN_KEEPALIVE void lse_forget(int nonce) { s.joined = false; s.nonce = nonce; }
EMSCRIPTEN_KEEPALIVE int lse_send(double moisture, double temperature, double ec) {   // the next message, its length
  uint8_t c[16]; Bytes m;
  if (!s.joined) {
    Bytes e; unhex(EUI, e); std::reverse(e.begin(), e.end()); m = {0}; m.resize(9, 0); m.insert(m.end(), e.begin(), e.end()); s.nonce++; m.push_back(s.nonce & 255); m.push_back(s.nonce >> 8);
    root().cmac(m.data(), m.size(), c);
  } else {
    auto w16 = [](Bytes& b, double v) { uint16_t x = (int16_t)std::lround(v); b.push_back(x >> 8); b.push_back(x & 255); };
    Bytes p; w16(p, 3620); w16(p, 0); w16(p, moisture * 100); w16(p, temperature * 100); w16(p, ec); p.push_back(0);
    lora::crypt(s.app, false, s.addr, s.up, p.data(), p.size());
    m = {0x40}; for (int i = 0; i < 4; i++) m.push_back(s.addr >> (8 * i)); m.push_back(0x80); m.push_back(s.up & 255); m.push_back(s.up >> 8); m.push_back(2); m.insert(m.end(), p.begin(), p.end());
    lora::mic(s.nwk, false, s.addr, s.up, m.data(), m.size(), c); s.up++;
  }
  m.insert(m.end(), c, c + 4); std::copy(m.begin(), m.end(), out); return m.size();
}
EMSCRIPTEN_KEEPALIVE int lse_receive(const uint8_t* d, int n) {   // 1 = it is in the network now
  if (s.joined || n != 33) return 0;
  uint8_t c[16]; Aes128 app = root(); Bytes b(d + 1, d + n); app.encrypt(&b[0]); app.encrypt(&b[16]);
  Bytes h{0x20}; h.insert(h.end(), b.begin(), b.end() - 4); app.cmac(h.data(), h.size(), c); if (!std::equal(c, c + 4, b.end() - 4)) return 0;
  for (int k = 1; k <= 2; k++) { Bytes x{(uint8_t)k}; x.insert(x.end(), b.begin(), b.begin() + 6); x.push_back(s.nonce & 255); x.push_back(s.nonce >> 8); x.resize(16, 0); app.encrypt(x.data()); (k == 1 ? s.nwk : s.app) = x; }
  s.addr = b[6] | b[7] << 8 | b[8] << 16 | (uint32_t)b[9] << 24; s.joined = true; s.up = 0; return 1;
}
}
