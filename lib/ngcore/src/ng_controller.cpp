#include "ng_controller.h"
#include <algorithm>
#include <strings.h>
#include "ng_history.h"
#include "ng_wireless.h"

namespace ng {

static constexpr uint64_t SETTLE_MS = 10000;      // nothing automatic before the first readings are in
static constexpr uint64_t STAGGER_MS = 1000;      // gap between two loads switching on
static constexpr uint32_t STABLE_S = 300;         // a run this long clears the crash counter
static constexpr uint32_t REMOTE_TTL_S = 60;      // relay boards switch off this long after losing contact
static constexpr uint64_t HOLD_MAX_MS = 30 * 60000;

float vpdKpa(float airC, float rh, float leafC) {
  auto svp = [](float t) { return 0.6108f * std::exp(17.27f * t / (t + 237.3f)); };
  float v = svp(leafC) - svp(airC) * rh / 100;
  return v > 0 ? v : 0;
}

uint32_t Sensor::stale() const {
  if (staleS) return staleS;
  if (drv && drv->staleS) return drv->staleS;
  if (drv && isWireless(drv->bus)) return std::max<uint32_t>(intervalS * 3, drv->bus == Bus::LoRaWAN ? 3 * 3600 : 900);
  return std::max<uint32_t>(intervalS * 3, 60);
}

Controller::Controller(Hal& h) : hal(h), history(new History(h)), wireless(new Wireless(*this)) {}
Controller::~Controller() = default;

Area* Controller::area(const std::string& id) { for (auto& a : areas) if (a.id == id) return &a; return nullptr; }
Sensor* Controller::sensor(const std::string& id) { for (auto& a : sensors) if (a.id == id) return &a; return nullptr; }
Output* Controller::output(const std::string& id) { for (auto& a : outputs) if (a.id == id) return &a; return nullptr; }
Rule* Controller::rule(const std::string& id) { for (auto& a : rules) if (a.id == id) return &a; return nullptr; }
const Crop* Controller::crop(const std::string& id) const { for (auto& c : crops) if (c.id == id) return &c; return nullptr; }
const Stage* Controller::stage(const Area& a) const {
  if (auto c = crop(a.crop)) for (auto& s : c->stages) if (s.id == a.stage) return &s;
  return nullptr;
}

// ------------------------------------------------------------------- boot ---
void Controller::begin() {
  std::lock_guard<std::recursive_mutex> g(mx);
  for (int i = 0; i < hal.outputChannels(); i++) hal.setOutput(i, 0);
  _startMs = _lastTick = _lastStateSave = _lastHist = hal.ms();
  history->begin();
  wireless->load();
  load();

  std::string text;
  JsonDocument d;
  if (hal.readFile("/state.json", text) && !deserializeJson(d, text)) {
    _day = d["day"] | 0;
    _crashes = d["crashes"] | 0;
    for (auto& o : outputs) { o.onTodayS = d["on"][o.id] | 0.0; o.trip = str(d["trip"][o.id]); }
    for (auto& r : rules) {
      r.dosesToday = d["doses"][r.id] | 0u;
      // A dose that was running or mixing when the power failed still gets its full mixing time
      if (r.type == "dose" && (d["mix"][r.id] | false)) { r.phase = 2; r.phaseUntil = hal.ms() + r.everyS * 1000ull; }
    }
    for (auto& a : areas) { a.dli = d["dli"][a.id] | 0.0f; a.dliDay = _day; }
  }
  // Counted down again once we have been up for five minutes
  _crashes++;
  if (_crashes > 5) {
    safeMode = true;
    alert("safemode", true, "critical", "The controller restarted 5 times in a row, so automations are paused and outputs are off. Check the power supply and wiring, then resume in System.");
  }
  saveState();
  event("system", "Started");
}

void Controller::leaveSafeMode() { safeMode = false; _crashes = 0; alert("safemode", false, "", ""); saveState(); }

void Controller::saveState() {
  JsonDocument d;
  d["day"] = _day; d["crashes"] = _crashes;
  for (auto& o : outputs) { if (o.onTodayS > 0) d["on"][o.id] = (uint32_t)o.onTodayS; if (!o.trip.empty()) d["trip"][o.id] = o.trip; }
  for (auto& r : rules) { if (r.dosesToday) d["doses"][r.id] = r.dosesToday; if (r.type == "dose" && r.phase) d["mix"][r.id] = true; }
  for (auto& a : areas) if (a.dli > 0) d["dli"][a.id] = a.dli;
  std::string s; serializeJson(d, s);
  hal.writeFile("/state.json", s);
  _lastStateSave = hal.ms();
}

// --------------------------------------------------------------- measuring ---
bool Controller::sensorValue(const std::string& ref, float& v) const {
  size_t dot = ref.find('.');
  if (dot == std::string::npos) return false;
  for (auto& s : sensors) if (s.enabled && s.id == ref.substr(0, dot)) {
    auto it = s.vals.find(ref.substr(dot + 1));
    if (it == s.vals.end() || !it->second.seen || hal.ms() - it->second.ms > s.stale() * 1000ull) return false;
    v = it->second.v;
    return true;
  }
  return false;
}

static bool isSwitch(const std::string& q) { return q == "leak" || q == "tank_empty"; }

bool Controller::measure(const Area& a, const std::string& q, float& out) const {
  if (q == "vpd") {
    float t, h, leaf;
    if (!measure(a, "air_temp", t) || !measure(a, "humidity", h)) return false;
    if (!measure(a, "leaf_temp", leaf)) leaf = t + a.leafOffset;
    out = vpdKpa(t, h, leaf);
    return true;
  }
  if (q == "dli") { float p; if (!measure(a, "par", p)) return false; out = a.dli; return true; }
  auto g = a.agg.find(q);
  std::string how = g != a.agg.end() ? g->second : isSwitch(q) ? "max" : "avg";
  double sum = 0; int n = 0; float lo = 0, hi = 0;
  uint64_t now = hal.ms();
  for (auto& s : sensors) {
    if (!s.enabled || s.area != a.id || !s.drv) continue;
    for (auto& f : s.drv->values) {
      if (f.hidden || f.quantity != q) continue;
      auto it = s.vals.find(f.id);
      if (it == s.vals.end() || !it->second.seen || now - it->second.ms > s.stale() * 1000ull) continue;
      float v = it->second.v;
      lo = n ? std::min(lo, v) : v; hi = n ? std::max(hi, v) : v;
      sum += v; n++;
    }
  }
  if (!n) return false;
  out = how == "min" ? lo : how == "max" ? hi : float(sum / n);
  return true;
}

std::map<std::string, float> Controller::measures(const Area& a) const {
  std::map<std::string, float> m;
  for (auto& s : sensors) if (s.enabled && s.area == a.id && s.drv) for (auto& f : s.drv->values) if (!f.hidden && !m.count(f.quantity)) { float v; if (measure(a, f.quantity, v)) m[f.quantity] = v; }
  float v;
  if (measure(a, "vpd", v)) m["vpd"] = v;
  if (measure(a, "dli", v)) m["dli"] = v;
  return m;
}

bool Controller::isDay(const Area& a) const {
  bool hasLight = false;
  for (auto& o : outputs) if (o.type == "light" && std::count(o.areas.begin(), o.areas.end(), a.id)) { hasLight = true; if (o.on) return true; }
  if (hasLight) return false;
  uint32_t t = hal.epoch();
  if (!t) return true;
  int h = localTime(t).tm_hour;
  return h >= 6 && h < 18;
}

bool Controller::target(const Area& a, const std::string& q, Range& r) const {
  auto find = [&](const std::string& k) {
    auto o = a.targets.find(k);
    if (o != a.targets.end()) { r = o->second; return true; }
    if (auto s = stage(a)) { auto t = s->targets.find(k); if (t != s->targets.end()) { r = t->second; return true; } }
    return false;
  };
  if (!isDay(a) && find(q + "_night")) return true;
  return find(q);
}

void Controller::storeReading(Sensor& s, ReadResult& r) {
  uint64_t now = hal.ms();
  s.reads++;
  for (auto& p : r.bad) { auto& v = s.vals[p.first]; v.bad = p.second; }
  if (!r.ok) { s.fails++; s.failsInRow++; s.error = r.error; return; }
  s.failsInRow = 0; s.error.clear(); s.lastOkMs = now;
  for (auto& p : r.values) {
    float x = p.second;
    auto c = s.cal.find(p.first);
    if (c != s.cal.end() && !c->second.empty()) {
      auto& pt = c->second;
      if (pt.size() == 1) x += pt[0].second - pt[0].first;
      else {
        size_t i = 1;
        while (i + 1 < pt.size() && x > pt[i].first) i++;
        x = pt[i - 1].second + (x - pt[i - 1].first) * (pt[i].second - pt[i - 1].second) / (pt[i].first - pt[i - 1].first);
      }
    }
    auto& v = s.vals[p.first];
    v.v = x; v.ms = now; v.seen = true; v.bad.clear(); v.sum += x; v.n++;
  }
}

bool Controller::pollSensors() {
  std::string id; DriverPtr d; Conn c; DriverState st;
  {
    std::lock_guard<std::recursive_mutex> g(mx);
    uint64_t now = hal.ms();
    Sensor* pick = nullptr;
    for (auto& s : sensors) if (s.enabled && s.drv && !isWireless(s.drv->bus) && now >= s.nextMs && (!pick || s.nextMs < pick->nextMs)) pick = &s;
    if (!pick) return false;
    // Back off a little from dead sensors so they do not slow the others down
    pick->nextMs = now + pick->intervalS * 1000ull * (pick->failsInRow > 5 ? 3 : 1);
    id = pick->id; d = pick->drv; c = pick->conn; st = pick->state;
  }
  ReadResult r = readSensor(hal, *d, c, st);  // slow part, without holding the lock
  std::lock_guard<std::recursive_mutex> g(mx);
  Sensor* s = sensor(id);
  if (s && s->drv == d && s->conn == c) { s->state = st; storeReading(*s, r); }
  return true;
}

// ---------------------------------------------------------------- wireless ---
void Controller::noteFound(Found f) {
  f.seenMs = hal.ms();
  for (auto& x : found) if (x.bus == f.bus && x.conn == f.conn) { x = std::move(f); return; }
  if (found.size() >= 40) found.erase(std::min_element(found.begin(), found.end(), [](const Found& a, const Found& b) { return a.seenMs < b.seenMs; }));
  found.push_back(std::move(f));
}

static bool bleMatches(const Driver& d, const Controller::RadioMeta& m) {
  if (d.bleCompany >= 0 && d.bleCompany != m.company) return false;
  if (!d.bleService.empty() && strcasecmp(d.bleService.c_str(), m.service.c_str())) return false;
  if (!d.bleName.empty() && m.name.compare(0, d.bleName.size(), d.bleName)) return false;
  return true;
}

bool Controller::ingest(Bus bus, const std::string& devIn, const Bytes& payload, const RadioMeta& m) {
  std::lock_guard<std::recursive_mutex> g(mx);
  std::string dev = devIn;
  for (auto& c : dev) c = toupper((unsigned char)c);
  bool known = false;
  for (auto& s : sensors) {
    if (!s.enabled || !s.drv || s.drv->bus != bus || s.conn.dev != dev) continue;
    known = true;
    if (bus == Bus::Ble && !bleMatches(*s.drv, m)) continue;
    if (bus == Bus::LoRaWAN && s.drv->fport && s.drv->fport != m.fport) continue;  // status frames on other ports
    s.rssi = m.rssi; s.hasRssi = true;
    ReadResult r = decodePayload(*s.drv, payload);
    storeReading(s, r);
  }
  if (known) return true;
  Found f; f.bus = bus; f.conn.dev = dev; f.name = m.name; f.rssi = m.rssi; f.payload = payload;
  for (auto& d : drivers) {
    if (d.second->bus != bus) continue;
    if (bus == Bus::Ble ? bleMatches(*d.second, m) && decodePayload(*d.second, payload).ok
                        : (!d.second->fport || d.second->fport == m.fport) && decodePayload(*d.second, payload).ok) f.drivers.push_back(d.first);
  }
  if (bus == Bus::Ble && f.drivers.empty()) return false;  // phones, headphones, ...
  f.sure = bus == Bus::Ble && f.drivers.size() == 1;
  noteFound(std::move(f));
  return false;
}

bool Controller::ingestJson(const std::string& devIn, JsonVariantConst j) {
  std::string t; serializeJson(j, t);
  return ingest(Bus::Push, devIn, Bytes(t.begin(), t.end()), {});
}

// -------------------------------------------------------------------- scan ---
void Controller::runScan() {
  std::vector<Conn> usedI2c, usedBus; std::vector<int> usedPorts; std::vector<uint64_t> usedRoms;
  std::map<std::string, DriverPtr> drv;
  {
    std::lock_guard<std::recursive_mutex> g(mx);
    _scanWanted = false; scanning = true;
    drv = drivers;
    for (auto& s : sensors) if (s.drv) {
      if (s.drv->bus == Bus::I2C) usedI2c.push_back(s.conn);
      else if (s.drv->bus == Bus::Modbus) usedBus.push_back(s.conn);
      else if (s.drv->bus == Bus::OneWire) usedRoms.push_back(s.conn.rom);
      else if (!isWireless(s.drv->bus)) usedPorts.push_back(s.conn.port);
    }
    found.erase(std::remove_if(found.begin(), found.end(), [](Found& f) { return !isWireless(f.bus); }), found.end());
  }
  auto note = [&](const std::string& s) { std::lock_guard<std::recursive_mutex> g(mx); scanNote = s; };
  auto add = [&](Found f) { std::lock_guard<std::recursive_mutex> g(mx); noteFound(std::move(f)); };

  for (int ch = 0; ch < hal.i2cChannels(); ch++) {
    note("Checking I2C port " + std::to_string(ch + 1));
    for (int a = 8; a < 120; a++) {
      Conn c; c.port = ch; c.addr = a;
      if (std::count(usedI2c.begin(), usedI2c.end(), c)) continue;
      if (!hal.i2c(ch, a, nullptr, 0, nullptr, 0)) continue;
      Found f; f.bus = Bus::I2C; f.conn = c;
      std::vector<std::string> maybe;
      for (auto& d : drv) {
        if (d.second->bus != Bus::I2C || !std::count(d.second->addresses.begin(), d.second->addresses.end(), a)) continue;
        if (!d.second->hasDetect) maybe.push_back(d.first);
        else if (detectSensor(hal, *d.second, c)) f.drivers.push_back(d.first);
      }
      f.sure = f.drivers.size() == 1;
      // Types that cannot be verified are only offered as a guess, and tried for real first
      if (f.drivers.empty()) for (auto& id : maybe) { DriverState st; if (readSensor(hal, *drv[id], c, st).ok) f.drivers.push_back(id); }
      add(std::move(f));
    }
  }
  for (int p = 0; p < hal.sensorPorts(); p++) {
    if (std::count(usedPorts.begin(), usedPorts.end(), p)) continue;
    note("Checking sensor port " + std::to_string(p + 1));
    for (uint64_t rom : hal.oneWireScan(p)) {
      if (std::count(usedRoms.begin(), usedRoms.end(), rom)) continue;
      Found f; f.bus = Bus::OneWire; f.conn.port = p; f.conn.rom = rom;
      if ((rom & 0xFF) == 0x28) { f.drivers = {"ds18b20"}; f.sure = true; }
      add(std::move(f));
    }
  }
  std::vector<uint32_t> bauds{9600, 4800};
  for (auto& d : drv) if (d.second->bus == Bus::Modbus && !std::count(bauds.begin(), bauds.end(), d.second->baud)) bauds.push_back(d.second->baud);
  for (int b = 0; b < hal.modbusBuses(); b++)
    for (uint32_t baud : bauds) {
      note("Checking RS-485 bus " + std::to_string(b + 1) + " at " + std::to_string(baud) + " baud");
      for (int a = 1; a <= 16; a++) {
        Conn c; c.port = b; c.addr = a; c.baud = baud;
        if (std::count(usedBus.begin(), usedBus.end(), c)) continue;
        uint8_t tx[8] = {(uint8_t)a, 3, 0, 0, 0, 1}, rx[64];
        uint16_t crc = modbusCrc(tx, 6); tx[6] = crc & 0xFF; tx[7] = crc >> 8;
        size_t n = hal.modbus(b, baud, 'N', tx, 8, rx, sizeof rx);
        if (n < 5 || rx[0] != a || modbusCrc(rx, n - 2) != (rx[n - 2] | rx[n - 1] << 8)) continue;  // a refusal is an answer too
        Found f; f.bus = Bus::Modbus; f.conn = c;
        for (auto& d : drv) {
          if (d.second->bus != Bus::Modbus) continue;
          DriverState st;
          auto r = readSensor(hal, *d.second, c, st);
          if (r.ok && r.bad.empty()) f.drivers.push_back(d.first);
        }
        // Best match first: the type that explains most registers
        std::stable_sort(f.drivers.begin(), f.drivers.end(), [&](const std::string& x, const std::string& y) { return drv[x]->values.size() > drv[y]->values.size(); });
        // Register maps overlap between makes, so a Modbus type is always confirmed by a person
        add(std::move(f));
      }
    }
  std::lock_guard<std::recursive_mutex> g(mx);
  scanning = false; scanNote.clear(); scanEpoch = hal.epoch();
  tryAutoAdd();
}

void Controller::tryAutoAdd() {
  if (!settings.autoSetup) return;
  for (size_t i = 0; i < found.size();) {
    Found f = found[i];
    if (!f.sure || isWireless(f.bus) || f.drivers.size() != 1) { i++; continue; }
    JsonDocument j;
    j["driver"] = f.drivers[0]; f.conn.save(j["conn"].to<JsonObject>()); j["autoAdded"] = true;
    if (areas.size() == 1) j["area"] = areas[0].id;
    std::string id, e = upsert("sensors", j.as<JsonObjectConst>(), id);
    if (!e.empty()) { i++; continue; }
    alert("auto_" + id, true, "info", "Found and set up a new sensor: " + sensor(id)->name + (areas.size() == 1 ? "." : ". Choose its grow area."), "");
    event("system", "Set up " + sensor(id)->name + " automatically");
    found.erase(found.begin() + i);
  }
}

// ------------------------------------------------------------------- rules ---
static bool inWindow(int from, int to, int now) { return from <= to ? now >= from && now < to : now >= from || now < to; }
static std::string fmt(const char* f, double a, double b = 0) { char s[96]; snprintf(s, sizeof s, f, a, b); return s; }

bool Controller::evalRule(Rule& r, uint64_t now) {
  uint32_t t = hal.epoch();
  struct tm lt{};
  if (t) lt = localTime(t);
  int minute = lt.tm_hour * 60 + lt.tm_min;
  Area* a = area(r.area);
  bool dosing = r.type == "dose";
  auto stopDose = [&] { if (r.phase == 1) { r.phase = 2; r.phaseUntil = now + r.everyS * 1000ull; } };

  // Common conditions
  if (r.winFrom >= 0 && r.winTo >= 0) {
    if (!t) { r.status = "Waiting for the clock"; stopDose(); return false; }
    if (!inWindow(r.winFrom, r.winTo, minute)) { r.status = "Outside its time window"; stopDose(); return false; }
  }
  if (!r.when.empty() && a && isDay(*a) != (r.when == "day")) { r.status = "Only runs by " + r.when; stopDose(); return false; }
  for (auto& c : r.conds) {
    float v;
    if (!a || !measure(*a, c.q, v)) { r.status = "No reading for its extra condition"; stopDose(); return false; }
    float lim = c.value; Range g;
    if (c.target) { if (!target(*a, c.q, g) || !std::isfinite(c.above ? g.lo : g.hi)) continue; lim = c.above ? g.lo : g.hi; }
    // Once it has stopped a rule, a condition must be met with a margin, so a value on the limit cannot make the output flicker
    if (!r.active) lim += (c.above ? 1 : -1) * (std::isfinite(g.hi - g.lo) ? (g.hi - g.lo) * 0.15f : std::fabs(lim) * 0.02f);
    if (c.above ? v <= lim : v >= lim) { r.status = "An extra condition is not met"; stopDose(); return false; }
  }

  if (r.type == "light") {
    if (!t) { r.status = "Waiting for the clock"; return false; }
    float hours = r.hours;
    if (r.useTarget) { auto s = a ? stage(*a) : nullptr; if (!s || !std::isfinite(s->lightHours)) { r.status = "The crop stage has no light hours"; return false; } hours = s->lightHours; }
    int into = (minute - r.start + 1440) % 1440;
    bool on = hours >= 24 || into < hours * 60;
    float dli;
    if (on && std::isfinite(r.dliStop) && a && measure(*a, "dli", dli) && dli >= r.dliStop) { r.status = fmt("Daily light reached (%.1f mol)", dli); return false; }
    r.status = on ? fmt("Lights on, %.1f h left", hours >= 24 ? 24 : hours - into / 60.0) : "Night";
    if (on && r.fadeM && hours < 24) {   // sunrise and sunset
      float at = into * 60 + lt.tm_sec, end = hours * 3600 - at, len = std::min(r.fadeM * 60.0f, hours * 1800);
      r.give = r.level * std::clamp((std::min(at, end) + 1) / len, 0.02f, 1.0f);
      if (at < len) r.status = "Sunrise"; else if (end < len) r.status = "Sunset";
    }
    return on;
  }
  if (r.type == "interval") {
    // Based on the clock when there is one, so a restart does not shift or repeat a run
    uint64_t s = t ? (uint64_t)t : now / 1000;
    uint32_t into = s % r.everyS;
    r.status = into < r.runS ? "Running" : fmt("Next run in %.0f min", (r.everyS - into) / 60.0);
    return into < r.runS;
  }
  if (r.type == "times") {
    if (!t) { r.status = "Waiting for the clock"; return false; }
    int sec = minute * 60 + lt.tm_sec;
    for (int m : r.times) {
      int into = (sec - m * 60 + 86400) % 86400;
      int startDay = sec >= m * 60 ? lt.tm_wday : (lt.tm_wday + 6) % 7;  // a run may cross midnight
      if (into < (int)r.runS && (r.days >> startDay & 1)) { r.status = "Running"; return true; }
    }
    r.status = "Waiting for its next time";
    return false;
  }

  // threshold and dose
  float v; bool have = !r.sensor.empty() ? sensorValue(r.sensor, v) : a && measure(*a, r.quantity, v);
  float on = r.on, off = r.off;
  if (r.useTarget) {
    Range g;
    if (!a || !target(*a, r.quantity, g) || !std::isfinite(r.below ? g.lo : g.hi)) { r.status = "The crop stage has no target for this"; stopDose(); return false; }
    float span = std::isfinite(g.lo) && std::isfinite(g.hi) ? g.hi - g.lo : std::fabs(r.below ? g.lo : g.hi) * 0.1f;
    on = r.below ? g.lo : g.hi;
    off = r.below ? g.lo + span * 0.4f : g.hi - span * 0.4f;
  }
  if (!have) {
    if (!r.lostSince) r.lostSince = now ? now : 1;
    if (dosing) { stopDose(); r.status = "Stopped: no reading"; return false; }
    if (r.onLoss == "hold" && now - r.lostSince < HOLD_MAX_MS) { r.status = "No reading, holding for now"; return r.active; }
    if (r.onLoss == "cycle") {
      uint64_t s = (t ? (uint64_t)t : now / 1000) % std::max<uint32_t>(r.everyS, 1);
      r.status = "No reading, running on a timer";
      return s < r.runS;
    }
    r.status = "Stopped: no reading";
    return false;
  }
  r.lostSince = 0;
  bool past = r.below ? v < on : v > on;
  if (!dosing) {
    bool act = r.active ? (r.below ? v < off : v > off) : past;
    r.status = fmt(act ? "%.4g, runs until %.4g" : "%.4g, starts at %.4g", v, act ? off : on);
    return act;
  }
  switch (r.phase) {
    case 1:
      if (now < r.phaseUntil) { r.status = "Dosing"; return true; }
      r.phase = 2; r.phaseUntil = now + r.everyS * 1000ull;
      saveState();
      // fallthrough
    case 2:
      if (now < r.phaseUntil) { r.status = fmt("Mixing, checks again in %.0f min", (r.phaseUntil - now) / 60000.0); return false; }
      r.phase = 0;
      // fallthrough
    default:
      if (!past) { r.status = fmt("%.4g, starts at %.4g", v, on); return false; }
      if (r.dosesToday >= r.maxPerDay) { r.status = "Daily maximum reached"; r.maxed = true; return false; }
      {  // only start a dose that the output can actually deliver now
        Output* o = output(r.output);
        if (!o || !o->trip.empty() || !o->enabled || o->mode != Mode::Auto || safeMode) { r.status = "Output is not available"; return false; }
      }
      r.phase = 1; r.phaseUntil = now + r.runS * 1000ull; r.dosesToday++;
      saveState();  // before the pump starts, so a power cut can never repeat a dose
      r.status = "Dosing";
      return true;
  }
}

void Controller::evalRules() {
  uint64_t now = hal.ms();
  for (auto& r : rules) {
    if (!r.enabled) { r.active = false; r.status = "Switched off"; if (r.phase == 1) r.phase = 2, r.phaseUntil = now + r.everyS * 1000ull; continue; }
    r.give = r.level;
    r.active = evalRule(r, now);
    bool lost = r.lostSince && now - r.lostSince > 60000;
    alert("rule_" + r.id, lost, "warning", "'" + r.name + "' has no reading to work with. " + r.status + ".", r.area);
    if (r.type == "dose") alert("dose_" + r.id, r.maxed && r.dosesToday >= r.maxPerDay, "warning", "'" + r.name + "' reached its daily maximum and the value is still off. Check the stock bottle and the probe.", r.area);
  }
}

// ----------------------------------------------------------------- outputs ---
void Controller::drive(Output& o, bool on, float level, const std::string& why) {
  uint64_t now = hal.ms();
  if (!on) level = 0;
  if (on != o.on) {
    o.on = on; o.since = now; o.overCount = 0;
    if (on) { _lastOn = now; o.everOn = true; }
    event("system", o.name + (on ? " on: " : " off: ") + why);
  }
  o.reason = why; o.level = level;
  driveLamps(o);
  if (!o.lamps.empty()) {
    if (o.node.empty() && std::any_of(o.lamps.begin(), o.lamps.end(), [&](const Lamp& l) { return l.ch == o.ch; })) return;   // no separate switch
    level = level > 0 ? 1 : 0;                           // the switch of a dimmed light is on or off
  }
  bool refresh = !o.sent || o.sentLevel != level || now - o.lastSend >= (o.node.empty() ? 5000u : 15000u);
  if (!refresh) return;
  o.lastSend = now;
  if (o.node.empty()) { hal.setOutput(o.ch, level); o.sent = true; o.sentLevel = level; }
  else { o.reachable = wireless->setOutput(o.node, o.ch, level, REMOTE_TTL_S); o.sent = o.reachable; o.sentLevel = level; }
}

// Mixes are starting points for full spectrum and red/blue fixtures: compact and gentle for seedlings, more blue for
// leaves, more red and far red for flowers and fruit. Every light can have its own mix instead.
const char* const kColours[] = {"white", "warm", "cool", "red", "blue", "green", "farred", "uv"};
const size_t kColourCount = sizeof(kColours) / sizeof(*kColours);
const Mix* builtinMix(const std::string& n) {
  static const std::map<std::string, Mix> all = {
    {"seedling", {{"white", 0.5f}, {"warm", 0.3f}, {"cool", 0.5f}, {"red", 0.3f}, {"blue", 0.5f}, {"green", 0.3f}, {"farred", 0}, {"uv", 0}}},
    {"veg", {{"white", 1}, {"warm", 0.6f}, {"cool", 1}, {"red", 0.6f}, {"blue", 1}, {"green", 0.5f}, {"farred", 0.1f}, {"uv", 0}}},
    {"flower", {{"white", 1}, {"warm", 1}, {"cool", 0.6f}, {"red", 1}, {"blue", 0.5f}, {"green", 0.4f}, {"farred", 0.4f}, {"uv", 0.2f}}},
    {"full", {{"white", 1}, {"warm", 1}, {"cool", 1}, {"red", 1}, {"blue", 1}, {"green", 1}, {"farred", 1}, {"uv", 1}}}};
  auto it = all.find(n); return it == all.end() ? nullptr : &it->second;
}
std::string Controller::mixFor(const Output& o) {
  if (o.mix != "stage") return o.mix;
  for (auto& id : o.areas) if (Area* a = area(id)) if (auto s = stage(*a)) {
    auto has = [&](const char* w) { return s->id.compare(0, strlen(w), w) == 0; };
    return has("seedling") || has("dark") ? "seedling" : has("flower") || has("fruit") || has("ripen") || has("fill") ? "flower" : "veg";
  }
  return "veg";
}
void Controller::driveLamps(Output& o) {
  if (o.lamps.empty()) return;
  uint64_t now = hal.ms(); o.mixNow = mixFor(o); const Mix* m = o.mix == "own" ? &o.own : builtinMix(o.mixNow);
  bool refresh = now - o.lampsSent >= 5000;
  for (auto& l : o.lamps) {
    float part = 1; if (m) { auto it = m->find(l.colour); part = it == m->end() ? 0 : it->second; }
    l.now = o.on ? std::clamp(o.level * part * l.most, 0.0f, 1.0f) : 0;
    if (l.sent == l.now && !refresh) continue;
    hal.setOutput(l.ch, l.now); l.sent = l.now;
  }
  if (refresh) o.lampsSent = now;
}

void Controller::applyOutputs() {
  uint64_t now = hal.ms();
  double dt = std::min<uint64_t>(now - _lastTick, 5000) / 1000.0;
  struct Want { bool on = false; float level = 1; std::string why; bool hard = false; };  // hard = safety, ignores the shortest run
  std::vector<Want> want(outputs.size());

  // Two passes: outputs that follow others are decided last
  for (int pass = 0; pass < 2; pass++)
    for (size_t i = 0; i < outputs.size(); i++) {
      Output& o = outputs[i];
      if (o.follows.empty() == (pass == 1)) continue;
      Want& w = want[i];
      if (o.on) o.onTodayS += dt;

      if (o.mode != Mode::Auto && o.manualUntil && now >= o.manualUntil) { o.mode = Mode::Auto; o.manualUntil = 0; event("system", o.name + " back to automatic"); }

      std::string blocked;
      w.why = "Nothing asks for it";
      float lvl = 0;
      for (auto& r : rules) {
        if (r.output != o.id || !r.enabled || !r.active) continue;
        if (r.block) { if (blocked.empty()) blocked = "Held off by '" + r.name + "'"; }
        else { if (!w.on) w.why = r.name; w.on = true; lvl = std::max(lvl, r.give); }
      }
      if (w.on) w.level = lvl;
      for (auto& f : o.follows) for (size_t k = 0; k < outputs.size(); k++) if (outputs[k].id == f && outputs[k].on && want[k].on) { w.on = true; w.level = 1; w.why = "Supplies " + outputs[k].name; }
      if (!blocked.empty()) { w.on = false; w.why = blocked; }
      if (now - _startMs < SETTLE_MS) { w.on = false; w.why = "Starting up"; }
      if (safeMode) { w.on = false; w.why = "Automations are paused"; w.hard = true; }
      if (o.mode == Mode::On) { w.on = true; w.level = o.manualLevel; w.why = "Switched on by " + o.manualBy; }
      if (o.mode == Mode::Off) { w.on = false; w.why = "Switched off by " + o.manualBy; w.hard = true; }

      // Safety: applies to automatic and manual alike
      auto cut = [&](const std::string& why) { w.on = false; w.why = why; w.hard = true; };
      if (!o.enabled) cut("Output is disabled");
      bool water = o.type == "pump" || o.type == "valve" || o.type == "doser";
      for (auto& aid : o.areas) {
        Area* a = area(aid);
        if (!a || !w.on) continue;
        float v;
        if (water && measure(*a, "leak", v) && v > 0) cut("Leak in " + a->name);
        if ((o.type == "pump" || o.type == "doser") && measure(*a, "tank_empty", v) && v > 0) cut("Tank is empty");
        if ((o.type == "light" || o.type == "heater") && std::isfinite(a->cutoutTemp) && measure(*a, "air_temp", v) && v >= a->cutoutTemp) cut(a->name + " is too hot");
      }
      if (w.on && o.heatDim && !o.lamps.empty()) {   // dim in time, so the light need not go out
        float want = 1; std::string hot;
        for (auto& aid : o.areas) if (Area* a = area(aid)) {
          float v; Range g; if (!measure(*a, "air_temp", v)) continue;
          float from = std::isfinite(a->cutoutTemp) ? a->cutoutTemp - 5 : INFINITY; if (target(*a, "air_temp", g) && std::isfinite(g.hi)) from = std::min(from, g.hi + 1);
          float k = std::clamp(1 - (v - from) / 4 * 0.7f, 0.3f, 1.0f); if (k < want) { want = k; hot = a->name; }
        }
        o.cool += std::clamp(want - o.cool, -0.02f, 0.005f);   // down within a minute, back up slowly
        w.level *= o.cool; if (o.cool < 0.995f) w.why += fmt(", dimmed to %.0f %%", o.cool * 100) + (hot.empty() ? "" : " because " + hot + " is hot");
      } else o.cool = 1;
      if (w.on && o.dailyMaxS && o.onTodayS >= o.dailyMaxS) cut("Daily run time used up");
      for (auto& n : o.notWith) if (Output* x = output(n)) if (w.on && x->on) cut("Waits for " + x->name);
      for (auto& x : outputs) if (w.on && x.on && std::count(x.notWith.begin(), x.notWith.end(), o.id)) cut("Waits for " + x.name);

      // Longest run: something is wrong (dead sensor, dry pump, leak), so lock until a person looks
      if (o.on && o.maxOnS && now - o.since >= o.maxOnS * 1000ull) {
        if (o.mode == Mode::On) { o.mode = Mode::Auto; o.manualUntil = 0; cut("Longest run time reached"); }
        else o.trip = "Ran for its longest allowed time (" + std::to_string(o.maxOnS) + " s)";
      }
      // Load current
      float amps;
      o.amps = o.node.empty() && hal.outputCurrent(o.ch, amps) ? amps : NAN;
      float worst = o.amps;                              // every channel has its own fuse
      for (auto& l : o.lamps) if ((l.ch != o.ch || !o.node.empty()) && hal.outputCurrent(l.ch, amps)) { worst = std::isfinite(worst) ? std::max(worst, amps) : amps; o.amps = std::isfinite(o.amps) ? o.amps + amps : amps; }
      if (o.on && std::isfinite(o.amps) && now - o.since > (worst > OUTPUT_MAX_AMPS * 1.5f ? 800 : 2000)) {   // motors draw more while they start
        float most = std::isfinite(o.maxAmps) ? std::min(o.maxAmps, OUTPUT_MAX_AMPS) : OUTPUT_MAX_AMPS;   // without a limit of its own: stop before the fuse blows
        float drew = o.amps > (std::isfinite(o.maxAmps) ? o.maxAmps : INFINITY) ? o.amps : worst;   // a limit of its own is for the whole light
        if (drew > most) { if (++o.overCount >= 2 || drew > most * 1.5f) o.trip = fmt("Drew %.2f A, the limit is %.2f A", drew, most); }
        else o.overCount = 0;
      }
      alert("load_" + o.id, o.on && now - o.since > 10000 && std::isfinite(o.amps) && std::isfinite(o.minAmps) && o.amps < o.minAmps * std::max(o.level, 0.2f), "warning", "'" + o.name + "' is on but draws almost no current. Check the device and its plug.");
      if (!o.trip.empty()) cut("Locked: " + o.trip);
      if (!o.trip.empty() && o.on) { saveState(); event("system", o.name + " locked off: " + o.trip); }
      alert("trip_" + o.id, !o.trip.empty(), "critical", "'" + o.name + "' is locked off. " + o.trip + ". Check it, then reset it.");

      // Gentle on compressors and power supplies
      if (o.on && !w.on && !w.hard && o.minOnS && now - o.since < o.minOnS * 1000ull) { w.on = true; w.level = o.level; w.why = "Finishing its shortest run"; }
      if (!o.on && w.on) {
        if (o.minOffS && now - (o.everOn ? o.since : _startMs) < o.minOffS * 1000ull) { w.on = false; w.why = "Resting before the next start"; }
        else if (_lastOn && now - _lastOn < STAGGER_MS) { w.on = false; w.why = "Waiting its turn"; }
      }
      drive(o, w.on, w.level, w.why);
      alert("node_" + o.id, !o.reachable, "critical", "The relay board of '" + o.name + "' does not answer. It switches off by itself when it loses contact.");
    }
}

std::string Controller::setMode(const std::string& id, const std::string& mode, int seconds, float level, const std::string& by) {
  Output* o = output(id);
  if (!o) return "Output not found";
  if (mode == "auto") { o->mode = Mode::Auto; o->manualUntil = 0; }
  else if (mode == "on" || mode == "off") {
    if (mode == "on" && !o->trip.empty()) return "This output is locked: " + o->trip + ". Reset it first";
    if (mode == "on" && !o->enabled) return "This output is disabled";
    if (seconds < 0 || seconds > 7 * 86400) return "Choose a time up to 7 days";
    o->mode = mode == "on" ? Mode::On : Mode::Off;
    o->manualLevel = std::isfinite(level) && level > 0 && level <= 1 ? level : 1;
    o->manualUntil = seconds ? hal.ms() + seconds * 1000ull : 0;
    o->manualBy = by;
  } else return "Mode must be auto, on or off";
  event(by, o->name + " set to " + mode);
  return "";
}

std::string Controller::resetTrip(const std::string& id, const std::string& by) {
  Output* o = output(id);
  if (!o) return "Output not found";
  o->trip.clear(); o->overCount = 0;
  for (auto& r : rules) if (r.output == id && r.type == "threshold") r.active = false;
  event(by, o->name + " reset");
  saveState();
  return "";
}

std::string Controller::setStage(const std::string& aid, const std::string& cropId, const std::string& stageId, int daysIn) {
  Area* a = area(aid);
  if (!a) return "Grow area not found";
  if (cropId.empty()) { a->crop.clear(); a->stage.clear(); a->stageStart = 0; save("areas"); return ""; }
  const Crop* c = crop(cropId);
  if (!c) return "Crop template not found";
  const Stage* s = nullptr;
  for (auto& x : c->stages) if (x.id == stageId || (stageId.empty() && !s)) s = &x;
  if (!s) return "That stage is not in the template";
  a->crop = cropId; a->stage = s->id;
  uint32_t t = hal.epoch();
  a->stageStart = t ? t - std::max(0, daysIn) * 86400 : 0;
  save("areas");
  event("system", a->name + ": " + c->name + ", " + s->name);
  return "";
}

// ------------------------------------------------------------------ alerts ---
void Controller::alert(const std::string& key, bool active, const char* sev, const std::string& text, const std::string& areaId) {
  for (size_t i = 0; i < alerts.size(); i++) if (alerts[i].key == key) {
    if (active) { alerts[i].text = text; alerts[i].live = true; return; }
    if (!alerts[i].live) return;
    alerts.erase(alerts.begin() + i);
    return;
  }
  if (!active) return;
  Alert a; a.key = key; a.text = text; a.severity = sev; a.area = areaId; a.sinceEpoch = hal.epoch(); a.sinceMs = hal.ms(); a.live = true;
  if (alerts.size() < 100) alerts.push_back(a);
  event("alert", text);
  if (!settings.webhook.empty() && a.severity != "info") {
    JsonDocument d; d["device"] = settings.name; d["severity"] = a.severity; d["message"] = text; d["time"] = a.sinceEpoch;
    std::string s; serializeJson(d, s);
    hal.notify(settings.webhook, s);
  }
}

void Controller::event(const std::string& who, const std::string& what) {
  JsonDocument d;
  d["t"] = hal.epoch(); d["who"] = who; d["what"] = what;
  std::string s; serializeJson(d, s); s += '\n';
  _storageBad = !hal.appendFile("/log/events.log", s);
  static thread_local int n = 0;
  if (++n % 50 == 0) {  // keep the last 64-128 kB
    std::string all;
    if (hal.readFile("/log/events.log", all) && all.size() > 65536) { hal.writeFile("/log/events.old", all); hal.removeFile("/log/events.log"); }
  }
}

static std::string label(std::string q) {   // air_temp -> Air temperature
  static const std::map<std::string, const char*> names{{"air_temp", "Air temperature"}, {"soil_temp", "Soil temperature"}, {"water_temp", "Water temperature"}, {"leaf_temp", "Leaf temperature"}, {"co2", "CO2"}, {"ph", "pH"}, {"ec", "EC"}, {"vpd", "VPD"}, {"dli", "Daily light"}, {"par", "Light"}, {"soil_ec", "Soil EC"}, {"tds", "TDS"}};
  auto n = names.find(q); if (n != names.end()) return n->second;
  for (auto& c : q) if (c == '_') c = ' ';
  if (!q.empty()) q[0] = toupper((unsigned char)q[0]);
  return q;
}

void Controller::watch() {
  uint64_t now = hal.ms();
  uint32_t t = hal.epoch();
  alert("clock", !t && now - _startMs > 120000, "warning", "The clock is not set, so timed automations and lights wait. Connect to Wi-Fi or set the time in System.");
  for (auto& s : sensors) {
    if (!s.enabled) { alert("sensor_" + s.id, false, "", ""); continue; }
    uint64_t ref = s.lastOkMs ? s.lastOkMs : std::max(s.addedMs, _startMs);
    bool lost = now - ref > s.stale() * 1000ull;
    alert("sensor_" + s.id, lost, "warning", "'" + s.name + "' stopped reporting" + (s.error.empty() ? "." : ": " + s.error + "."), s.area);
    for (auto& f : s.drv ? s.drv->values : std::vector<Field>{}) {
      auto it = s.vals.find(f.id);
      if (it == s.vals.end() || !it->second.seen) continue;
      float v = it->second.v;
      if (f.quantity == "battery") alert("bat_" + s.id, v < 15, "warning", "The battery of '" + s.name + "' is low (" + fmt("%.0f%%", v) + ").", s.area);
      if (f.quantity == "battery_v") alert("bat_" + s.id, v < 3.0f, "warning", "The battery of '" + s.name + "' is low (" + fmt("%.2f V", v) + ").", s.area);
    }
  }
  for (auto& a : areas) {
    float v;
    alert("leak_" + a.id, measure(a, "leak", v) && v > 0, "critical", "Water leak in " + a.name + ". Pumps and valves there are off.", a.id);
    alert("tank_" + a.id, measure(a, "tank_empty", v) && v > 0, "warning", "The tank of " + a.name + " is empty. Its pumps are off.", a.id);
    alert("hot_" + a.id, std::isfinite(a.cutoutTemp) && measure(a, "air_temp", v) && v >= a.cutoutTemp, "critical", a.name + " is too hot. Lights and heaters there are off.", a.id);
    for (auto& m : measures(a)) {
      Range r;
      bool out = target(a, m.first, r) && ((std::isfinite(r.lo) && m.second < r.lo) || (std::isfinite(r.hi) && m.second > r.hi));
      std::string k = "range_" + a.id + "_" + m.first;
      if (!out) { _outOfRange.erase(k); alert(k, false, "", ""); continue; }
      auto& since = _outOfRange[k];
      if (!since) since = now;
      if (now - since > 30 * 60000) alert(k, true, "warning", label(m.first) + " in " + a.name + (std::isfinite(r.lo) && m.second < r.lo ? " is too low" : " is too high") + " for more than 30 minutes" + (std::isfinite(r.lo) && std::isfinite(r.hi) ? fmt(" (target %.4g to %.4g)", r.lo, r.hi) : "") + ".", a.id);
    }
    // Next crop stage
    auto s = stage(a);
    if (s && a.autoAdvance && s->days && t && a.stageStart && t >= a.stageStart + s->days * 86400u) {
      auto c = crop(a.crop);
      for (size_t i = 0; i + 1 < c->stages.size(); i++) if (c->stages[i].id == a.stage) {
        std::string next = c->stages[i + 1].id, name = c->stages[i + 1].name;
        setStage(a.id, a.crop, next, 0);
        alert("stage_" + a.id, false, "", "");
        alert("stage_" + a.id, true, "info", a.name + " moved to the next stage: " + name + ".", a.id);
        break;
      }
    }
  }
}

void Controller::newDay(const struct tm& lt) {
  int k = dayKey(lt);
  if (k == _day) return;
  bool first = _day == 0;
  _day = k;
  if (first) return;
  for (auto& o : outputs) o.onTodayS = 0;
  for (auto& r : rules) r.dosesToday = 0, r.maxed = false;
  for (auto& a : areas) { a.dli = 0; a.dliDay = k; }
  saveState();
}

void Controller::tick() {
  std::lock_guard<std::recursive_mutex> g(mx);
  uint64_t now = hal.ms();
  uint32_t t = hal.epoch();
  if (t) newDay(localTime(t));
  for (auto& a : areas) {
    float par;
    if (measure(a, "par", par) && a.dliMs) a.dli += par * std::min<uint64_t>(now - a.dliMs, 10000) / 1000.0f / 1e6f;
    a.dliMs = now;
  }
  std::string fault = hal.fault();
  alert("board", !fault.empty(), "critical", fault);
  alert("storage", _storageBad, "critical", "Settings and history cannot be saved. The storage may be full or damaged.");
  watch();
  evalRules();
  applyOutputs();
  wireless->tick();
  _lastTick = now;

  if (now - _lastHist >= 300000) {
    _lastHist = now;
    std::map<std::string, float> m;
    for (auto& s : sensors) for (auto& v : s.vals) if (v.second.n) { m[s.id + "." + v.first] = v.second.sum / v.second.n; v.second.sum = 0; v.second.n = 0; }
    for (auto& a : areas) for (auto& x : measures(a)) m[a.id + "." + x.first] = x.second;
    for (auto& o : outputs) m[o.id + ".on"] = o.on ? o.level : 0;
    history->add(t, m);
  }
  if (now - _lastStateSave >= 600000) saveState();
  if (!_stableSaved && !safeMode && now - _startMs > STABLE_S * 1000ull) { _stableSaved = true; _crashes = 0; saveState(); }
  if (settings.autoSetup && !scanning && now >= _nextAutoScan && now - _startMs > 20000) { _nextAutoScan = now + 10 * 60000; _scanWanted = true; }
}

}  // namespace ng
