#include "ng_relay.h"
#include <cmath>
#include "ng_util.h"

namespace ng {
namespace relay {
static const Bytes NOKEY(16, 0);
Bytes seal(Type t, const Bytes& body, const Bytes& key) {
  Bytes f{'N', 'G', 1, t};
  f.insert(f.end(), body.begin(), body.end());
  uint8_t m[16]; Aes128((key.size() == 16 ? key : NOKEY).data()).cmac(f.data(), f.size(), m);
  f.insert(f.end(), m, m + 8);
  return f;
}
bool open(const Bytes& f, const Bytes& key, Type& t, Bytes& body) {
  if (f.size() < 12 || f.size() > 250 || f[0] != 'N' || f[1] != 'G' || f[2] != 1) return false;
  uint8_t m[16]; Aes128((key.size() == 16 ? key : NOKEY).data()).cmac(f.data(), f.size() - 8, m);
  uint8_t d = 0; for (int i = 0; i < 8; i++) d |= m[i] ^ f[f.size() - 8 + i];
  if (d) return false;
  t = (Type)f[3]; body.assign(f.begin() + 4, f.end() - 8);
  return true;
}
}  // namespace relay
using namespace relay;
static void p32(Bytes& b, uint32_t v) { for (int i = 0; i < 4; i++) b.push_back(v >> (8 * i)); }
static uint32_t g32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

void RelayNode::allOff() { for (size_t i = 0; i < _level.size(); i++) { _level[i] = 0; _io.set(i, 0); } }
void RelayNode::status() {
  Bytes b; p32(b, _nonce); p32(b, _ctr); b.push_back(_level.size());
  for (float l : _level) b.push_back(std::lround(l * 255));
  if (!_inputs.empty()) { b.push_back(_inputs.size()); uint8_t bits = 0; for (size_t i = 0; i < _inputs.size(); i++) bits |= _inputs[i] << i; b.push_back(bits); }   // older controllers skip this
  _io.send(gateway, seal(Status, b, key));
}
void RelayNode::input(size_t i, bool on) {
  if (i >= 8) return;
  if (i >= _inputs.size()) _inputs.resize(i + 1, 0);
  if (_inputs[i] != on) { _inputs[i] = on; _nextSend = 0; }
}
void RelayNode::tick(uint64_t now) {
  if (_offAt && now >= _offAt) { _offAt = 0; allOff(); }
  if (now < _nextSend) return;
  if (pairing(now)) { _nextSend = now + 1000; Bytes b; p32(b, _nonce); b.push_back(_level.size()); _io.send(MAC_ALL, seal(Hello, b, {})); }
  else if (key.size() == 16) { _nextSend = now + 5000; status(); }
}
void RelayNode::received(const Mac& from, const Bytes& f, uint64_t now) {
  Type t; Bytes b;
  if (pairing(now)) {
    if (!open(f, {}, t, b) || t != Pair || b.size() != 20 || g32(&b[0]) != _nonce) return;
    key.assign(b.begin() + 4, b.end()); gateway = from; _pairUntil = 0; _nextSend = 0; _ctr = 0;
    _io.remember(gateway, key);
    return;
  }
  if (from != gateway || key.size() != 16 || !open(f, key, t, b) || t != Command || b.size() < 11) return;
  uint32_t nonce = g32(&b[0]), ctr = g32(&b[4]); uint16_t ttl = b[8] | b[9] << 8; size_t n = b[10];
  if (nonce != _nonce || ctr <= _ctr || b.size() < 11 + n) return;
  _ctr = ctr; _lastCmd = now;
  _offAt = now + std::min<uint32_t>(ttl, 300) * 1000ull;
  for (size_t i = 0; i < n && i < _level.size(); i++) { _level[i] = b[11 + i] / 255.0f; _io.set(i, _level[i]); }
  status();
  _nextSend = now + 5000;
}
}  // namespace ng
