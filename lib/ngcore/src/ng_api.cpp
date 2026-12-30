#include "ng_api.h"
#include <algorithm>
#include "ng_crypto.h"
#include "ng_history.h"
#include "ng_wireless.h"

namespace ng {
static Response reply(const JsonDocument& d, int code = 200) { Response r; r.code = code; serializeJson(d, r.body); return r; }
Response jsonError(int code, const std::string& m) { JsonDocument d; d["error"] = m; return reply(d, code); }
static Response done(const std::string& err) { if (!err.empty()) return jsonError(400, err); JsonDocument d; d["ok"] = true; return reply(d); }

std::string Api::roleOf(const std::string& token) {
  std::lock_guard<std::recursive_mutex> g(_c.mx);
  if (_c.users.empty()) return "setup";
  uint64_t now = _c.hal.ms();
  for (auto& s : _sessions) if (!token.empty() && sameSecret(s.token, token)) {
    if (now - s.seen > 7 * 86400000ull) return "";
    s.seen = now;
    return s.role;
  }
  return "";
}

Response Api::login(const Request& q) {
  JsonDocument in;
  if (deserializeJson(in, q.body)) return jsonError(400, "Invalid request");
  uint64_t now = _c.hal.ms();
  auto& t = _tries[q.ip];
  if (_tries.size() > 200) { _tries.clear(); return jsonError(429, "Too many attempts. Wait a minute."); }
  if (t.first >= 5 && now - t.second < 60000) return jsonError(429, "Too many attempts. Wait a minute.");
  if (now - t.second >= 60000) t.first = 0;
  std::string name = str(in["user"]), pw = str(in["password"]);
  for (auto& u : _c.users) if (u.name == name && sameSecret(hashPassword(pw, u.salt), u.hash)) {
    _tries.erase(q.ip);
    uint8_t r[24]; _c.hal.random(r, 24);
    if (_sessions.size() >= 20) _sessions.erase(std::min_element(_sessions.begin(), _sessions.end(), [](const Session& a, const Session& b) { return a.seen < b.seen; }));
    _sessions.push_back({hex(r, 24), u.name, u.role, now});
    JsonDocument d; d["token"] = _sessions.back().token; d["user"] = u.name; d["role"] = u.role;
    return reply(d);
  }
  t.first++; t.second = now;
  _c.event(name.substr(0, 32), "Failed sign-in from " + q.ip);
  return jsonError(401, "Wrong name or password");
}

static std::string addUser(Controller& c, const std::string& name, const std::string& pw, const std::string& role) {
  if (!validId(name)) return "The name can have letters, digits, - and _";
  if (pw.size() < 8) return "The password needs at least 8 characters";
  if (role != "admin" && role != "operator" && role != "viewer") return "The role must be admin, operator or viewer";
  uint8_t s[16]; c.hal.random(s, 16);
  User u{name, role, hex(s, 16), ""}; u.hash = hashPassword(pw, u.salt);
  for (auto& x : c.users) if (x.name == name) {
    if (x.role == "admin" && role != "admin" && std::count_if(c.users.begin(), c.users.end(), [](User& y) { return y.role == "admin"; }) == 1) return "There must be at least one admin";
    x = u; c.save("users"); return "";
  }
  if (c.users.size() >= 20) return "The limit of 20 users is reached";
  c.users.push_back(u); c.save("users");
  return "";
}

Response Api::handle(const Request& q) {
  static const std::string base = "/api/v1/";
  if (q.path.compare(0, base.size(), base)) return jsonError(404, "Not found");
  Request r = q; r.path = q.path.substr(base.size());
  while (!r.path.empty() && r.path.back() == '/') r.path.pop_back();

  // Wi-Fi sensors use their own key: POST /api/v1/push/<device>?key=...
  if (r.path.compare(0, 5, "push/") == 0 && r.method == "POST") {
    std::lock_guard<std::recursive_mutex> g(_c.mx);
    if (!sameSecret(r.query["key"], _c.settings.pushKey)) return jsonError(401, "Wrong key");
    std::string dev = r.path.substr(5);
    if (!validId(dev)) return jsonError(400, "The device name can have letters, digits, - and _");
    JsonDocument d;
    if (r.body.size() > 2048 || deserializeJson(d, r.body)) return jsonError(400, "The body must be JSON");
    bool known = _c.ingestJson(dev, d.as<JsonVariantConst>());
    JsonDocument o; o["ok"] = true; o["known"] = known;
    return reply(o);
  }
  if (r.path == "login" && r.method == "POST") { std::lock_guard<std::recursive_mutex> g(_c.mx); return login(r); }
  std::string role = roleOf(r.token), user = "setup";
  {
    std::lock_guard<std::recursive_mutex> g(_c.mx);
    for (auto& s : _sessions) if (s.token == r.token) user = s.user;
    if (r.path == "hello" && r.method == "GET") {
      JsonDocument d; d["name"] = _c.settings.name; d["needsSetup"] = _c.users.empty(); d["signedIn"] = !role.empty() && role != "setup"; d["role"] = role; d["user"] = user; d["api"] = 1;
      return reply(d);
    }
    if (role == "setup") {
      if (r.path == "setup" && r.method == "POST") {
        JsonDocument in; deserializeJson(in, r.body);
        std::string e = addUser(_c, str(in["user"], "admin"), str(in["password"]), "admin");
        if (!e.empty()) return jsonError(400, e);
        if (in["name"].is<const char*>() && in["name"].as<std::string>().size()) { _c.settings.name = str(in["name"]); }
        if (in["tz"].is<const char*>()) { _c.settings.tz = str(in["tz"]); _c.applyTz(); }
        _c.save("settings");
        Request l = r; JsonDocument b; b["user"] = str(in["user"], "admin"); b["password"] = str(in["password"]); l.body.clear(); serializeJson(b, l.body);
        return login(l);
      }
      return jsonError(401, "Choose an admin password first");
    }
  }
  if (role.empty()) return jsonError(401, "Sign in first");
  if (r.method != "GET" && role == "viewer" && r.path != "logout" && r.path != "password") return jsonError(403, "Your account can only look");
  Response pr;
  if (platform && platform(r, role, pr)) return pr;
  return route(r, role, user);
}

Response Api::route(const Request& q, const std::string& role, const std::string& user) {
  std::vector<std::string> p;
  for (size_t i = 0; i <= q.path.size();) { size_t e = q.path.find('/', i); if (e == std::string::npos) e = q.path.size(); p.push_back(q.path.substr(i, e - i)); i = e + 1; }
  const std::string& k = p[0];
  std::string id = p.size() > 1 ? p[1] : "", sub = p.size() > 2 ? p[2] : "";
  bool get = q.method == "GET", post = q.method == "POST", del = q.method == "DELETE";
  bool admin = role == "admin";
  JsonDocument in;
  if (post && !q.body.empty() && deserializeJson(in, q.body)) return jsonError(400, "The request is not valid JSON");
  JsonObjectConst body = in.as<JsonObjectConst>();
  JsonDocument out;

  // Trying a driver talks to the sensor, which can take seconds: do it without the lock
  if (k == "try" && post) {
    std::string err;
    DriverPtr d;
    if (body["driver"].is<JsonObjectConst>()) { std::string t; serializeJson(body["driver"], t); d = Driver::parse(t, err); if (!d) return jsonError(400, err); }
    else { std::lock_guard<std::recursive_mutex> g(_c.mx); auto it = _c.drivers.find(str(body["driver"])); if (it == _c.drivers.end()) return jsonError(400, "Unknown sensor type"); d = it->second; }
    ReadResult r;
    if (isWireless(d->bus) || body["payload"].is<const char*>()) {
      Bytes b;
      std::string pl = str(body["payload"]);
      if (d->format == "json") b.assign(pl.begin(), pl.end());
      else if (!unhex(pl, b)) return jsonError(400, "The payload must be hex, e.g. 01 75 64");
      r = decodePayload(*d, b);
    } else {
      Conn c; c.load(body["conn"]);
      if (!c.addr && !d->addresses.empty()) c.addr = d->addresses[0];
      if (!c.addr && d->bus == Bus::Modbus) c.addr = 1;
      DriverState st;
      r = readSensor(_c.hal, *d, c, st);
    }
    out["ok"] = r.ok; if (!r.error.empty()) out["error"] = r.error; out["raw"] = hex(r.raw);
    auto v = out["values"].to<JsonArray>();
    for (auto& f : d->values) {
      if (f.hidden) continue;
      auto o = v.add<JsonObject>(); o["id"] = f.id; o["label"] = f.label; o["unit"] = f.unit; o["quantity"] = f.quantity;
      if (r.values.count(f.id)) putNum(o["value"], r.values[f.id]); else o["value"] = nullptr;
      if (r.bad.count(f.id)) o["problem"] = r.bad[f.id];
    }
    return reply(out);
  }

  std::lock_guard<std::recursive_mutex> g(_c.mx);

  if (k == "state" && get) {
    uint32_t t = _c.hal.epoch();
    out["time"] = t; out["uptimeS"] = (uint32_t)(_c.hal.ms() / 1000); out["name"] = _c.settings.name; out["safeMode"] = _c.safeMode;
    if (t) { auto lt = localTime(t); char b[64]; snprintf(b, sizeof b, "%04d-%02d-%02d %02d:%02d", lt.tm_year + 1900, lt.tm_mon + 1, lt.tm_mday, lt.tm_hour, lt.tm_min); out["local"] = b; }
    for (auto kind : {"areas", "sensors", "outputs", "rules"}) _c.dump(kind, out[kind].to<JsonArray>(), true);
    auto al = out["alerts"].to<JsonArray>();
    for (auto& a : _c.alerts) { auto o = al.add<JsonObject>(); o["key"] = a.key; o["text"] = a.text; o["severity"] = a.severity; o["area"] = a.area; o["since"] = a.sinceEpoch; o["acked"] = a.acked; }
    _c.wireless->dump(out["nodes"].to<JsonArray>(), false);
    _c.wireless->status(out["wireless"].to<JsonObject>());
    auto bd = out["board"].to<JsonObject>();
    bd["i2c"] = _c.hal.i2cChannels(); bd["modbus"] = _c.hal.modbusBuses(); bd["ports"] = _c.hal.sensorPorts(); bd["inputModes"] = _c.hal.inputModes();
    auto cn = bd["connectors"].to<JsonArray>(); for (int i = 0; i < _c.hal.outputChannels(); i++) cn.add(_c.hal.outputLabel(i));
    auto places = [&](const char* n, int count, auto get) { auto a = bd[n].to<JsonArray>(); for (int i = 0; i < count; i++) { auto p = get(i); auto o = a.add<JsonObject>(); o["plug"] = p.plug; o["pin"] = p.pin; if (n[0] == 'o') { o["label"] = _c.hal.outputLabel(i); o["dims"] = _c.hal.outputDimmable(i); o["signal"] = _c.hal.outputIsSignal(i); o["present"] = _c.hal.outputPresent(i); } } };
    places("portPlaces", _c.hal.sensorPorts(), [&](int i) { return _c.hal.portPlace(i); });
    places("i2cPlaces", _c.hal.i2cChannels(), [&](int i) { return _c.hal.i2cPlace(i); });
    places("modbusPlaces", _c.hal.modbusBuses(), [&](int i) { return _c.hal.modbusPlace(i); });
    places("outputPlaces", _c.hal.outputChannels(), [&](int i) { return _c.hal.outputPlace(i); });
    if (systemInfo) systemInfo(out["system"].to<JsonObject>());
    return reply(out);
  }

  static const char* const kinds[] = {"areas", "sensors", "outputs", "rules", "drivers", "crops"};
  bool isKind = std::any_of(std::begin(kinds), std::end(kinds), [&](const char* x) { return k == x; });
  if (isKind && sub.empty()) {
    if (get) { _c.dump(k, out.to<JsonArray>(), true); return reply(out); }
    if (post) {
      std::string e = _c.upsert(k, body, id);
      if (!e.empty()) return jsonError(400, e);
      _c.event(user, "Saved " + k + " '" + id + "'");
      out["id"] = id;
      return reply(out);
    }
    if (del) { std::string e = _c.remove(k, id); if (e.empty()) _c.event(user, "Removed " + k + " '" + id + "'"); return done(e); }
  }
  if (k == "outputs" && sub == "mode" && post) return done(_c.setMode(id, str(body["mode"]), body["seconds"] | 3600, num(body["level"], 1), user));
  if (k == "outputs" && sub == "reset" && post) return done(_c.resetTrip(id, user));
  if (k == "areas" && sub == "crop" && post) return done(_c.setStage(id, str(body["crop"]), str(body["stage"]), body["day"].is<int>() ? body["day"].as<int>() - 1 : 0));
  if (k == "sensors" && sub == "calibrate" && post) {
    // { value: "ph", points: [[measured, true], ...] } or { value, actual } for the reading right now
    Sensor* s = _c.sensor(id);
    if (!s) return jsonError(404, "Sensor not found");
    std::string v = str(body["value"]);
    JsonDocument j; auto cal = j["cal"].to<JsonObject>();
    for (auto& c : s->cal) if (c.first != v) for (auto& pt : c.second) { auto a = cal[c.first].as<JsonArray>().isNull() ? cal[c.first].to<JsonArray>() : cal[c.first].as<JsonArray>(); auto x = a.add<JsonArray>(); x.add(pt.first); x.add(pt.second); }
    if (body["points"].is<JsonArrayConst>()) { if (body["points"].size() > 6) return jsonError(400, "Use at most 6 points"); if (body["points"].size()) cal[v] = body["points"]; }
    std::string e = _c.upsert("sensors", j.as<JsonObjectConst>(), id);
    if (e.empty()) _c.event(user, "Calibrated " + s->name);
    return done(e);
  }

  if (k == "history" && get) {
    auto qv = [&](const char* n, uint32_t d) { auto i = q.query.find(n); return i == q.query.end() ? d : (uint32_t)strtoul(i->second.c_str(), nullptr, 10); };
    auto s = q.query.find("series");
    if (s == q.query.end()) { auto a = out.to<JsonArray>(); for (auto& n : _c.history->series()) a.add(n); return reply(out); }
    uint32_t to = qv("to", _c.hal.epoch()), from = qv("from", to > 86400 ? to - 86400 : 0);
    auto a = out.to<JsonArray>();
    for (auto& pt : _c.history->query(s->second, from, to, std::min<uint32_t>(qv("points", 300), 600))) { auto x = a.add<JsonArray>(); x.add(pt.t); putNum(x.add<JsonVariant>(), pt.v); }
    return reply(out);
  }
  if (k == "events" && get) {
    std::string s; _c.hal.readFile("/log/events.log", s);
    auto a = out.to<JsonArray>();
    int n = 0; size_t e = s.size();
    while (e > 0 && n < 200) {
      size_t b = s.rfind('\n', e - 1 > 0 ? e - 2 : 0); b = b == std::string::npos ? 0 : b + 1;
      JsonDocument l; if (!deserializeJson(l, s.data() + b, e - b)) { a.add(l); n++; }
      e = b;
    }
    return reply(out);
  }
  if (k == "alerts" && sub == "ack" && post) {
    for (size_t i = 0; i < _c.alerts.size(); i++) if (_c.alerts[i].key == id) {
      if (_c.alerts[i].severity == "info") _c.alerts.erase(_c.alerts.begin() + i); else _c.alerts[i].acked = true;
      return done("");
    }
    return jsonError(404, "That alert is gone");
  }
  if (k == "scan") {
    if (post) { _c.requestScan(); return done(""); }
    out["running"] = _c.scanning || _c.scanWanted(); out["note"] = _c.scanNote; out["finished"] = _c.scanEpoch;
    out["i2c"] = _c.hal.i2cChannels(); out["modbus"] = _c.hal.modbusBuses(); out["ports"] = _c.hal.sensorPorts();
    auto a = out["found"].to<JsonArray>();
    for (auto& f : _c.found) {
      auto o = a.add<JsonObject>(); o["bus"] = busName(f.bus); f.conn.save(o["conn"].to<JsonObject>()); o["name"] = f.name; o["sure"] = f.sure;
      if (f.rssi) o["rssi"] = f.rssi;
      if (!f.payload.empty()) o["payload"] = f.bus == Bus::Push ? std::string(f.payload.begin(), f.payload.end()) : hex(f.payload);
      auto d = o["drivers"].to<JsonArray>(); for (auto& x : f.drivers) d.add(x);
      o["ageS"] = (uint32_t)((_c.hal.ms() - f.seenMs) / 1000);
    }
    return reply(out);
  }
  if (k == "wireless" && post && id == "pair") { _c.wireless->pair(body["seconds"] | 120); return done(""); }
  if (k == "wireless" && id == "nodes") {
    if (post) { std::string n = sub, e = _c.wireless->saveNode(body, n); if (!e.empty()) return jsonError(400, e); out["id"] = n; return reply(out); }
    if (del) return done(_c.wireless->removeNode(sub));
  }
  if (k == "wireless" && id == "devices") {
    if (post) return done(_c.wireless->lora.add(str(body["devEui"]), str(body["joinEui"]), str(body["appKey"]), str(body["name"])));
    if (del) return _c.wireless->lora.remove(sub) ? done("") : jsonError(404, "Not found");
  }
  if (k == "password" && post) {
    for (auto& u : _c.users) if (u.name == user) {
      if (!sameSecret(hashPassword(str(body["old"]), u.salt), u.hash)) return jsonError(400, "The current password is wrong");
      std::string r = u.role;
      return done(addUser(_c, user, str(body["new"]), r));
    }
    return jsonError(400, "Unknown user");
  }
  if (k == "logout" && post) { _sessions.erase(std::remove_if(_sessions.begin(), _sessions.end(), [&](Session& s) { return s.token == q.token; }), _sessions.end()); return done(""); }

  // --- admin only below ---
  if (!admin) return (k == "settings" && get) ? jsonError(403, "Only an admin can see the settings") : jsonError(k == "users" || k == "backup" || k == "settings" || k == "time" || k == "resume" || k == "restart" || k == "factory-reset" ? 403 : 404, "Only an admin can do this");
  if (k == "settings") {
    if (post) {
      auto& s = _c.settings;
      if (body["name"].is<const char*>()) { if (str(body["name"]).empty()) return jsonError(400, "Give the controller a name"); s.name = str(body["name"]); }
      if (body["tz"].is<const char*>()) { s.tz = str(body["tz"]); _c.applyTz(); }
      if (body["webhook"].is<const char*>()) { std::string w = str(body["webhook"]); if (!w.empty() && w.compare(0, 7, "http://") && w.compare(0, 8, "https://")) return jsonError(400, "The alert address must start with http:// or https://"); s.webhook = w; }
      if (body["autoSetup"].is<bool>()) s.autoSetup = body["autoSetup"];
      _c.save("settings"); _c.event(user, "Changed the settings");
    }
    auto& s = _c.settings;
    out["name"] = s.name; out["tz"] = s.tz; out["webhook"] = s.webhook; out["autoSetup"] = s.autoSetup; out["pushKey"] = s.pushKey;
    return reply(out);
  }
  if (k == "users") {
    if (get) { auto a = out.to<JsonArray>(); for (auto& u : _c.users) { auto o = a.add<JsonObject>(); o["name"] = u.name; o["role"] = u.role; } return reply(out); }
    if (post) {
      std::string n = str(body["name"]), e = addUser(_c, n, str(body["password"]), str(body["role"]));
      if (e.empty()) { _sessions.erase(std::remove_if(_sessions.begin(), _sessions.end(), [&](Session& s) { return s.user == n && s.token != q.token; }), _sessions.end()); _c.event(user, "Saved user " + n); }
      return done(e);
    }
    if (del) {
      if (id == user) return jsonError(400, "You cannot remove yourself");
      auto n = _c.users.size();
      _c.users.erase(std::remove_if(_c.users.begin(), _c.users.end(), [&](User& u) { return u.name == id; }), _c.users.end());
      if (n == _c.users.size()) return jsonError(404, "User not found");
      _sessions.erase(std::remove_if(_sessions.begin(), _sessions.end(), [&](Session& s) { return s.user == id; }), _sessions.end());
      _c.save("users"); _c.event(user, "Removed user " + id);
      return done("");
    }
  }
  if (k == "backup") {
    if (get) { _c.backup(out.to<JsonObject>()); Response r = reply(out); r.filename = "neurogrow-backup.json"; return r; }
    if (post) { std::string e = _c.applyBackup(body); if (e.empty()) _c.event(user, "Restored a backup"); return done(e); }
  }
  if (k == "time" && post) {
    uint32_t t = body["epoch"] | 0u;
    if (t < 1700000000u) return jsonError(400, "That time is not valid");
    _c.hal.setEpoch(t); _c.event(user, "Set the clock");
    return done("");
  }
  if (k == "resume" && post) { _c.leaveSafeMode(); _c.event(user, "Resumed automations"); return done(""); }
  if (k == "restart" && post) { _c.event(user, "Restarted the controller"); _c.saveState(); for (auto& o : _c.outputs) if (o.node.empty()) _c.hal.setOutput(o.ch, 0); _c.hal.restart(); return done(""); }
  if (k == "factory-reset" && post) {
    if (str(body["confirm"]) != "erase") return jsonError(400, "Type erase to confirm");
    for (auto dir : {"/cfg", "/hist", "/log"}) for (auto& f : _c.hal.listFiles(dir)) _c.hal.removeFile(std::string(dir) + "/" + f);
    _c.hal.removeFile("/state.json");
    for (auto& o : _c.outputs) if (o.node.empty()) _c.hal.setOutput(o.ch, 0);
    _c.hal.restart();
    return done("");
  }
  return jsonError(404, "Not found");
}
}  // namespace ng
