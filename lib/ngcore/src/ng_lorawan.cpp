#include "ng_lorawan.h"
#include <algorithm>
#include <cstring>
#include "ng_util.h"

namespace ng {
namespace lora {
static void block(uint8_t b[16], uint8_t first, bool down, uint32_t addr, uint32_t fcnt, uint8_t last) {
  memset(b, 0, 16); b[0] = first; b[5] = down;
  for (int i = 0; i < 4; i++) { b[6 + i] = addr >> (8 * i); b[10 + i] = fcnt >> (8 * i); }
  b[15] = last;
}
void mic(const Bytes& key, bool down, uint32_t addr, uint32_t fcnt, const uint8_t* m, size_t n, uint8_t out[4]) {
  Bytes b(16 + n); block(b.data(), 0x49, down, addr, fcnt, n); memcpy(&b[16], m, n);
  uint8_t c[16]; Aes128(key.data()).cmac(b.data(), b.size(), c); memcpy(out, c, 4);
}
void crypt(const Bytes& key, bool down, uint32_t addr, uint32_t fcnt, uint8_t* m, size_t n) {
  Aes128 a(key.data());
  for (size_t i = 0; i < n; i += 16) { uint8_t s[16]; block(s, 1, down, addr, fcnt, i / 16 + 1); a.encrypt(s); for (size_t k = i; k < n && k < i + 16; k++) m[k] ^= s[k - i]; }
}
}  // namespace lora

static const char* FILE_ = "/cfg/lora.json";
static uint32_t le(const uint8_t* p, int n) { uint32_t v = 0; while (n--) v = v << 8 | p[n]; return v; }
static void put(Bytes& b, uint32_t v, int n) { while (n--) { b.push_back(v); v >>= 8; } }
static std::string eui(const uint8_t* p) { uint8_t r[8]; for (int i = 0; i < 8; i++) r[i] = p[7 - i]; return hex(r, 8); }

void LoraServer::load() {
  std::string t; JsonDocument d;
  if (!_h.readFile(FILE_, t) || deserializeJson(d, t)) return;
  _joinNonce = d["joinNonce"] | 0u;
  devices.clear();
  for (JsonObjectConst j : d["devices"].as<JsonArrayConst>()) {
    LoraDevice x; x.devEui = str(j["devEui"]); x.joinEui = str(j["joinEui"]); x.name = str(j["name"]);
    unhex(str(j["appKey"]), x.appKey); unhex(str(j["nwk"]), x.nwkSKey); unhex(str(j["app"]), x.appSKey);
    if (x.appKey.size() != 16) continue;
    x.joined = x.nwkSKey.size() == 16 && x.appSKey.size() == 16;
    x.devAddr = j["addr"] | 0u; x.fcntUp = j["up"] | 0u; x.first = j["first"] | false; x.lastEpoch = j["last"] | 0u;
    x.fcntDown = (j["down"] | 0u) + 64;  // the count is not saved every time, and a number may never be used twice
    for (JsonVariantConst n : j["nonces"].as<JsonArrayConst>()) x.nonces.push_back(n.as<int>());
    devices.push_back(x);
  }
}
void LoraServer::save() {
  JsonDocument d; d["joinNonce"] = _joinNonce; auto a = d["devices"].to<JsonArray>();
  for (auto& x : devices) {
    auto j = a.add<JsonObject>();
    j["devEui"] = x.devEui; j["joinEui"] = x.joinEui; j["name"] = x.name; j["appKey"] = hex(x.appKey);
    if (x.joined) { j["nwk"] = hex(x.nwkSKey); j["app"] = hex(x.appSKey); }
    j["addr"] = x.devAddr; j["up"] = x.fcntUp; j["down"] = x.fcntDown; j["first"] = x.first; j["last"] = x.lastEpoch;
    auto n = j["nonces"].to<JsonArray>(); for (auto v : x.nonces) n.add(v);
  }
  std::string s; serializeJson(d, s); _h.writeFile(FILE_, s);
  _savedMs = _h.ms();
}
std::string LoraServer::add(const std::string& de, const std::string& je, const std::string& key, const std::string& name) {
  Bytes d, j, k;
  if (!unhex(de, d) || d.size() != 8) return "The DevEUI must have 16 hex characters";
  if (!je.empty() && (!unhex(je, j) || j.size() != 8)) return "The JoinEUI must have 16 hex characters";
  if (!unhex(key, k) || k.size() != 16) return "The AppKey must have 32 hex characters";
  if (j.empty()) j.assign(8, 0);
  remove(hex(d));
  if (devices.size() >= 100) return "The limit of 100 LoRaWAN devices is reached";
  LoraDevice x; x.devEui = hex(d); x.joinEui = hex(j); x.appKey = k; x.name = name;
  devices.push_back(x); save();
  return "";
}
bool LoraServer::remove(const std::string& de) {
  auto n = devices.size();
  devices.erase(std::remove_if(devices.begin(), devices.end(), [&](LoraDevice& x) { return x.devEui == de; }), devices.end());
  if (n == devices.size()) return false;
  save(); return true;
}

bool LoraServer::received(const LoraRx& rx, LoraTx& tx) {
  if (rx.data.size() < 12) return false;
  packets++;
  switch (rx.data[0] >> 5) {
    case 0: return join(rx, tx);
    case 2: case 4: return data(rx, tx);
  }
  return false;
}

bool LoraServer::join(const LoraRx& rx, LoraTx& tx) {
  const auto& m = rx.data;
  if (m.size() != 23) return false;
  std::string de = eui(&m[9]);
  auto it = std::find_if(devices.begin(), devices.end(), [&](LoraDevice& x) { return x.devEui == de; });
  if (it == devices.end()) { lastUnknown = de; return false; }
  LoraDevice& x = *it;
  uint8_t c[16]; Aes128 app(x.appKey.data()); app.cmac(m.data(), 19, c);
  if (memcmp(c, &m[19], 4)) { lastUnknown = de + " (the AppKey does not match)"; return false; }
  uint16_t nonce = le(&m[17], 2);
  if (std::count(x.nonces.begin(), x.nonces.end(), nonce)) return false;  // a recording, or our answer was missed: the device picks a new number
  x.nonces.push_back(nonce); if (x.nonces.size() > 32) x.nonces.erase(x.nonces.begin());
  _joinNonce = (_joinNonce + 1) & 0xFFFFFF;
  constexpr uint32_t NET = 1;
  bool clash; do { uint8_t r[3]; _h.random(r, 3); x.devAddr = 0x02000000 | le(r, 3); clash = false; for (auto& o : devices) clash |= &o != &x && o.devAddr == x.devAddr; } while (clash);
  for (int k = 1; k <= 2; k++) {
    Bytes b{(uint8_t)k}; put(b, _joinNonce, 3); put(b, NET, 3); put(b, nonce, 2); b.resize(16, 0);
    app.encrypt(b.data()); (k == 1 ? x.nwkSKey : x.appSKey) = b;
  }
  x.joined = true; x.first = true; x.fcntUp = x.fcntDown = 0; x.rssi = rx.rssi; x.snr = rx.snr; x.lastEpoch = _h.epoch();
  save();
  Bytes b; put(b, _joinNonce, 3); put(b, NET, 3); put(b, x.devAddr, 4); b.push_back(0); b.push_back(1);
  for (uint32_t f : {8671000u, 8673000u, 8675000u, 8677000u, 8679000u}) put(b, f, 3);   // the five channels next to the three standard ones
  b.push_back(0);
  Bytes h{0x20}; h.insert(h.end(), b.begin(), b.end());
  app.cmac(h.data(), h.size(), c); b.insert(b.end(), c, c + 4);
  for (size_t i = 0; i < b.size(); i += 16) app.decrypt(&b[i]);   // sic: the device only needs to be able to encrypt
  tx.data = {0x20}; tx.data.insert(tx.data.end(), b.begin(), b.end());
  tx.freqHz = rx.freqHz; tx.sf = rx.sf; tx.bwKhz = rx.bwKhz; tx.tmst = rx.tmst + 5000000;
  return true;
}

bool LoraServer::data(const LoraRx& rx, LoraTx& tx) {
  const auto& m = rx.data;
  uint32_t addr = le(&m[1], 4); uint8_t ctrl = m[5]; size_t opts = ctrl & 15; uint16_t lo = le(&m[6], 2);
  size_t end = m.size() - 4;
  if (8 + opts > end) return false;
  for (auto& x : devices) {
    if (!x.joined || x.devAddr != addr) continue;
    // Only the low half of the counter is sent
    uint32_t fc = (x.fcntUp & 0xFFFF0000) | lo;
    if (!x.first && fc < x.fcntUp) fc += 0x10000;
    bool repeat = !x.first && fc == x.fcntUp;
    if (fc - x.fcntUp > 16384 && !x.first) return false;
    uint8_t c[4]; lora::mic(x.nwkSKey, false, addr, fc, m.data(), end, c);
    if (memcmp(c, &m[end], 4)) continue;
    x.first = false; x.fcntUp = fc; x.rssi = rx.rssi; x.snr = rx.snr; x.lastEpoch = _h.epoch();
    int port = 8 + opts < end ? m[8 + opts] : -1;
    Bytes p; if (port >= 0) { p.assign(m.begin() + 9 + opts, m.begin() + end); lora::crypt(port ? x.appSKey : x.nwkSKey, false, addr, fc, p.data(), p.size()); }
    if (!repeat && port > 0 && onData) onData(x, p, port, rx);

    // Requests from the device that expect an answer
    Bytes ans; const uint8_t* q = port == 0 ? p.data() : &m[8]; size_t qn = port == 0 ? p.size() : opts;
    for (size_t i = 0; i < qn;) {
      if (q[i] == 0x02) { ans.push_back(0x02); ans.push_back(std::max(0, std::min(254, (int)(rx.snr + 7.5f + 2.5f * (rx.sf - 7))))); ans.push_back(1); i += 1; }
      else if (q[i] == 0x0D) { uint32_t t = _h.epoch(); if (t) { ans.push_back(0x0D); put(ans, t - 315964800u + 18, 4); ans.push_back(0); } i += 1; }
      else if (q[i] == 0x05 || q[i] == 0x07 || q[i] == 0x03) i += 2;
      else if (q[i] == 0x06) i += 3;
      else i += 1;
    }
    bool confirmed = m[0] >> 5 == 4, ask = ctrl & 0x40;   // ask: the device wonders whether anybody still hears it
    if (!confirmed && !ask && ans.empty()) { if (_h.ms() - _savedMs > 300000) save(); return false; }
    Bytes d{0x60}; put(d, addr, 4); d.push_back((confirmed ? 0x20 : 0) | (ans.size() & 15)); put(d, x.fcntDown, 2);
    d.insert(d.end(), ans.begin(), ans.end());
    lora::mic(x.nwkSKey, true, addr, x.fcntDown, d.data(), d.size(), c); d.insert(d.end(), c, c + 4);
    x.fcntDown++;
    if (x.fcntDown % 32 == 0 || _h.ms() - _savedMs > 300000) save();
    tx.data = d; tx.freqHz = rx.freqHz; tx.sf = rx.sf; tx.bwKhz = rx.bwKhz; tx.tmst = rx.tmst + 1000000;
    return true;
  }
  return false;
}
}  // namespace ng
