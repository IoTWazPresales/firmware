#include "ng_driver.h"
#include <cstring>
#include "ng_expr.h"

namespace ng {

static const struct { Bus b; const char* n; } kBuses[] = {
    {Bus::I2C, "i2c"}, {Bus::Modbus, "modbus"}, {Bus::Analog, "analog"}, {Bus::Digital, "digital"},
    {Bus::Pulse, "pulse"}, {Bus::OneWire, "onewire"}, {Bus::Dht, "dht"}, {Bus::LoRaWAN, "lorawan"},
    {Bus::Ble, "ble"}, {Bus::Push, "push"}};
const char* busName(Bus b) { for (auto& k : kBuses) if (k.b == b) return k.n; return "?"; }
bool parseBus(const std::string& s, Bus& b) { for (auto& k : kBuses) if (s == k.n) { b = k.b; return true; } return false; }

bool validInput(const std::string& s) { return s.empty() || s == "direct" || s == "0-10v" || s == "4-20ma"; }
void Conn::load(JsonVariantConst j) {
  port = j["port"] | 0; addr = j["addr"] | 0; baud = j["baud"] | 0;
  dev = str(j["dev"]); input = str(j["input"]);
  for (auto& c : dev) c = toupper((unsigned char)c);
  rom = strtoull(str(j["rom"], "0").c_str(), nullptr, 16);
}
void Conn::save(JsonObject j) const {
  j["port"] = port;
  if (addr) j["addr"] = addr;
  if (baud) j["baud"] = baud;
  if (!dev.empty()) j["dev"] = dev;
  if (!input.empty()) j["input"] = input;
  if (rom) { char b[20]; snprintf(b, sizeof b, "%016llX", (unsigned long long)rom); j["rom"] = b; }
}

uint16_t modbusCrc(const uint8_t* d, size_t n) {
  uint16_t c = 0xFFFF;
  while (n--) { c ^= *d++; for (int i = 0; i < 8; i++) c = c & 1 ? (c >> 1) ^ 0xA001 : c >> 1; }
  return c;
}
uint8_t crc8Sensirion(const uint8_t* d, size_t n) {
  uint8_t c = 0xFF;
  while (n--) { c ^= *d++; for (int i = 0; i < 8; i++) c = c & 0x80 ? (c << 1) ^ 0x31 : c << 1; }
  return c;
}

// ---------------------------------------------------------------- parsing ---
static size_t typeSize(const std::string& t) {
  if (t == "u8" || t == "s8") return 1;
  if (t == "u16be" || t == "u16le" || t == "s16be" || t == "s16le") return 2;
  if (t == "u24be" || t == "u24le") return 3;
  if (t == "u32be" || t == "u32le" || t == "s32be" || t == "s32le" || t == "f32be" || t == "f32le" || t == "f32bs") return 4;
  if (t == "ascii") return 1;  // a number written as text, e.g. "6.98"
  return 0;
}

static bool parseSteps(JsonVariantConst arr, Bus bus, std::vector<Step>& out, std::string& err) {
  if (arr.isNull()) return true;
  if (!arr.is<JsonArrayConst>() || arr.size() > 24) { err = "steps must be a list of at most 24"; return false; }
  for (JsonVariantConst s : arr.as<JsonArrayConst>()) {
    Step st;
    if (s["delay"].is<int>()) {
      st.kind = Step::Delay; st.ms = s["delay"];
      if (st.ms > 5000) { err = "a delay can be at most 5000 ms"; return false; }
    } else if (bus == Bus::Modbus) {
      st.kind = Step::Regs;
      if (!s["reg"].is<int>()) { err = "every Modbus step needs 'reg'"; return false; }
      st.reg = s["reg"]; st.count = s["count"] | 1; st.fn = s["fn"] | 3;
      if (st.count < 1 || st.count > 100 || (st.fn != 3 && st.fn != 4)) { err = "Modbus steps need fn 3 or 4 and count 1 to 100"; return false; }
    } else if (s["waitBit"].is<JsonObjectConst>()) {
      auto w = s["waitBit"];
      st.kind = Step::WaitBit; st.ms = w["timeout"] | 500;
      if (!unhex(str(w["reg"]), st.data)) { err = "waitBit.reg must be hex"; return false; }
      st.mask = w["mask"] | 0; st.want = w["want"] | 0;
      if (st.ms > 5000) { err = "waitBit.timeout can be at most 5000 ms"; return false; }
    } else {
      bool hasRead = s["read"].is<int>();
      if (!unhex(str(s[hasRead ? "from" : "write"]), st.data)) { err = "bytes must be written as hex, e.g. \"24 00\""; return false; }
      st.kind = hasRead ? Step::Read : Step::Write;
      if (hasRead) {
        st.count = s["read"]; st.crc8 = str(s["crc"]) == "sensirion";
        if (st.count < 1 || st.count > 128) { err = "a read can be 1 to 128 bytes"; return false; }
        if (st.crc8 && st.count % 3) { err = "a read with a Sensirion CRC must be a multiple of 3 bytes"; return false; }
      } else if (st.data.empty()) { err = "a step needs write, read or delay"; return false; }
    }
    out.push_back(st);
  }
  return true;
}

static bool parseFields(JsonVariantConst arr, bool value, std::vector<Field>& out, std::string& err) {
  if (arr.size() > 40) { err = "at most 40 values per driver"; return false; }
  for (JsonVariantConst v : arr.as<JsonArrayConst>()) {
    Field f;
    f.id = str(v["id"]);
    if (!validId(f.id) || f.id.find('-') != std::string::npos) { err = "every value needs an id made of letters, digits and _"; return false; }
    for (auto& o : out) if (o.id == f.id) { err = "value id '" + f.id + "' is used twice"; return false; }
    f.label = str(v["label"], f.id.c_str());
    f.quantity = str(v["quantity"], f.id.c_str());
    f.unit = str(v["unit"]);
    f.type = str(v["type"], "u16be");
    f.expr = str(v["expr"], "x");
    f.at = v["at"] | 0;
    f.min = num(v["min"]); f.max = num(v["max"]);
    f.hidden = v["hidden"] | false;
    f.required = v["required"] | false;
    f.tag = str(v["tag"]); f.path = str(v["path"]);
    if (!typeSize(f.type)) { err = "unknown number type '" + f.type + "'"; return false; }
    if (f.at < 0 || f.at > 250) { err = "'at' must be 0 to 250"; return false; }
    if (value) {
      // Try the formula once so a typo is caught when saving, not at night
      double d; std::string e;
      evalExpr(f.expr, [](const std::string&, double& x) { x = 1; return true; }, d, e);
      if (!e.empty() && e != "result is not a number") { err = "formula of '" + f.id + "': " + e; return false; }
    }
    out.push_back(f);
  }
  return true;
}

DriverPtr Driver::parse(const std::string& text, std::string& err) {
  if (text.size() > 12000) { err = "driver file is too large"; return nullptr; }
  JsonDocument doc;
  auto e = deserializeJson(doc, text);
  if (e) { err = std::string("not valid JSON: ") + e.c_str(); return nullptr; }
  auto d = std::make_shared<Driver>();
  d->id = str(doc["id"]);
  if (!validId(d->id)) { err = "id must be 1-32 letters, digits, - or _"; return nullptr; }
  d->name = str(doc["name"], d->id.c_str());
  d->maker = str(doc["maker"]);
  if (!parseBus(str(doc["bus"]), d->bus)) { err = "bus must be i2c, modbus, analog, digital, pulse, onewire, dht, lorawan, ble or push"; return nullptr; }
  for (JsonVariantConst a : doc["addresses"].as<JsonArrayConst>()) d->addresses.push_back(a.as<int>());
  d->baud = doc["baud"] | 9600;
  d->parity = str(doc["parity"], "N")[0];
  d->dhtType = doc["dhtType"] | 22;
  d->input = str(doc["input"]);
  if (!validInput(d->input)) { err = "input must be direct, 0-10v or 4-20ma"; return nullptr; }
  d->format = str(doc["format"], d->bus == Bus::Push ? "json" : "fixed");
  if (d->format != "fixed" && d->format != "tlv" && d->format != "lpp" && d->format != "json") { err = "format must be fixed, tlv, lpp or json"; return nullptr; }
  d->staleS = doc["stale"] | 0;
  d->fport = doc["fport"] | 0;
  d->bleName = str(doc["ble"]["name"]);
  d->bleCompany = doc["ble"]["company"] | -1;
  d->bleService = str(doc["ble"]["service"]);
  if (d->bus == Bus::Ble && d->bleName.empty() && d->bleCompany < 0 && d->bleService.empty()) { err = "a Bluetooth driver needs ble.name, ble.company or ble.service"; return nullptr; }
  JsonVariantConst det = doc["detect"];
  if (det.is<JsonObjectConst>()) {
    d->hasDetect = true;
    if (!parseSteps(det["steps"], d->bus, d->detect, err)) return nullptr;
    if (!unhex(str(det["equals"]), d->detectEquals)) { err = "detect.equals must be hex"; return nullptr; }
  }
  if (!parseSteps(doc["init"], d->bus, d->init, err) || !parseSteps(doc["coefRead"], d->bus, d->coefRead, err) ||
      !parseSteps(doc["read"], d->bus, d->read, err) || !parseFields(doc["coef"], false, d->coef, err) ||
      !parseFields(doc["values"], true, d->values, err)) return nullptr;
  if (d->values.empty()) { err = "a driver needs at least one value"; return nullptr; }
  if ((d->bus == Bus::I2C || d->bus == Bus::Modbus) && d->read.empty()) { err = "a wired digital driver needs read steps"; return nullptr; }
  if (d->bus == Bus::I2C && d->addresses.empty()) { err = "an I2C driver needs addresses"; return nullptr; }
  for (auto a : d->addresses) if (a < 1 || a > 247) { err = "addresses must be 1 to 247"; return nullptr; }
  if (d->format == "tlv") for (auto& f : d->values) { Bytes t; if (f.at == 0 && (!unhex(f.tag, t) || t.empty()) && !f.hidden) { err = "tlv values need a hex tag"; return nullptr; } }
  serializeJson(doc, d->json);
  return d;
}

// --------------------------------------------------------------- decoding ---
static bool extract(const Bytes& b, size_t at, const std::string& t, double& out) {
  size_t n = typeSize(t);
  if (!n || at + n > b.size()) return false;
  const uint8_t* p = &b[at];
  if (t == "ascii") {
    std::string s(b.begin() + at, b.end());
    char* e;
    out = strtod(s.c_str(), &e);
    return e != s.c_str() && std::isfinite(out);
  }
  uint32_t v = 0;
  bool le = t.size() > 2 && t.substr(t.size() - 2) == "le";
  if (t == "f32bs") v = uint32_t(p[2]) << 24 | uint32_t(p[3]) << 16 | uint32_t(p[0]) << 8 | p[1];  // word-swapped Modbus float
  else for (size_t i = 0; i < n; i++) v = v << 8 | p[le ? n - 1 - i : i];
  if (t[0] == 'f') { float f; memcpy(&f, &v, 4); out = f; return std::isfinite(f); }
  if (t[0] == 's') out = n == 1 ? (double)(int8_t)v : n == 2 ? (double)(int16_t)v : (double)(int32_t)v;
  else out = v;
  return true;
}

using RawFn = std::function<bool(const Field&, double&)>;
static void compute(const Driver& d, const RawFn& raw, const std::map<std::string, double>& coef, ReadResult& r) {
  std::map<std::string, double> done;
  for (auto& f : d.values) {
    double x = NAN;
    bool have = raw(f, x);
    // A formula that never uses x may be built purely from earlier values
    double v; std::string err;
    bool usedX = false;
    bool ok = evalExpr(f.expr, [&](const std::string& n, double& o) {
      if (n == "x") { usedX = true; o = x; return have; }
      auto a = done.find(n); if (a != done.end()) { o = a->second; return true; }
      auto c = coef.find(n); if (c != coef.end()) { o = c->second; return true; }
      return false;
    }, v, err);
    if (!ok) {
      if (usedX && !have) { if (d.format == "fixed") r.bad[f.id] = "not in the reply"; }  // tlv/lpp/json payloads may leave values out
      else r.bad[f.id] = err;
      continue;
    }
    if ((std::isfinite(f.min) && v < f.min) || (std::isfinite(f.max) && v > f.max)) {
      char b[80]; snprintf(b, sizeof b, "%.4g is outside %.4g to %.4g", v, f.min, f.max);
      r.bad[f.id] = b;
      continue;
    }
    done[f.id] = v;
    if (!f.hidden) r.values[f.id] = (float)v;
  }
  for (auto& f : d.values) if (f.required && r.bad.count(f.id)) {
    r.error = f.label + ": " + r.bad[f.id];
    r.values.clear();
    break;
  }
  r.ok = !r.values.empty();
  if (!r.ok && r.error.empty()) r.error = r.bad.empty() ? "no known values in the data" : r.bad.begin()->first + ": " + r.bad.begin()->second;
}

static int lppSize(uint8_t t) {
  switch (t) {
    case 0x00: case 0x01: case 0x66: case 0x68: case 0x78: return 1;
    case 0x02: case 0x03: case 0x65: case 0x67: case 0x73: case 0x74: case 0x75: case 0x7D: case 0x80: return 2;
    case 0x71: case 0x86: return 6;
    case 0x64: case 0x76: case 0x82: case 0x83: case 0x85: return 4;
    case 0x88: return 9;
  }
  return -1;
}

ReadResult decodePayload(const Driver& d, const Bytes& p, const DriverState& st) {
  ReadResult r;
  r.raw = p;
  if (d.format == "json") {
    JsonDocument doc;
    if (deserializeJson(doc, p.data(), p.size())) { r.error = "not valid JSON"; return r; }
    ReadResult j = decodeJson(d, doc.as<JsonVariantConst>());
    j.raw = p;
    return j;
  }
  if (d.format == "fixed") {
    compute(d, [&](const Field& f, double& x) { return extract(p, f.at, f.type, x); }, st.coef, r);
    return r;
  }
  // tlv and lpp: channel byte + type byte + data. Walk it once, remember where each tag starts.
  std::map<std::string, size_t> pos;
  std::map<std::string, size_t> lens;
  for (auto& f : d.values) if (!f.tag.empty()) {
    size_t end = f.at + typeSize(f.type);
    Bytes t; unhex(f.tag, t);
    auto& l = lens[hex(t)];
    if (end > l) l = end;
  }
  size_t i = 0;
  while (i + 2 <= p.size()) {
    std::string tag = hex(&p[i], 2);
    int len = d.format == "lpp" ? lppSize(p[i + 1]) : (lens.count(tag) ? (int)lens[tag] : -1);
    if (len < 0 || i + 2 + len > p.size()) break;  // unknown block: its length is unknown, so stop safely
    pos.emplace(tag, i + 2);
    i += 2 + len;
  }
  compute(d, [&](const Field& f, double& x) {
    Bytes t; unhex(f.tag, t);
    auto it = pos.find(hex(t));
    return it != pos.end() && extract(p, it->second + f.at, f.type, x);
  }, st.coef, r);
  return r;
}

ReadResult decodeJson(const Driver& d, JsonVariantConst j) {
  ReadResult r;
  compute(d, [&](const Field& f, double& x) {
    JsonVariantConst v = j;
    std::string path = f.path.empty() ? f.id : f.path;
    size_t s = 0;
    while (s <= path.size()) {
      size_t e = path.find('.', s);
      if (e == std::string::npos) e = path.size();
      std::string k = path.substr(s, e - s);
      v = (!k.empty() && isdigit((unsigned char)k[0]) && v.is<JsonArrayConst>()) ? v[atoi(k.c_str())] : v[k];
      s = e + 1;
    }
    if (v.is<bool>()) { x = v.as<bool>(); return true; }
    if (!v.is<double>()) return false;
    x = v.as<double>();
    return true;
  }, {}, r);
  return r;
}

// ------------------------------------------------------------------ wired ---
bool modbusRead(Hal& h, uint8_t bus, uint32_t baud, char parity, uint8_t addr, uint8_t fn, uint16_t reg, uint16_t count,
                Bytes& out, std::string& err) {
  uint8_t tx[8] = {addr, fn, uint8_t(reg >> 8), uint8_t(reg), uint8_t(count >> 8), uint8_t(count)};
  uint16_t c = modbusCrc(tx, 6);
  tx[6] = c & 0xFF; tx[7] = c >> 8;
  uint8_t rx[256];
  size_t n = h.modbus(bus, baud, parity, tx, 8, rx, sizeof rx);
  if (n == 0) { err = "no answer from address " + std::to_string(addr); return false; }
  if (n < 5 || modbusCrc(rx, n - 2) != (rx[n - 2] | rx[n - 1] << 8)) { err = "garbled answer (check A/B wiring, baud rate and duplicate addresses)"; return false; }
  if (rx[0] != addr) { err = "answer came from another address"; return false; }
  if (rx[1] == (fn | 0x80)) { err = "sensor refused register " + std::to_string(reg) + " (code " + std::to_string(rx[2]) + ")"; return false; }
  if (rx[1] != fn || rx[2] != count * 2 || n != size_t(count) * 2 + 5) { err = "answer has the wrong length"; return false; }
  out.insert(out.end(), rx + 3, rx + 3 + count * 2);
  return true;
}

static bool runSteps(Hal& h, const Driver& d, const Conn& c, const std::vector<Step>& steps, Bytes& out, std::string& err) {
  for (auto& s : steps) {
    switch (s.kind) {
      case Step::Delay: h.delayMs(s.ms); break;
      case Step::Write:
        if (!h.i2c(c.port, c.addr, s.data.data(), s.data.size(), nullptr, 0)) { err = "sensor does not answer on I2C"; return false; }
        break;
      case Step::WaitBit: {
        uint64_t t0 = h.ms();
        for (;;) {
          uint8_t v;
          if (!h.i2c(c.port, c.addr, s.data.data(), s.data.size(), &v, 1)) { err = "sensor does not answer on I2C"; return false; }
          if ((v & s.mask) == s.want) break;
          if (h.ms() - t0 > s.ms) { err = "sensor was not ready in time"; return false; }
          h.delayMs(5);
        }
        break;
      }
      case Step::Read: {
        Bytes b(s.count);
        if (!h.i2c(c.port, c.addr, s.data.empty() ? nullptr : s.data.data(), s.data.size(), b.data(), b.size())) { err = "sensor does not answer on I2C"; return false; }
        if (s.crc8) {
          for (size_t i = 0; i + 2 < b.size(); i += 3) {
            if (crc8Sensirion(&b[i], 2) != b[i + 2]) { err = "checksum error"; return false; }
            out.push_back(b[i]); out.push_back(b[i + 1]);
          }
        } else out.insert(out.end(), b.begin(), b.end());
        break;
      }
      case Step::Regs:
        if (!modbusRead(h, c.port, c.baud ? c.baud : d.baud, d.parity, c.addr, s.fn, s.reg, s.count, out, err)) return false;
        break;
    }
  }
  return true;
}

ReadResult readSensor(Hal& h, const Driver& d, const Conn& c, DriverState& st) {
  ReadResult r;
  auto direct = [&](bool ok, std::vector<double> xs, const char* err) {
    if (!ok) { r.error = err; return r; }
    compute(d, [&](const Field& f, double& x) { if (f.at >= (int)xs.size()) return false; x = xs[f.at]; return true; }, {}, r);
    return r;
  };
  switch (d.bus) {
    case Bus::Analog: {
      float mv; if (!h.analogMv(c.port, mv)) return direct(false, {}, "analog port cannot be read");
      const std::string& in = c.input.empty() ? d.input : c.input;
      if (in == "0-10v") mv *= 4.3f;                 // 33k over 10k on the board: x is the voltage at the connector
      else if (in == "4-20ma") {                     // 150 ohm on the board: x is the current in mA
        mv /= 150;
        if (mv < 3.6f) return direct(false, {}, "No current. Check the wires, the sensor's supply and the port's jumper");
        if (mv > 20.6f) return direct(false, {}, "Too much current. Check the wires and the sensor");
      }
      return direct(true, {mv}, "");
    }
    case Bus::Digital: { bool l; bool ok = h.digital(c.port, l); return direct(ok, {l ? 1.0 : 0.0}, "port cannot be read"); }
    case Bus::Dht: { float t, rh; bool ok = h.dht(c.port, d.dhtType, t, rh); return direct(ok, {t, rh}, "sensor does not answer"); }
    case Bus::OneWire: { float t; bool ok = h.ds18b20(c.port, c.rom, t); return direct(ok, {t}, "sensor does not answer"); }
    case Bus::Pulse: {
      uint32_t p;
      if (!h.pulses(c.port, p)) { r.error = "port cannot count pulses"; return r; }
      uint64_t now = h.ms();
      bool first = !st.pulseSeen;
      double dt = (now - st.lastPulseMs) / 1000.0;
      double dp = uint32_t(p - st.lastPulses);
      st.pulseSeen = true; st.lastPulses = p; st.lastPulseMs = now;
      if (first || dt <= 0) return direct(true, {0, 0}, "");
      return direct(true, {dp / dt, dp}, "");
    }
    case Bus::I2C:
    case Bus::Modbus: {
      Bytes junk;
      if (!st.inited) {
        if (!runSteps(h, d, c, d.init, junk, r.error)) return r;
        Bytes cb;
        if (!runSteps(h, d, c, d.coefRead, cb, r.error)) return r;
        for (auto& f : d.coef) {
          double x;
          if (!extract(cb, f.at, f.type, x)) { r.error = "calibration data is too short"; return r; }
          st.coef[f.id] = x;
        }
        st.inited = true;
      }
      if (!runSteps(h, d, c, d.read, r.raw, r.error)) { st.inited = false; return r; }  // re-init after a power cycle
      Bytes raw = r.raw;
      compute(d, [&](const Field& f, double& x) { return extract(raw, f.at, f.type, x); }, st.coef, r);
      return r;
    }
    default: r.error = "wireless sensors report by themselves"; return r;
  }
}

bool detectSensor(Hal& h, const Driver& d, const Conn& c) {
  std::string err;
  if (d.hasDetect) {
    Bytes b;
    if (!runSteps(h, d, c, d.detect, b, err)) return false;
    return b.size() >= d.detectEquals.size() && std::equal(d.detectEquals.begin(), d.detectEquals.end(), b.begin());
  }
  return false;
}

}  // namespace ng
