#include "ng_wireless.h"
#include <algorithm>
#include "ng_controller.h"

namespace ng {
static uint32_t g32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static void p32(Bytes& b, uint32_t v) { for (int i = 0; i < 4; i++) b.push_back(v >> (8 * i)); }

Wireless::Wireless(Controller& c) : lora(c.hal), _c(c) {
  lora.onData = [this](const LoraDevice& d, const Bytes& p, int port, const LoraRx& rx) {
    Controller::RadioMeta m; m.name = d.name; m.rssi = (int)rx.rssi; m.fport = port;
    _c.ingest(Bus::LoRaWAN, d.devEui, p, m);
  };
}
Node* Wireless::node(const std::string& id) { for (auto& n : nodes) if (n.id == id) return &n; return nullptr; }

static void readNode(JsonObjectConst j, Node& n) {
  auto s = [&](const char* k, std::string& o) { if (j[k].is<const char*>()) o = j[k].as<const char*>(); };
  s("name", n.name); s("kind", n.kind); s("mac", n.mac); s("host", n.host); s("onUrl", n.onUrl); s("offUrl", n.offUrl);
  if (j["channels"].is<int>()) n.channels = j["channels"];
  if (j["key"].is<const char*>()) unhex(str(j["key"]), n.key);
}
void Wireless::load() {
  lora.load();
  std::string t; JsonDocument d;
  if (_c.hal.readFile("/cfg/nodes.json", t) && !deserializeJson(d, t))
    for (JsonObjectConst j : d.as<JsonArrayConst>()) { Node n; n.id = str(j["id"]); readNode(j, n); n.addedMs = _c.hal.ms(); if (validId(n.id) && n.channels > 0 && n.channels <= 32) { n.level.assign(n.channels, 0); nodes.push_back(n); } }
}
void Wireless::dump(JsonArray a, bool secrets) const {
  uint64_t now = _c.hal.ms();
  for (auto& n : nodes) {
    auto j = a.add<JsonObject>();
    j["id"] = n.id; j["name"] = n.name; j["kind"] = n.kind; j["channels"] = n.channels;
    if (!n.mac.empty()) j["mac"] = n.mac;
    if (!n.host.empty()) j["host"] = n.host;
    if (!n.onUrl.empty()) { j["onUrl"] = n.onUrl; j["offUrl"] = n.offUrl; }
    if (secrets) { j["key"] = hex(n.key); continue; }
    j["online"] = n.seenMs && now - n.seenMs < _ttl * 1000ull;
    if (n.seenMs) j["ageS"] = (uint32_t)((now - n.seenMs) / 1000);
    if (n.rssi) j["rssi"] = n.rssi;
    if (!n.error.empty()) j["error"] = n.error;
  }
}
void Wireless::saveNodes() { JsonDocument d; dump(d.to<JsonArray>(), true); std::string s; serializeJson(d, s); _c.hal.writeFile("/cfg/nodes.json", s); }

std::string Wireless::saveNode(JsonObjectConst j, std::string& id) {
  Node n; Node* old = id.empty() ? nullptr : node(id);
  if (old) n = *old;
  Node before = n;
  readNode(j, n);
  if (old && old->kind == "board") { n = before; n.name = str(j["name"], n.name.c_str()); }   // only the name of a paired board can change
  if (!old && n.kind == "board") return "Relay boards are added by pairing";
  if (n.kind != "board") {
    if (n.kind != "shelly1" && n.kind != "shelly2" && n.kind != "tasmota" && n.kind != "custom") return "Unknown kind of relay";
    if (n.kind == "custom") { for (auto* u : {&n.onUrl, &n.offUrl}) if (u->compare(0, 7, "http://")) return "Both addresses must start with http://"; }
    else if (n.host.empty() || n.host.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-:") != std::string::npos) return "Enter the relay's address, for example 192.168.1.40";
  }
  if (n.name.empty()) return "Give the relay board a name";
  if (n.channels < 1 || n.channels > 16) return "A relay board has 1 to 16 channels";
  for (auto& o : _c.outputs) if (old && o.node == n.id && o.ch >= n.channels) return "'" + o.name + "' uses a higher channel";
  if (!old) { if (nodes.size() >= 40) return "The limit of 40 relay boards is reached"; int i = 1; while (node("relay" + std::to_string(i))) i++; id = n.id = "relay" + std::to_string(i); n.addedMs = _c.hal.ms(); }
  n.level.assign(n.channels, 0); n.seenMs = 0; n.error.clear();
  if (old) *old = n; else nodes.push_back(n);
  for (auto& o : _c.outputs) if (o.node == n.id) o.sent = false;
  saveNodes();
  return "";
}
std::string Wireless::removeNode(const std::string& id) {
  for (auto& o : _c.outputs) if (o.node == id) return "'" + o.name + "' is connected to it";
  auto k = nodes.size();
  nodes.erase(std::remove_if(nodes.begin(), nodes.end(), [&](Node& n) { return n.id == id; }), nodes.end());
  if (k == nodes.size()) return "Not found";
  saveNodes(); return "";
}
void Wireless::pair(int s) { _pairUntil = s > 0 ? _c.hal.ms() + std::min(s, 300) * 1000ull : 0; }
int Wireless::pairingLeft() const { uint64_t now = _c.hal.ms(); return now < _pairUntil ? (_pairUntil - now + 999) / 1000 : 0; }

void Wireless::status(JsonObject o) const {
  auto l = o["lorawan"].to<JsonObject>(); l["available"] = loraRadio.ok; if (!loraRadio.ok) l["note"] = loraRadio.note;
  l["region"] = "EU868"; l["packets"] = lora.packets; if (!lora.lastUnknown.empty()) l["unknown"] = lora.lastUnknown;
  auto a = l["devices"].to<JsonArray>();
  for (auto& d : lora.devices) { auto j = a.add<JsonObject>(); j["devEui"] = d.devEui; j["name"] = d.name; j["joined"] = d.joined; j["last"] = d.lastEpoch; if (d.lastEpoch || d.rssi) { putNum(j["rssi"], d.rssi); putNum(j["snr"], d.snr); } }
  auto b = o["bluetooth"].to<JsonObject>(); b["available"] = ble.ok; if (!ble.ok) b["note"] = ble.note;
  o["pairing"] = pairingLeft();
}

static std::string fill(std::string u, int ch, uint32_t ttl) {
  auto rep = [&](const std::string& k, const std::string& v) { for (size_t p; (p = u.find(k)) != std::string::npos;) u.replace(p, k.size(), v); };
  rep("{ch}", std::to_string(ch)); rep("{ch1}", std::to_string(ch + 1)); rep("{ttl}", std::to_string(ttl));
  rep("{pulse}", std::to_string(100 + ttl));
  return u;
}

bool Wireless::setOutput(const std::string& id, uint8_t ch, float level, uint32_t ttl) {
  Node* n = node(id);
  if (!n || ch >= n->level.size()) return false;
  _ttl = ttl;
  uint64_t now = _c.hal.ms();
  if (n->kind == "board") { if (n->level[ch] != level) { n->level[ch] = level; n->dirty = true; } }
  else {
    // The time limit makes these relays switch off by themselves as well, when the controller stops refreshing them
    n->level[ch] = level;
    bool on = level > 0;
    std::string h = "http://" + n->host, u;
    if (n->kind == "shelly1") u = h + "/relay/{ch}?turn=" + (on ? "on&timer={ttl}" : "off");
    else if (n->kind == "shelly2") u = h + "/rpc/Switch.Set?id={ch}&on=" + (on ? "true&toggle_after={ttl}" : "false");
    else if (n->kind == "tasmota") u = h + "/cm?cmnd=Backlog%20PulseTime{ch1}%20{pulse}%3BPower{ch1}%20" + (on ? "1" : "0");
    else u = on ? n->onUrl : n->offUrl;
    _c.hal.httpCommand(n->id, fill(u, ch, ttl));
  }
  return n->seenMs ? now - n->seenMs < ttl * 1000ull : now - n->addedMs < 20000;   // a moment to answer for the first time
}
void Wireless::httpDone(const std::string& id, bool ok, const std::string& err) {
  std::lock_guard<std::recursive_mutex> g(_c.mx);
  if (Node* n = node(id)) { if (ok) { n->seenMs = _c.hal.ms(); n->error.clear(); } else n->error = err; }
}

void Wireless::send(Node& n, uint32_t ttl) {
  if (!n.nonce) return;   // nothing heard from it yet
  Bytes b; p32(b, n.nonce); p32(b, ++n.ctr); b.push_back(ttl & 255); b.push_back(ttl >> 8); b.push_back(n.level.size());
  for (float l : n.level) b.push_back(std::lround(l * 255));
  n.sentMs = _c.hal.ms(); n.dirty = false;
  _c.hal.relaySend(n.mac, relay::seal(relay::Command, b, n.key));
}
void Wireless::tick() {
  uint64_t now = _c.hal.ms();
  for (auto& n : nodes) if (n.kind == "board" && (n.dirty || now - n.sentMs >= 10000)) send(n, _ttl);
}

void Wireless::relayReceived(const Mac& from, const Bytes& f, int rssi) {
  std::lock_guard<std::recursive_mutex> g(_c.mx);
  relay::Type t; Bytes b;
  if (pairingLeft() && relay::open(f, {}, t, b) && t == relay::Hello && b.size() == 5 && b[4] >= 1 && b[4] <= 16) {
    Node* n = nullptr; for (auto& x : nodes) if (x.mac == from) n = &x;
    if (n && n->nonce == g32(&b[0]) && _c.hal.ms() - n->addedMs < 3000) return;   // already answered this one
    if (!n) {
      if (nodes.size() >= 40) return;
      Node x; int i = 1; while (node("relay" + std::to_string(i))) i++;
      x.id = "relay" + std::to_string(i); x.name = "Relay board " + std::to_string(i); x.mac = from; nodes.push_back(x); n = &nodes.back();
    }
    n->channels = b[4]; n->level.assign(n->channels, 0); n->key.resize(16); _c.hal.random(n->key.data(), 16);
    n->nonce = g32(&b[0]); n->ctr = 0; n->seenMs = 0; n->addedMs = _c.hal.ms(); n->rssi = rssi; n->dirty = true;
    for (auto& o : _c.outputs) if (o.node == n->id) o.sent = false;
    saveNodes();
    Bytes p(b.begin(), b.begin() + 4); p.insert(p.end(), n->key.begin(), n->key.end());
    _c.hal.relaySend(from, relay::seal(relay::Pair, p, {}));
    _pairUntil = 0;
    _c.event("system", "Paired " + n->name);
    return;
  }
  for (auto& n : nodes) {
    if (n.kind != "board" || n.mac != from || !relay::open(f, n.key, t, b) || t != relay::Status || b.size() < 9) continue;
    uint32_t nonce = g32(&b[0]), ctr = g32(&b[4]);
    n.rssi = rssi;
    if (nonce != n.nonce) { n.nonce = nonce; n.ctr = ctr; n.dirty = true; }        // it, or this controller, restarted: resend everything
    else if (ctr > n.ctr) { n.ctr = ctr; n.dirty = true; }
    else if (n.ctr && ctr + 2 >= n.ctr) {                                  // it confirms a fresh command, so it is really there
      n.seenMs = _c.hal.ms();
      size_t at = 9 + b[8];
      // Every input is a sensor of its own, named after the board: RELAY1-IN2. Unused ones stay out of the list of new sensors
      if (b.size() >= at + 2) for (int i = 0; i < b[at] && i < 8; i++) {
        bool on = b[at + 1] >> i & 1; std::string dev = n.id + "-in" + std::to_string(i + 1), up = dev; for (auto& ch : up) ch = toupper((unsigned char)ch);
        if (!on && std::none_of(_c.sensors.begin(), _c.sensors.end(), [&](const Sensor& s) { return s.conn.dev == up; })) continue;
        std::string text = on ? "{\"closed\":1}" : "{\"closed\":0}"; Controller::RadioMeta m; m.name = n.name + ", input " + std::to_string(i + 1); m.rssi = rssi;
        _c.ingest(Bus::Push, dev, Bytes(text.begin(), text.end()), m);
      }
    }
    if (n.dirty) send(n, _ttl);
    return;
  }
}
bool Wireless::loraReceived(const LoraRx& rx, LoraTx& tx) { std::lock_guard<std::recursive_mutex> g(_c.mx); return lora.received(rx, tx); }
}  // namespace ng
