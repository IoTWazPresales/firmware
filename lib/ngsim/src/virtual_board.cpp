#include "virtual_board.h"
#include <algorithm>
#include <cmath>
#include "ng_driver.h"

namespace ngsim {
VirtualBoard::VirtualBoard() { relayBoot(); }

double VirtualBoard::noise(double a) { _seed = _seed * 1103515245u + 12345u; return ((_seed >> 16 & 0x7FFF) / 16383.5 - 1) * a; }
void VirtualBoard::random(uint8_t* o, size_t n) { while (n--) { _seed = _seed * 1103515245u + 12345u; *o++ = _seed >> 16; } }

void VirtualBoard::advance(uint32_t ms) {
  now += ms;
  if (!plants) return;
  for (double s = ms / 1000.0; s > 0; s -= 10) step(std::min(s, 10.0));
}

// Outputs: 1 lights, 2 extractor fan, 3 pump area 1, 4 pump area 2. Relays: 1 heater, 2 pH-down doser
void VirtualBoard::step(double s) {
  Room& r = room;
  uint32_t t = epoch() ? epoch() : now / 1000;
  double day = 2 * M_PI * ((t % 86400) / 86400.0 - 0.375);   // warmest at 15:00 UTC
  r.outside = 17 + 7 * std::sin(day); r.outsideRh = 55 - 15 * std::sin(day);
  r.light = level[0]; r.fan = level[1]; r.pump[0] = level[2]; r.pump[1] = level[3]; r.heater = level[4]; r.phDown = level[5];
  double wet = (r.soil[0] + r.soil[1]) / 200, h = s / 3600;
  double ex = 0.6 + 14 * r.fan;      // air changes per hour
  double k = 1 - std::exp(-ex * h);
  r.air += (r.outside - r.air) * k + (9 * r.light + 8 * r.heater) * h - (r.air - r.outside) * 0.25 * h;
  r.rh += (r.outsideRh - r.rh) * k + (18 * r.light + 6) * wet * h * 1.6 - (r.heater * 8) * h;
  r.rh = std::clamp(r.rh, 15.0, 99.0);
  r.co2 += (420 - r.co2) * k - 60 * r.light * h + 15 * (1 - r.light) * h;
  r.co2 = std::clamp(r.co2, 250.0, 5000.0);
  r.par = 650 * r.light;
  for (int i = 0; i < 2; i++) {
    bool water = r.pump[i] > 0 && r.tank > 0 && !tankEmpty && !pumpBlocked;
    if (water) { r.soil[i] += 0.12 * s * r.pump[i]; r.tank -= 0.004 * s; _flow += 7.5 * 4 * s; }
    r.soil[i] -= (0.25 + 1.1 * r.light) * (r.soil[i] / 50) * h * (i ? 1.15 : 1);
    r.soil[i] = std::clamp(r.soil[i], 3.0, 100.0);
  }
  if (r.tank <= 0) { r.tank = 0; tankEmpty = true; }
  r.ph += 0.02 * h - 0.02 * s * r.phDown;
  r.ph = std::clamp(r.ph, 3.0, 9.0);
  r.water += (r.air - r.water) * 0.15 * h;
  _pulses = (uint32_t)_flow;
}

static void word(Bytes& b, double v) { uint16_t w = (uint16_t)std::clamp(std::lround(v), 0L, 65535L); b.push_back(w >> 8); b.push_back(w & 0xFF); b.push_back(crc8Sensirion(&b[b.size() - 2], 2)); }

bool VirtualBoard::i2c(uint8_t ch, uint8_t addr, const uint8_t* w, size_t wn, uint8_t* r, size_t rn) {
  bool sht = ch == 0 && addr == 0x44 && !dead.count("sht31");
  bool scd = ch == 1 && addr == 0x62 && !dead.count("scd41");
  bool ezo = ch == 2 && addr == 0x63 && !dead.count("ph");
  if (!sht && !scd && !ezo) return false;
  uint16_t key = ch << 8 | addr;
  Bytes& out = _reply[key];
  if (wn) {
    uint16_t cmd = wn >= 2 ? w[0] << 8 | w[1] : w[0];
    out.clear();
    if (sht) {
      if (cmd == 0x2400) { word(out, (room.air + noise(0.05) + 45) / 175 * 65535); word(out, (room.rh + noise(0.3)) / 100 * 65535); }
      else if (cmd == 0xF32D) word(out, 0x8010);
      else return false;
    } else if (scd) {
      if (cmd == 0xEC05) { word(out, room.co2 + noise(8)); word(out, (room.air + 0.4 + 45) / 175 * 65535); word(out, room.rh / 100 * 65535); }
      else if (cmd == 0x3682) { word(out, 0xF896); word(out, 0x9F07); word(out, 0x3BBE); }
    } else {
      std::string s;
      if (w[0] == 'R') { char b[8]; snprintf(b, sizeof b, "%.2f", room.ph + noise(0.01)); s = b; }
      if (w[0] == 'I') s = "?I,pH,2.12";
      out.push_back(1); out.insert(out.end(), s.begin(), s.end()); out.resize(16, 0);
    }
  }
  if (rn) { if (out.size() < rn) return false; std::copy(out.begin(), out.begin() + rn, r); }
  return true;
}

size_t VirtualBoard::modbus(uint8_t bus, uint32_t baud, char, const uint8_t* tx, size_t n, uint8_t* rx, size_t max) {
  // A 7-in-1 soil probe at address 1 on bus 1 and a PAR sensor at address 2 on bus 2
  bool npk = bus == 0 && tx[0] == 1 && baud == 9600 && !dead.count("npk");
  bool par = bus == 1 && tx[0] == 2 && baud == 4800 && !dead.count("par");
  if (n != 8 || (!npk && !par)) return 0;
  uint16_t reg = tx[2] << 8 | tx[3], cnt = tx[4] << 8 | tx[5];
  Bytes b{tx[0], tx[1]};
  if (tx[1] != 3) { b[1] |= 0x80; b.push_back(1); }
  else {
    b.push_back(cnt * 2);
    for (int i = 0; i < cnt; i++) {
      double v = 0;
      if (par) { if (reg + i > 0) { b = {tx[0], 0x83, 2}; break; } v = room.par + noise(4); }
      else switch (reg + i) {
        case 0x06: v = 640; break;
        case 0x12: v = room.soil[1] * 10; break;
        case 0x13: v = room.water * 10; break;
        case 0x15: v = 1350 + noise(20); break;
        case 0x1E: v = 82; break;
        case 0x1F: v = 36; break;
        case 0x20: v = 145; break;
      }
      uint16_t w = std::max(0.0, v);
      b.push_back(w >> 8); b.push_back(w & 0xFF);
    }
  }
  uint16_t c = modbusCrc(b.data(), b.size());
  b.push_back(c & 0xFF); b.push_back(c >> 8);
  std::copy(b.begin(), b.end(), rx);
  return b.size();
}

bool VirtualBoard::analogMv(uint8_t port, float& mv) {
  if (fixedMv >= 0) { mv = fixedMv; return true; }
  if (port > 1) { mv = 0; return true; }
  mv = dead.count(port ? "soil2" : "soil1") ? 5 : 2600 - 14 * room.soil[port] + noise(6);   // unplugged = pulled low
  return true;
}
bool VirtualBoard::digital(uint8_t port, bool& l) {
  if (port == 3) { l = !leak; return true; }
  if (port == 4) { l = tankEmpty; return true; }
  l = true; return true;
}
std::vector<uint64_t> VirtualBoard::oneWireScan(uint8_t port) { return port == 2 && !dead.count("water") ? std::vector<uint64_t>{WATER_ROM} : std::vector<uint64_t>{}; }
bool VirtualBoard::ds18b20(uint8_t port, uint64_t rom, float& c) { if (port != 2 || rom != WATER_ROM || dead.count("water")) return false; c = std::round((room.water + noise(0.05)) * 16) / 16; return true; }

bool VirtualBoard::outputCurrent(uint8_t ch, float& a) {
  if (ch > 3) return false;   // relays have no current sensing on this board
  static const float full[4] = {3.2f, 0.9f, 1.4f, 1.4f};
  a = level[ch] * full[ch];
  if (ch == 2 && shortCircuit && level[ch] > 0) a = 9;
  if (ch >= 2 && pumpBlocked) a *= 0.02f;
  return true;
}
void VirtualBoard::relayBoot() {
  relayBoard.reset(new RelayNode(4, 777, {[this](const Mac&, const Bytes& f) { if (!relayDown) _fromRelay.push_back(f); }, [](int, float) {}, [](const std::string&, const Bytes&) {}}));
}
void VirtualBoard::pump(Wireless& w) {
  relayBoard->tick(now);
  while (!_toRelay.empty() || !_fromRelay.empty()) {
    auto a = std::move(_toRelay), b = std::move(_fromRelay); _toRelay.clear(); _fromRelay.clear();
    for (auto& f : a) relayBoard->received("001122334455", f, now);
    for (auto& f : b) w.relayReceived(RELAY_MAC, f, -58);
  }
  if (loraOff || now < _lora.next) return;
  // The sensor: asks to join until it is let in, then reports every ten minutes (a Dragino LSE01 message)
  Bytes key; unhex(LORA_KEY, key); Aes128 app(key.data());
  LoraRx rx; LoraTx tx; rx.rssi = -87; rx.snr = 8; rx.tmst = now * 1000;
  uint8_t c[16];
  if (!_lora.joined) {
    Bytes e; unhex(LORA_EUI, e); std::reverse(e.begin(), e.end());
    Bytes m{0}; m.resize(9, 0); m.insert(m.end(), e.begin(), e.end()); uint16_t n = ++_lora.nonce; m.push_back(n & 255); m.push_back(n >> 8);
    app.cmac(m.data(), m.size(), c); m.insert(m.end(), c, c + 4); rx.data = m; _lora.next = now + 30000;
    if (!w.loraReceived(rx, tx) || tx.data.size() != 33) return;
    Bytes d(tx.data.begin() + 1, tx.data.end()); app.encrypt(&d[0]); app.encrypt(&d[16]);
    Bytes h{0x20}; h.insert(h.end(), d.begin(), d.end() - 4); app.cmac(h.data(), h.size(), c);
    if (!std::equal(c, c + 4, d.end() - 4)) return;
    for (int k = 1; k <= 2; k++) { Bytes b{(uint8_t)k}; b.insert(b.end(), d.begin(), d.begin() + 6); b.push_back(n & 255); b.push_back(n >> 8); b.resize(16, 0); app.encrypt(b.data()); (k == 1 ? _lora.nwk : _lora.app) = b; }
    _lora.addr = d[6] | d[7] << 8 | d[8] << 16 | (uint32_t)d[9] << 24; _lora.joined = true; _lora.up = 0; _lora.next = now + 5000;
    return;
  }
  _lora.next = now + 600000;
  auto w16 = [](Bytes& b, double v) { uint16_t x = (int16_t)std::lround(v); b.push_back(x >> 8); b.push_back(x & 255); };
  Bytes p; w16(p, 3620); w16(p, 0); w16(p, (room.soil[1] + noise(0.4)) * 100); w16(p, room.water * 100); w16(p, 480 + noise(10)); p.push_back(0);
  lora::crypt(_lora.app, false, _lora.addr, _lora.up, p.data(), p.size());
  Bytes m{0x40}; for (int i = 0; i < 4; i++) m.push_back(_lora.addr >> (8 * i)); m.push_back(0x80); m.push_back(_lora.up & 255); m.push_back(_lora.up >> 8); m.push_back(2); m.insert(m.end(), p.begin(), p.end());
  lora::mic(_lora.nwk, false, _lora.addr, _lora.up, m.data(), m.size(), c); m.insert(m.end(), c, c + 4);
  _lora.up++; rx.data = m;
  w.loraReceived(rx, tx);
}
std::vector<std::string> VirtualBoard::listFiles(const std::string& d) {
  std::vector<std::string> o;
  for (auto& f : files) if (f.first.compare(0, d.size() + 1, d + "/") == 0) o.push_back(f.first.substr(d.size() + 1));
  return o;
}
}  // namespace ngsim
