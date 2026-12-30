// Configuration: JSON <-> structs, validation, storage, backup
#include <algorithm>
#include "ng_controller.h"
#include "ng_wireless.h"

namespace ng {
namespace {
struct In {  // reads only the fields that are present, so a partial update leaves the rest alone
  JsonObjectConst j;
  bool has(const char* k) const { return !j[k].isUnbound(); }
  void s(const char* k, std::string& o) const { if (has(k)) o = str(j[k]); }
  void b(const char* k, bool& o) const { if (j[k].is<bool>()) o = j[k]; }
  void f(const char* k, float& o) const { if (has(k)) o = num(j[k]); }
  template <class T> void u(const char* k, T& o) const { if (j[k].is<float>()) { float v = j[k]; o = v > 0 ? (T)v : 0; } }
  void list(const char* k, std::vector<std::string>& o) const {
    if (!has(k)) return;
    o.clear();
    for (JsonVariantConst v : j[k].as<JsonArrayConst>()) if (v.is<const char*>()) o.push_back(v.as<const char*>());
  }
};
template <class V> void putList(V&& v, const std::vector<std::string>& l) { JsonArray a = v.template to<JsonArray>(); for (auto& s : l) a.add(s); }
std::string hm(int m) { if (m < 0) return ""; char b[24]; snprintf(b, sizeof b, "%02d:%02d", m / 60, m % 60); return b; }

void loadRanges(JsonVariantConst v, std::map<std::string, Range>& out) {
  out.clear();
  for (JsonPairConst p : v.as<JsonObjectConst>()) {
    Range r{num(p.value()[0]), num(p.value()[1])};
    if (std::isfinite(r.lo) || std::isfinite(r.hi)) out[p.key().c_str()] = r;
  }
}
template <class V> void saveRanges(V&& v, const std::map<std::string, Range>& m) {
  JsonObject o = v.template to<JsonObject>();
  for (auto& p : m) { auto a = o[p.first].to<JsonArray>(); putNum(a.add<JsonVariant>(), p.second.lo); putNum(a.add<JsonVariant>(), p.second.hi); }
}

const char* const kOutputTypes[] = {"pump", "valve", "light", "fan", "heater", "cooler", "humidifier", "dehumidifier", "doser", "other"};
}  // namespace

const char* modeName(Mode m) { return m == Mode::On ? "on" : m == Mode::Off ? "off" : "auto"; }

// ------------------------------------------------------------------ areas ---
static std::string parse(Controller& c, JsonObjectConst j, Area& a) {
  In in{j};
  in.s("name", a.name);
  if (a.name.empty()) return "Give the area a name";
  in.s("crop", a.crop); in.s("stage", a.stage); in.u("stageStart", a.stageStart); in.b("autoAdvance", a.autoAdvance);
  if (in.has("targets")) loadRanges(j["targets"], a.targets);
  if (in.has("agg")) { a.agg.clear(); for (JsonPairConst p : j["agg"].as<JsonObjectConst>()) a.agg[p.key().c_str()] = str(p.value()); }
  in.f("leafOffset", a.leafOffset); in.f("cutoutTemp", a.cutoutTemp);
  if (!a.crop.empty() && !c.crop(a.crop)) return "Unknown crop template '" + a.crop + "'";
  for (auto& t : a.targets) if (std::isfinite(t.second.lo) && std::isfinite(t.second.hi) && t.second.lo >= t.second.hi) return "The low limit of " + t.first + " must be below the high limit";
  return "";
}
static void write(const Controller& c, const Area& a, JsonObject o, bool rt) {
  o["id"] = a.id; o["name"] = a.name; o["crop"] = a.crop; o["stage"] = a.stage; o["stageStart"] = a.stageStart; o["autoAdvance"] = a.autoAdvance;
  saveRanges(o["targets"], a.targets);
  auto g = o["agg"].to<JsonObject>(); for (auto& p : a.agg) g[p.first] = p.second;
  putNum(o["leafOffset"], a.leafOffset); putNum(o["cutoutTemp"], a.cutoutTemp);
  if (!rt) return;
  auto m = o["measures"].to<JsonObject>();
  auto t = o["activeTargets"].to<JsonObject>();
  for (auto& p : c.measures(a)) {
    putNum(m[p.first], p.second);
    Range r;
    if (c.target(a, p.first, r)) { auto x = t[p.first].to<JsonArray>(); putNum(x.add<JsonVariant>(), r.lo); putNum(x.add<JsonVariant>(), r.hi); }
  }
  o["day"] = c.isDay(a);
  if (auto s = c.stage(a)) {
    o["stageName"] = s->name;
    uint32_t now = c.hal.epoch();
    o["stageDay"] = now && a.stageStart && now >= a.stageStart ? (now - a.stageStart) / 86400 + 1 : 0;
    o["stageDays"] = s->days;
  }
}

// ---------------------------------------------------------------- sensors ---
static std::string parse(Controller& c, JsonObjectConst j, Sensor& s) {
  In in{j};
  std::string oldDriver = s.driver; Conn old = s.conn;
  in.s("name", s.name); in.s("driver", s.driver); in.s("area", s.area);
  in.u("intervalS", s.intervalS); in.u("staleS", s.staleS); in.b("enabled", s.enabled); in.b("autoAdded", s.autoAdded);
  if (in.has("conn")) s.conn.load(j["conn"]);
  auto d = c.drivers.find(s.driver);
  if (d == c.drivers.end()) return "Unknown sensor type '" + s.driver + "'";
  if (s.name.empty()) s.name = d->second->name;
  if (!s.area.empty() && !c.area(s.area)) return "Unknown grow area";
  if (s.intervalS < 2 || s.intervalS > 86400) return "The reading interval must be 2 seconds to 1 day";
  Bus bus = d->second->bus;
  if (isWireless(bus) && s.conn.dev.empty()) return "A wireless sensor needs its device id";
  if ((bus == Bus::I2C || bus == Bus::Modbus) && !s.conn.addr) { if (d->second->addresses.empty()) return "Choose the sensor's address"; s.conn.addr = d->second->addresses[0]; }
  int ports = bus == Bus::I2C ? c.hal.i2cChannels() : bus == Bus::Modbus ? c.hal.modbusBuses() : isWireless(bus) ? 256 : c.hal.sensorPorts();
  if (!validInput(s.conn.input)) return "The input must be direct, 0-10v or 4-20ma";
  if (bus == Bus::Analog && !c.hal.inputModes()) {
    const std::string& in = s.conn.input.empty() ? d->second->input : s.conn.input;
    if (!in.empty() && in != "direct") return "This board has no 0-10 V or 4-20 mA inputs. Use an RS-485 converter";
  }
  if (s.conn.port >= ports) return "That port does not exist on this board";
  for (auto& o : c.sensors) {
    if (o.id == s.id || !o.drv || (o.drv->bus == Bus::Push) != (bus == Bus::Push)) continue;
    bool samePort = !isWireless(bus) && !isWireless(o.drv->bus) && bus != Bus::I2C && bus != Bus::Modbus && o.drv->bus != Bus::I2C && o.drv->bus != Bus::Modbus && o.conn.port == s.conn.port;
    bool shareable = bus == Bus::OneWire && o.drv->bus == Bus::OneWire && s.conn.rom != o.conn.rom;
    if ((samePort && !shareable) || (o.drv->bus == bus && o.conn == s.conn)) return "'" + o.name + "' already uses that connection";
  }
  if (in.has("cal")) {
    s.cal.clear();
    for (JsonPairConst p : j["cal"].as<JsonObjectConst>()) {
      auto& pts = s.cal[p.key().c_str()];
      for (JsonVariantConst q : p.value().as<JsonArrayConst>()) if (q[0].is<float>() && q[1].is<float>()) pts.push_back({q[0], q[1]});
      std::sort(pts.begin(), pts.end());
      for (size_t i = 1; i < pts.size(); i++) if (pts[i].first == pts[i - 1].first) return "Two calibration points have the same measured value";
      if (pts.empty()) s.cal.erase(p.key().c_str());
    }
  }
  if (s.driver != oldDriver || !(s.conn == old) || !s.drv) { s.drv = d->second; s.state = {}; s.vals.clear(); s.reads = s.fails = s.failsInRow = 0; s.error.clear(); s.nextMs = 0; s.lastOkMs = 0; s.addedMs = c.hal.ms(); }
  return "";
}
static void write(const Controller& c, const Sensor& s, JsonObject o, bool rt) {
  o["id"] = s.id; o["name"] = s.name; o["driver"] = s.driver; o["area"] = s.area;
  s.conn.save(o["conn"].to<JsonObject>());
  o["intervalS"] = s.intervalS; o["staleS"] = s.staleS; o["enabled"] = s.enabled;
  if (s.autoAdded) o["autoAdded"] = true;
  auto cal = o["cal"].to<JsonObject>();
  for (auto& p : s.cal) { auto a = cal[p.first].to<JsonArray>(); for (auto& q : p.second) { auto x = a.add<JsonArray>(); x.add(q.first); x.add(q.second); } }
  if (!rt) return;
  if (s.drv) { o["bus"] = busName(s.drv->bus); o["driverName"] = s.drv->name; }
  uint64_t now = c.hal.ms();
  bool anyFresh = false, anyStale = false;
  auto vs = o["values"].to<JsonArray>();
  if (s.drv) for (auto& f : s.drv->values) {
    if (f.hidden) continue;
    auto v = vs.add<JsonObject>();
    v["id"] = f.id; v["label"] = f.label; v["quantity"] = f.quantity; v["unit"] = f.unit;
    auto it = s.vals.find(f.id);
    bool fresh = it != s.vals.end() && it->second.seen && now - it->second.ms <= s.stale() * 1000ull;
    if (fresh) { putNum(v["value"], it->second.v); anyFresh = true; }
    else { v["value"] = nullptr; if (it != s.vals.end() && it->second.seen) { putNum(v["last"], it->second.v); anyStale = true; } }
    if (it != s.vals.end() && !it->second.bad.empty()) v["problem"] = it->second.bad;
  }
  o["status"] = !s.enabled ? "disabled" : anyFresh ? (s.failsInRow ? "unsteady" : "ok") : anyStale ? "lost" : s.fails ? "error" : "waiting";
  if (!s.error.empty()) o["error"] = s.error;
  o["reads"] = s.reads; o["fails"] = s.fails;
  if (s.lastOkMs) o["ageS"] = (uint32_t)((now - s.lastOkMs) / 1000);
  if (s.hasRssi) o["rssi"] = s.rssi;
}

// ---------------------------------------------------------------- outputs ---
static std::string parse(Controller& c, JsonObjectConst j, Output& o, bool isNew) {
  In in{j};
  in.s("name", o.name); in.s("type", o.type); in.s("node", o.node); in.u("ch", o.ch);
  bool known = false; for (auto t : kOutputTypes) known |= o.type == t;
  if (!known) return "Unknown output type";
  if (isNew) {  // cautious defaults by type; every one can be changed
    if (o.type == "pump" || o.type == "valve") o.maxOnS = 600;
    if (o.type == "doser") { o.maxOnS = 30; o.dailyMaxS = 300; }
    if (o.type == "cooler" || o.type == "dehumidifier") { o.minOnS = 120; o.minOffS = 180; }
  }
  in.list("areas", o.areas); in.u("maxOnS", o.maxOnS); in.u("minOnS", o.minOnS); in.u("minOffS", o.minOffS); in.u("dailyMaxS", o.dailyMaxS);
  in.list("follows", o.follows); in.list("notWith", o.notWith);
  in.f("maxAmps", o.maxAmps); in.f("minAmps", o.minAmps); in.b("enabled", o.enabled);
  in.b("heatDim", o.heatDim); in.s("mix", o.mix);
  if (in.has("own")) { o.own.clear(); for (JsonPairConst p : j["own"].as<JsonObjectConst>()) o.own[p.key().c_str()] = std::clamp(num(p.value(), 0), 0.0f, 1.0f); }
  if (in.has("lamps")) { o.lamps.clear(); for (JsonObjectConst l : j["lamps"].as<JsonArrayConst>()) { Lamp x; x.colour = str(l["colour"], "white"); x.ch = l["ch"] | 0; x.most = std::clamp(num(l["most"], 1), 0.05f, 1.0f); o.lamps.push_back(x); } }
  if (o.type != "light") o.lamps.clear();
  if (o.mix != "stage" && o.mix != "own" && !builtinMix(o.mix)) return "Unknown colour mix";
  for (auto& l : o.lamps) {
    if (l.ch >= c.hal.outputChannels() || !c.hal.outputDimmable(l.ch)) return "Colour channels need a dimmable output";
    if (std::none_of(kColours, kColours + kColourCount, [&](const char* k) { return l.colour == k; })) return "Unknown colour";
    if (std::count_if(o.lamps.begin(), o.lamps.end(), [&](const Lamp& x) { return x.ch == l.ch; }) > 1) return "Two colours are on the same connector";
    for (auto& x : c.outputs) if (x.id != o.id) { bool used = x.node.empty() && x.ch == l.ch; for (auto& y : x.lamps) used |= y.ch == l.ch; if (used) return "'" + x.name + "' already uses " + c.hal.outputLabel(l.ch); }
  }
  if (o.node.empty() && o.ch < c.hal.outputChannels() && c.hal.outputIsSignal(o.ch) && std::none_of(o.lamps.begin(), o.lamps.end(), [&](const Lamp& l) { return l.ch == o.ch; })) return "A 0-10 V output only sets brightness. Choose what switches the light, and add the 0-10 V output as a colour channel";
  if (o.name.empty()) return "Give the output a name";
  if (o.type == "doser" && !o.maxOnS) return "A dosing pump needs a longest run time";
  if (o.node.empty() && o.ch >= c.hal.outputChannels()) return "That output does not exist on this board";
  if (!o.node.empty()) { auto n = c.wireless->node(o.node); if (!n) return "Unknown relay board"; if (o.ch >= n->channels) return "That relay board has only " + std::to_string(n->channels) + " channels"; }
  if (o.minOnS && o.maxOnS && o.minOnS >= o.maxOnS) return "The shortest run must be below the longest run";
  for (auto& x : c.outputs) if (x.id != o.id && x.node == o.node && x.ch == o.ch) return "'" + x.name + "' already uses that connector";
  if (o.node.empty()) for (auto& x : c.outputs) if (x.id != o.id) for (auto& l : x.lamps) if (l.ch == o.ch) return "'" + x.name + "' already uses that connector";
  for (auto& a : o.areas) if (!c.area(a)) return "Unknown grow area";
  for (auto* l : {&o.follows, &o.notWith}) for (auto& r : *l) if (r == o.id || !c.output(r)) return "Unknown linked output";
  for (auto& f : o.follows) if (auto x = c.output(f)) if (!x->follows.empty()) return "An output cannot follow one that follows another";
  return "";
}
static void write(const Controller& c, const Output& o, JsonObject j, bool rt) {
  j["id"] = o.id; j["name"] = o.name; j["type"] = o.type; j["node"] = o.node; j["ch"] = o.ch;
  putList(j["areas"], o.areas); putList(j["follows"], o.follows); putList(j["notWith"], o.notWith);
  j["maxOnS"] = o.maxOnS; j["minOnS"] = o.minOnS; j["minOffS"] = o.minOffS; j["dailyMaxS"] = o.dailyMaxS;
  putNum(j["maxAmps"], o.maxAmps); putNum(j["minAmps"], o.minAmps); j["enabled"] = o.enabled;
  if (o.type == "light") {
    auto l = j["lamps"].to<JsonArray>(); for (auto& x : o.lamps) { auto k = l.add<JsonObject>(); k["colour"] = x.colour; k["ch"] = x.ch; putNum(k["most"], x.most); if (rt) putNum(k["now"], x.now); }
    j["mix"] = o.mix; j["heatDim"] = o.heatDim; auto w = j["own"].to<JsonObject>(); for (auto& x : o.own) putNum(w[x.first], x.second);
    if (rt && !o.lamps.empty()) j["mixNow"] = o.mixNow;
  }
  if (!rt) return;
  uint64_t now = c.hal.ms();
  j["on"] = o.on; putNum(j["level"], o.level); j["mode"] = modeName(o.mode); j["reason"] = o.reason; j["trip"] = o.trip;
  if (o.mode != Mode::Auto && o.manualUntil) j["manualLeftS"] = o.manualUntil > now ? (uint32_t)((o.manualUntil - now) / 1000) : 0;
  j["sinceS"] = (uint32_t)((now - o.since) / 1000); j["onTodayS"] = (uint32_t)o.onTodayS;
  putNum(j["amps"], o.amps); j["reachable"] = o.reachable;
  j["dimmable"] = !o.lamps.empty() || (o.node.empty() && c.hal.outputDimmable(o.ch));
  j["connector"] = o.node.empty() ? c.hal.outputLabel(o.ch) : o.node + " / " + std::to_string(o.ch + 1);
}

// ------------------------------------------------------------------ rules ---
static std::string parse(Controller& c, JsonObjectConst j, Rule& r) {
  In in{j};
  in.s("name", r.name); in.s("area", r.area); in.s("output", r.output); in.s("type", r.type); in.b("enabled", r.enabled); in.b("block", r.block);
  in.f("level", r.level); in.s("quantity", r.quantity); in.s("sensor", r.sensor); in.b("below", r.below);
  in.f("on", r.on); in.f("off", r.off); in.b("useTarget", r.useTarget); in.s("onLoss", r.onLoss);
  in.u("runS", r.runS); in.u("everyS", r.everyS); in.u("maxPerDay", r.maxPerDay);
  in.f("hours", r.hours); in.f("dliStop", r.dliStop); in.u("fadeM", r.fadeM); in.s("when", r.when);
  if (in.has("start") && (r.start = parseHm(str(j["start"]))) < 0) return "The start time must look like 06:00";
  if (in.has("times")) { r.times.clear(); for (JsonVariantConst t : j["times"].as<JsonArrayConst>()) { int m = parseHm(str(t)); if (m < 0) return "Times must look like 08:30"; r.times.push_back(m); } }
  if (in.has("days")) { r.days = 0; for (JsonVariantConst d : j["days"].as<JsonArrayConst>()) if (d.is<int>() && d.as<int>() >= 0 && d.as<int>() < 7) r.days |= 1 << d.as<int>(); }
  if (in.has("window")) { r.winFrom = parseHm(str(j["window"][0])); r.winTo = parseHm(str(j["window"][1])); }
  if (in.has("conds")) { r.conds.clear(); for (JsonVariantConst k : j["conds"].as<JsonArrayConst>()) r.conds.push_back({str(k["quantity"]), k["above"] | true, num(k["value"], 0), k["target"] | false}); }
  if (!std::isfinite(r.level) || r.level <= 0 || r.level > 1) r.level = 1;
  Output* o = c.output(r.output);
  if (!o) return "Choose an output";
  if (!r.area.empty() && !c.area(r.area)) return "Unknown grow area";
  if (r.onLoss != "off" && r.onLoss != "hold" && r.onLoss != "cycle") return "onLoss must be off, hold or cycle";
  bool senses = r.type == "threshold" || r.type == "dose";
  if (senses) {
    if (r.sensor.empty() && (r.area.empty() || r.quantity.empty())) return "Choose what to measure and in which area";
    if (!r.useTarget) {
      if (!std::isfinite(r.on)) return "Set the switching point";
      if (r.type == "threshold") {
        if (!std::isfinite(r.off)) return "Set the point where it switches off again";
        if (r.below ? r.off <= r.on : r.off >= r.on) return r.below ? "It must switch off at a higher value than it switches on" : "It must switch off at a lower value than it switches on";
      }
    } else if (r.area.empty()) return "Crop targets need a grow area";
  } else if (r.type == "light") {
    if (!r.useTarget && (!std::isfinite(r.hours) || r.hours <= 0 || r.hours > 24)) return "Light hours must be between 0 and 24";
    if (r.useTarget && r.area.empty()) return "Crop targets need a grow area";
    if (r.fadeM > 180) return "Sunrise and sunset can take up to 180 minutes";
  } else if (r.type == "interval") {
    if (!r.everyS || r.runS >= r.everyS) return "The run time must be shorter than the interval";
  } else if (r.type == "times") {
    if (r.times.empty()) return "Add at least one time";
  } else return "Unknown automation type";
  if ((r.type != "threshold" && r.type != "light") || r.onLoss == "cycle") {
    if (!r.runS) return "Set how long it should run";
    if (o->maxOnS && r.runS >= o->maxOnS && !r.block) return "'" + o->name + "' may run for at most " + std::to_string(o->maxOnS) + " s at a time";
  }
  if (o->type == "doser" && r.type == "threshold" && !r.block) return "Dosing pumps must use a dose automation, so the liquid can mix before the next measurement";
  if (r.type == "dose" && (!r.everyS || !r.maxPerDay)) return "A dose automation needs a mixing time and a daily maximum";
  if (r.name.empty()) r.name = o->name;
  r.active = false; r.phase = 0; r.lostSince = 0; r.status.clear();
  return "";
}
static void write(const Controller&, const Rule& r, JsonObject j, bool rt) {
  j["id"] = r.id; j["name"] = r.name; j["area"] = r.area; j["output"] = r.output; j["type"] = r.type; j["enabled"] = r.enabled; j["block"] = r.block;
  putNum(j["level"], r.level); j["quantity"] = r.quantity; j["sensor"] = r.sensor; j["below"] = r.below; putNum(j["on"], r.on); putNum(j["off"], r.off);
  j["useTarget"] = r.useTarget; j["onLoss"] = r.onLoss; j["runS"] = r.runS; j["everyS"] = r.everyS; j["maxPerDay"] = r.maxPerDay;
  j["start"] = hm(r.start); putNum(j["hours"], r.hours); putNum(j["dliStop"], r.dliStop); j["fadeM"] = r.fadeM;
  auto t = j["times"].to<JsonArray>(); for (int m : r.times) t.add(hm(m));
  auto d = j["days"].to<JsonArray>(); for (int i = 0; i < 7; i++) if (r.days >> i & 1) d.add(i);
  if (r.winFrom >= 0 && r.winTo >= 0) { auto w = j["window"].to<JsonArray>(); w.add(hm(r.winFrom)); w.add(hm(r.winTo)); }
  j["when"] = r.when;
  auto k = j["conds"].to<JsonArray>(); for (auto& x : r.conds) { auto o = k.add<JsonObject>(); o["quantity"] = x.q; o["above"] = x.above; putNum(o["value"], x.value); if (x.target) o["target"] = true; }
  if (rt) { j["active"] = r.active; j["status"] = r.status; j["dosesToday"] = r.dosesToday; }
}

// ------------------------------------------------------------------ crops ---
bool parseCrop(const std::string& text, Crop& out, std::string& err) {
  JsonDocument doc;
  if (text.size() > 12000 || deserializeJson(doc, text)) { err = "not a valid crop template"; return false; }
  out.id = str(doc["id"]); out.name = str(doc["name"]); out.group = str(doc["group"], "My templates"); out.note = str(doc["note"]);
  if (!validId(out.id) || out.name.empty()) { err = "a crop template needs an id and a name"; return false; }
  out.stages.clear();
  for (JsonVariantConst s : doc["stages"].as<JsonArrayConst>()) {
    Stage g;
    g.id = str(s["id"]); g.name = str(s["name"], g.id.c_str()); g.days = s["days"] | 0; g.lightHours = num(s["lightHours"]); g.dli = num(s["dli"]);
    if (!validId(g.id)) { err = "every stage needs an id"; return false; }
    loadRanges(s["targets"], g.targets);
    for (auto& t : g.targets) if (std::isfinite(t.second.lo) && std::isfinite(t.second.hi) && t.second.lo >= t.second.hi) { err = "in stage " + g.name + ", the low limit of " + t.first + " must be below the high limit"; return false; }
    out.stages.push_back(g);
  }
  if (out.stages.empty()) { err = "a crop template needs at least one stage"; return false; }
  serializeJson(doc, out.json);
  return true;
}

// ---------------------------------------------------------------- generic ---
template <class T> static std::string newId(const std::vector<T>& v, const char* prefix) {
  for (int i = 1;; i++) {
    std::string id = prefix + std::to_string(i);
    bool used = false; for (auto& x : v) used |= x.id == id;
    if (!used) return id;
  }
}
template <class T, class P> static std::string put(std::vector<T>& v, JsonObjectConst j, std::string& id, const char* prefix, size_t max, P parseFn) {
  if (id.empty()) id = str(j["id"]);
  if (!id.empty() && !validId(id)) return "Invalid id";
  T* old = nullptr; for (auto& x : v) if (!id.empty() && x.id == id) old = &x;
  if (!old && v.size() >= max) return "The limit of " + std::to_string(max) + " is reached";
  T n = old ? *old : T();
  if (!old && id.empty()) id = newId(v, prefix);
  n.id = id;
  std::string e = parseFn(n, !old);
  if (!e.empty()) return e;
  if (old) *old = std::move(n); else v.push_back(std::move(n));
  return "";
}

std::string Controller::upsert(const std::string& kind, JsonObjectConst j, std::string& id) {
  std::string e;
  if (kind == "areas") e = put(areas, j, id, "area", 32, [&](Area& a, bool) { return parse(*this, j, a); });
  else if (kind == "sensors") e = put(sensors, j, id, "sensor", 128, [&](Sensor& s, bool) { return parse(*this, j, s); });
  else if (kind == "outputs") {
    // An output that changes connector must not leave the old one switched on
    if (Output* o = output(id)) if (o->on) drive(*o, false, 0, "Settings changed");
    e = put(outputs, j, id, "out", 64, [&](Output& o, bool isNew) { return parse(*this, j, o, isNew); });
    if (e.empty()) output(id)->sent = false;
  } else if (kind == "rules") e = put(rules, j, id, "rule", 128, [&](Rule& r, bool) { return parse(*this, j, r); });
  else if (kind == "drivers") {
    std::string text; serializeJson(j, text);
    auto d = Driver::parse(text, e);
    if (!d) return e;
    auto old = drivers.find(d->id);
    if (old != drivers.end() && old->second->builtin) return "'" + d->id + "' is built in. Save your version under another id";
    if (old == drivers.end() && drivers.size() >= kBuiltinDriverCount + 60) return "The limit of 60 own sensor types is reached";
    id = d->id; drivers[id] = d;
    bindDrivers();
  } else if (kind == "crops") {
    std::string text; serializeJson(j, text);
    Crop c;
    if (!parseCrop(text, c, e)) return e;
    for (auto& x : crops) if (x.id == c.id) { if (x.builtin) return "'" + c.id + "' is built in. Save your version under another id"; x = c; id = c.id; save(kind); return ""; }
    if (crops.size() >= kBuiltinCropCount + 30) return "The limit of 30 own templates is reached";
    crops.push_back(c); id = c.id;
  } else return "Unknown kind";
  if (e.empty() && kind == "sensors" && !sensor(id)->area.empty()) alert("auto_" + id, false, "", "");
  if (e.empty()) save(kind);
  return e;
}

std::string Controller::remove(const std::string& kind, const std::string& id) {
  auto drop = [&](auto& v) { auto n = v.size(); v.erase(std::remove_if(v.begin(), v.end(), [&](auto& x) { return x.id == id; }), v.end()); return v.size() != n; };
  if (kind == "areas") {
    for (auto& s : sensors) if (s.area == id) return "Move the sensors of this area first ('" + s.name + "')";
    for (auto& r : rules) if (r.area == id) return "Remove the automations of this area first ('" + r.name + "')";
    if (!drop(areas)) return "Not found";
    for (auto& o : outputs) o.areas.erase(std::remove(o.areas.begin(), o.areas.end(), id), o.areas.end());
    save("outputs");
  } else if (kind == "sensors") {
    for (auto& r : rules) if (r.sensor.compare(0, id.size() + 1, id + ".") == 0) return "The automation '" + r.name + "' uses this sensor";
    if (!drop(sensors)) return "Not found";
  } else if (kind == "outputs") {
    for (auto& r : rules) if (r.output == id) return "Remove the automation '" + r.name + "' first";
    for (auto& o : outputs) for (auto* l : {&o.follows, &o.notWith}) for (auto& f : *l) if (f == id) return "'" + o.name + "' is linked to this output";
    Output* o = output(id);
    if (!o) return "Not found";
    drive(*o, false, 0, "Removed");
    drop(outputs);
  } else if (kind == "rules") {
    if (!drop(rules)) return "Not found";
  } else if (kind == "drivers") {
    auto d = drivers.find(id);
    if (d == drivers.end()) return "Not found";
    if (d->second->builtin) return "Built-in sensor types cannot be removed";
    for (auto& s : sensors) if (s.driver == id) return "'" + s.name + "' uses this sensor type";
    drivers.erase(d);
  } else if (kind == "crops") {
    for (auto& a : areas) if (a.crop == id) return "'" + a.name + "' uses this template";
    for (auto& c : crops) if (c.id == id && c.builtin) return "Built-in templates cannot be removed";
    if (!drop(crops)) return "Not found";
  } else return "Unknown kind";
  save(kind);
  return "";
}

void Controller::dump(const std::string& kind, JsonArray out, bool rt) const {
  if (kind == "areas") for (auto& x : areas) write(*this, x, out.add<JsonObject>(), rt);
  else if (kind == "sensors") for (auto& x : sensors) write(*this, x, out.add<JsonObject>(), rt);
  else if (kind == "outputs") for (auto& x : outputs) write(*this, x, out.add<JsonObject>(), rt);
  else if (kind == "rules") for (auto& x : rules) write(*this, x, out.add<JsonObject>(), rt);
  else if (kind == "drivers") { for (auto& x : drivers) if (rt || !x.second->builtin) { JsonDocument d; deserializeJson(d, x.second->json); if (rt && x.second->builtin) d["builtin"] = true; out.add(d); } }
  else if (kind == "crops") { for (auto& x : crops) if (rt || !x.builtin) { JsonDocument d; deserializeJson(d, x.json); if (rt && x.builtin) d["builtin"] = true; out.add(d); } }
}

void Controller::save(const std::string& kind) {
  JsonDocument doc;
  if (kind == "settings") {
    auto s = doc.to<JsonObject>();
    s["name"] = settings.name; s["tz"] = settings.tz; s["webhook"] = settings.webhook; s["pushKey"] = settings.pushKey; s["autoSetup"] = settings.autoSetup;
  } else if (kind == "users") {
    for (auto& u : users) { auto o = doc.add<JsonObject>(); o["name"] = u.name; o["role"] = u.role; o["salt"] = u.salt; o["hash"] = u.hash; }
  } else dump(kind, doc.to<JsonArray>(), false);
  std::string s;
  serializeJson(doc, s);
  _storageBad = !hal.writeFile(pathOf(kind), s);
}

static const char* const kKinds[] = {"drivers", "crops", "areas", "sensors", "outputs", "rules"};  // order matters: later ones refer to earlier ones

void Controller::load() {
  std::string err;
  for (size_t i = 0; i < kBuiltinDriverCount; i++) if (auto d = Driver::parse(kBuiltinDrivers[i], err)) { d->builtin = true; drivers[d->id] = d; } else hal.log(("bad built-in driver: " + err).c_str());
  for (size_t i = 0; i < kBuiltinCropCount; i++) { Crop c; if (parseCrop(kBuiltinCrops[i], c, err)) { c.builtin = true; crops.push_back(c); } else hal.log(("bad built-in crop: " + err).c_str()); }
  std::string text;
  JsonDocument doc;
  if (hal.readFile(pathOf("settings"), text) && !deserializeJson(doc, text)) {
    In in{doc.as<JsonObjectConst>()};
    in.s("name", settings.name); in.s("tz", settings.tz); in.s("webhook", settings.webhook); in.s("pushKey", settings.pushKey); in.b("autoSetup", settings.autoSetup);
  }
  if (settings.pushKey.empty()) { uint8_t r[8]; hal.random(r, 8); settings.pushKey = hex(r, 8); save("settings"); }
  applyTz();
  if (hal.readFile(pathOf("users"), text) && !deserializeJson(doc, text))
    for (JsonVariantConst u : doc.as<JsonArrayConst>()) users.push_back({str(u["name"]), str(u["role"]), str(u["salt"]), str(u["hash"])});
  for (auto kind : kKinds) {
    if (!hal.readFile(pathOf(kind), text)) continue;
    if (deserializeJson(doc, text)) { alert(std::string("cfg_") + kind, true, "critical", std::string("The saved ") + kind + " could not be read and were skipped. Restore a backup."); continue; }
    // Outputs may refer to outputs further down the list, so links are added in a second pass
    bool links = std::string(kind) == "outputs";
    for (int pass = 0; pass < (links ? 2 : 1); pass++)
      for (JsonObjectConst j : doc.as<JsonArrayConst>()) {
        std::string id = str(j["id"]), e;
        std::string k = kind;
        if (k == "areas") e = put(areas, j, id, "area", 32, [&](Area& a, bool) { return parse(*this, j, a); });
        else if (k == "sensors") e = put(sensors, j, id, "sensor", 128, [&](Sensor& s, bool) { return parse(*this, j, s); });
        else if (k == "outputs") {
          JsonDocument c; c.set(j);
          if (pass == 0) { c.remove("follows"); c.remove("notWith"); }
          auto cj = c.as<JsonObjectConst>();
          e = put(outputs, cj, id, "out", 64, [&](Output& o, bool) { return parse(*this, cj, o, false); });
        } else if (k == "rules") e = put(rules, j, id, "rule", 128, [&](Rule& r, bool) { return parse(*this, j, r); });
        else if (k == "drivers") { std::string t; serializeJson(j, t); if (auto d = Driver::parse(t, e)) drivers[d->id] = d; }
        else if (k == "crops") { std::string t; serializeJson(j, t); Crop c; if (parseCrop(t, c, e)) crops.push_back(c); }
        if (!e.empty()) alert("cfg_" + k + id, true, "warning", "Skipped saved " + k + " '" + id + "': " + e);
      }
  }
}

void Controller::backup(JsonObject j) const {
  j["format"] = "neurogrow-backup"; j["version"] = 1; j["name"] = settings.name; j["created"] = hal.epoch();
  auto s = j["settings"].to<JsonObject>();
  s["name"] = settings.name; s["tz"] = settings.tz; s["webhook"] = settings.webhook; s["autoSetup"] = settings.autoSetup;
  for (auto k : kKinds) dump(k, j[k].to<JsonArray>(), false);  // users and keys are left out on purpose
}

std::string Controller::applyBackup(JsonObjectConst j) {
  if (str(j["format"]) != "neurogrow-backup") return "This is not a NeuroGrow backup";
  if ((j["version"] | 0) != 1) return "This backup comes from a newer version";
  // Keep the current setup so a bad backup can be rolled back completely
  JsonDocument keep; backup(keep.to<JsonObject>());
  auto apply = [&](JsonObjectConst b) -> std::string {
    for (auto& o : outputs) drive(o, false, 0, "Restoring a backup");
    rules.clear(); outputs.clear(); sensors.clear(); areas.clear();
    for (auto d = drivers.begin(); d != drivers.end();) if (d->second->builtin) ++d; else d = drivers.erase(d);
    crops.erase(std::remove_if(crops.begin(), crops.end(), [](Crop& c) { return !c.builtin; }), crops.end());
    for (auto kind : kKinds)
      for (int pass = 0; pass < (std::string(kind) == "outputs" ? 2 : 1); pass++)
        for (JsonObjectConst x : b[kind].as<JsonArrayConst>()) {
          JsonDocument c; c.set(x);
          if (std::string(kind) == "outputs" && pass == 0) { c.remove("follows"); c.remove("notWith"); }
          std::string id = str(x["id"]);
          std::string e = upsert(kind, c.as<JsonObjectConst>(), id);
          if (!e.empty()) return std::string(kind) + " '" + id + "': " + e;
        }
    for (auto k : kKinds) save(k);
    return "";
  };
  std::string e = apply(j);
  if (!e.empty()) { apply(keep.as<JsonObjectConst>()); return "Nothing was changed. " + e; }
  In in{j["settings"].as<JsonObjectConst>()};
  in.s("name", settings.name); in.s("tz", settings.tz); in.s("webhook", settings.webhook); in.b("autoSetup", settings.autoSetup);
  applyTz(); save("settings");
  return "";
}

void Controller::bindDrivers() {
  for (auto& s : sensors) { auto d = drivers.find(s.driver); if (d != drivers.end() && s.drv != d->second) { s.drv = d->second; s.state = {}; s.vals.clear(); s.nextMs = 0; } }
}

void Controller::applyTz() { setenv("TZ", settings.tz.c_str(), 1); tzset(); }

}  // namespace ng
