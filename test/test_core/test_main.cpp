// Control-core tests. Run with: pio test -e native
#include <unity.h>
#include <functional>
#include "ng_api.h"
#include "ng_crypto.h"
#include "ng_expr.h"
#include "ng_history.h"
#include "ng_wireless.h"
#include "virtual_board.h"

using namespace ng;
using ngsim::VirtualBoard;

void setUp() {}
void tearDown() {}

struct Rig {
  VirtualBoard b;
  std::unique_ptr<Controller> c;
  std::unique_ptr<Api> api;
  std::string token;
  explicit Rig(bool plants = false) { b.plants = plants; b.clock = 1767247200; /* 2026-01-01 08:00 SAST */ boot(); }
  void boot() { c.reset(new Controller(b)); c->begin(); c->settings.autoSetup = false; api.reset(new Api(*c)); }
  void run(uint32_t s, uint32_t step = 1000) {
    for (uint64_t end = b.now + s * 1000ull; b.now < end;) { b.advance(step); while (c->pollSensors()) {} b.pump(*c->wireless); c->tick(); }
  }
  std::string put(const char* kind, const char* json, std::string id = "") {
    JsonDocument d; auto e = deserializeJson(d, json); TEST_ASSERT_FALSE_MESSAGE(e, json);
    return c->upsert(kind, d.as<JsonObjectConst>(), id);
  }
  void ok(const char* kind, const char* json) { auto e = put(kind, json); TEST_ASSERT_EQUAL_STRING_MESSAGE("", e.c_str(), json); }
  bool on(const char* id) { return c->output(id)->on; }
  bool alerted(const std::string& k) { for (auto& a : c->alerts) if (a.key == k) return true; return false; }
  void basics() {
    ok("areas", R"({"id":"a","name":"Tent"})");
    ok("areas", R"({"id":"b","name":"Bench"})");
    ok("sensors", R"({"id":"air","driver":"sht3x","area":"a","conn":{"port":0,"addr":68}})");
    ok("sensors", R"({"id":"soil","driver":"soil_analog","area":"a","conn":{"port":0}})");
    ok("sensors", R"({"id":"soilb","driver":"soil_analog","area":"b","conn":{"port":1}})");
    ok("outputs", R"({"id":"light","name":"Light","type":"light","ch":0,"areas":["a"]})");
    ok("outputs", R"({"id":"fan","name":"Fan","type":"fan","ch":1,"areas":["a"]})");
    ok("outputs", R"({"id":"pump","name":"Pump","type":"pump","ch":2,"areas":["a"]})");
    ok("outputs", R"({"id":"pumpb","name":"Pump B","type":"pump","ch":3,"areas":["b"]})");
    ok("outputs", R"({"id":"heat","name":"Heater","type":"heater","ch":4,"areas":["a"]})");
    ok("outputs", R"({"id":"acid","name":"pH down","type":"doser","ch":5,"areas":["a"]})");
  }
  Response call(const char* m, const std::string& path, const std::string& body = "", std::map<std::string, std::string> q = {}) {
    Request r; r.method = m; r.path = "/api/v1/" + path; r.body = body; r.token = token; r.ip = "1.2.3.4"; r.query = q;
    return api->handle(r);
  }
};

static double ev(const char* e, double x = 0) { double o; std::string err; bool k = evalExpr(e, [&](const std::string& n, double& v) { v = x; return n == "x"; }, o, err); TEST_ASSERT_TRUE_MESSAGE(k, err.c_str()); return o; }

// ------------------------------------------------------------ formulas, crypto
void test_expr() {
  TEST_ASSERT_FLOAT_WITHIN(1e-6, 14, ev("2+3*4"));
  TEST_ASSERT_FLOAT_WITHIN(1e-6, -4, ev("-2^2"));
  TEST_ASSERT_FLOAT_WITHIN(1e-6, 0.25, ev("2^-2"));
  TEST_ASSERT_FLOAT_WITHIN(1e-6, 50, ev("map(x,4,20,0,100)", 12));
  TEST_ASSERT_FLOAT_WITHIN(1e-6, 1, ev("x>2 && x<5 ? 1 : 0", 3));
  double o; std::string e;
  for (auto bad : {"2+", "(1", "foo(1)", "1 2", "y", "1/0", "", "sqrt(0-1)"}) { e.clear(); TEST_ASSERT_FALSE_MESSAGE(evalExpr(bad, nullptr, o, e), bad); TEST_ASSERT_TRUE(e.size()); }
  TEST_ASSERT_FALSE(evalExpr(std::string(500, '('), nullptr, o, e));
}
void test_crypto() {
  uint8_t h[32]; Sha256 s; s.update("abc", 3); s.finish(h);
  TEST_ASSERT_EQUAL_STRING("BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD", hex(h, 32).c_str());
  Bytes k, m; unhex("2b7e151628aed2a6abf7158809cf4f3c", k);
  Aes128 a(k.data()); unhex("6bc1bee22e409f96e93d7e117393172a", m); Bytes blk = m; a.encrypt(blk.data());
  TEST_ASSERT_EQUAL_STRING("3AD77BB40D7A3660A89ECAF32466EF97", hex(blk).c_str());
  uint8_t t[16];
  a.cmac(m.data(), 0, t);  TEST_ASSERT_EQUAL_STRING("BB1D6929E95937287FA37D129B756746", hex(t, 16).c_str());   // RFC 4493
  a.cmac(m.data(), 16, t); TEST_ASSERT_EQUAL_STRING("070A16B46B4D4144F79BDD9DD04A287C", hex(t, 16).c_str());
}

// ------------------------------------------------------------ drivers
void test_builtin_drivers_parse() {
  for (size_t i = 0; i < kBuiltinDriverCount; i++) { std::string e; TEST_ASSERT_TRUE_MESSAGE(Driver::parse(kBuiltinDrivers[i], e) != nullptr, (std::to_string(i) + ": " + e).c_str()); }
  for (size_t i = 0; i < kBuiltinCropCount; i++) { std::string e; Crop c; TEST_ASSERT_TRUE_MESSAGE(parseCrop(kBuiltinCrops[i], c, e), e.c_str()); }
}
struct RegHal : VirtualBoard {  // plain register sensor
  std::map<uint8_t, uint8_t> reg;
  bool i2c(uint8_t, uint8_t, const uint8_t* w, size_t wn, uint8_t* r, size_t rn) override { static uint8_t p; if (wn) p = w[0]; for (size_t i = 0; i < rn; i++) r[i] = reg[p + i]; return true; }
};
void test_bme280_datasheet_example() {
  // Worked example from the Bosch BMP280 datasheet: 25.08 C and 1006.53 hPa
  RegHal h; int16_t t[12] = {27504, 26435, -1000, (int16_t)36477, -10685, 3024, 2855, 140, -7, 15500, -14600, 6000};
  for (int i = 0; i < 12; i++) { h.reg[0x88 + 2 * i] = t[i] & 0xFF; h.reg[0x89 + 2 * i] = t[i] >> 8; }
  uint32_t P = 415148 << 4, T = 519888 << 4;
  for (int i = 0; i < 3; i++) { h.reg[0xF7 + i] = P >> (16 - 8 * i); h.reg[0xFA + i] = T >> (16 - 8 * i); }
  h.reg[0xA1] = 75; h.reg[0xE1] = 112; h.reg[0xE2] = 1; h.reg[0xE4] = 19; h.reg[0xE5] = 0x20; h.reg[0xE6] = 3; h.reg[0xE7] = 30; h.reg[0xFD] = 0x72; h.reg[0xFE] = 0x10;
  std::string e; DriverPtr d; for (size_t i = 0; i < kBuiltinDriverCount; i++) { auto x = Driver::parse(kBuiltinDrivers[i], e); if (x->id == "bme280") d = x; }
  DriverState st; Conn c; c.addr = 0x76; auto r = readSensor(h, *d, c, st);
  TEST_ASSERT_TRUE_MESSAGE(r.ok, r.error.c_str());
  TEST_ASSERT_FLOAT_WITHIN(0.01, 25.08, r.values["temperature"]);
  TEST_ASSERT_FLOAT_WITHIN(0.02, 1006.53, r.values["pressure"]);
  // Bosch reference humidity formula, written out independently
  double tf = 25.08 * 5120, vh = tf - 76800; int H4 = 19 << 4 | 0, H5 = 3 << 4 | 2;
  vh = (0x7210 - (H4 * 64.0 + H5 / 16384.0 * vh)) * (368 / 65536.0 * (1 + 30 / 67108864.0 * vh * (1 + 0 / 67108864.0 * vh))); vh *= 1 - 75 * vh / 524288;
  TEST_ASSERT_FLOAT_WITHIN(0.1, vh, r.values["humidity"]);
}
static ReadResult dec(Rig& r, const char* drv, const char* hx) { Bytes b; unhex(hx, b); return decodePayload(*r.c->drivers[drv], b); }
void test_wireless_payloads() {
  Rig r;
  auto a = dec(r, "milesight_em300th", "01 75 5C 03 67 34 01 04 68 65");  // Milesight user guide: 92 %, 30.8 C, 50.5 %
  TEST_ASSERT_FLOAT_WITHIN(0.01, 92, a.values["battery"]); TEST_ASSERT_FLOAT_WITHIN(0.01, 30.8, a.values["temperature"]); TEST_ASSERT_FLOAT_WITHIN(0.01, 50.5, a.values["humidity"]);
  a = dec(r, "dragino_lht65", "CB F6 0B 0D 03 76 01 0A DD 7F FF");       // Dragino manual: 3.062 V, 28.29 C, 88.6 %
  TEST_ASSERT_FLOAT_WITHIN(0.001, 3.062, a.values["battery"]); TEST_ASSERT_FLOAT_WITHIN(0.01, 28.29, a.values["temperature"]); TEST_ASSERT_FLOAT_WITHIN(0.01, 88.6, a.values["humidity"]);
  a = dec(r, "cayenne_lpp", "01 67 FF D7 02 68 64");                      // -4.1 C, 50 %
  TEST_ASSERT_FLOAT_WITHIN(0.01, -4.1, a.values["temperature"]); TEST_ASSERT_FLOAT_WITHIN(0.01, 50, a.values["humidity"]);
  a = dec(r, "ble_ruuvi", "05 12 FC 53 94 C3 7C 00 04 FF FC 04 0C AC 36 42 00 CD CB B8 33 4C 88 4F");  // Ruuvi test vector: 24.3 C, 53.49 %, 1000.44 hPa
  TEST_ASSERT_FLOAT_WITHIN(0.01, 24.3, a.values["temperature"]); TEST_ASSERT_FLOAT_WITHIN(0.01, 53.49, a.values["humidity"]); TEST_ASSERT_FLOAT_WITHIN(0.01, 1000.44, a.values["pressure"]);
  a = dec(r, "ble_govee5075", "00 03 21 5D 64 00");                       // 0x03215D = 205149: 20.5 C, 14.9 %
  TEST_ASSERT_FLOAT_WITHIN(0.01, 20.5, a.values["temperature"]); TEST_ASSERT_FLOAT_WITHIN(0.01, 14.9, a.values["humidity"]);
  for (auto junk : {"", "01", "01 75", "FF FF FF", "03 67 34"}) for (auto& d : r.c->drivers) { Bytes b; unhex(junk, b); if (isWireless(d.second->bus)) decodePayload(*d.second, b); }  // must not crash
  TEST_ASSERT_FALSE(dec(r, "milesight_em300th", "").ok);
}
void test_bad_drivers_are_refused() {
  Rig r;
  TEST_ASSERT_TRUE(r.put("drivers", R"({"id":"x","bus":"i2c","values":[{"id":"v"}]})").size());
  TEST_ASSERT_TRUE(r.put("drivers", R"({"id":"x","bus":"analog","values":[{"id":"v","expr":"x*("}]})").size());
  TEST_ASSERT_TRUE(r.put("drivers", R"J({"id":"x","bus":"analog","values":[{"id":"v","expr":"boom(x)"}]})J").size());
  TEST_ASSERT_TRUE(r.put("drivers", R"({"id":"sht3x","bus":"analog","values":[{"id":"v"}]})").size());
  r.ok("drivers", R"({"id":"mine","name":"Mine","bus":"analog","values":[{"id":"v","quantity":"soil_moisture","expr":"x/20"}]})");
}
void test_custom_driver_end_to_end() {
  Rig r; r.ok("areas", R"({"id":"a","name":"Tent"})");
  r.ok("drivers", R"({"id":"mypar","name":"My PAR","bus":"modbus","baud":4800,"read":[{"reg":0}],"values":[{"id":"p","quantity":"par","at":0}]})");
  r.ok("sensors", R"({"id":"p","driver":"mypar","area":"a","conn":{"port":1,"addr":2}})");
  r.b.room.par = 500; r.run(5);
  float v; TEST_ASSERT_TRUE(r.c->measure(*r.c->area("a"), "par", v)); TEST_ASSERT_FLOAT_WITHIN(6, 500, v);
  r.boot(); r.run(5);  // survives a restart
  TEST_ASSERT_TRUE(r.c->measure(*r.c->area("a"), "par", v));
}

// ------------------------------------------------------------ areas and sensors
void test_areas_are_separate() {
  Rig r; r.basics(); r.b.room.soil[0] = 30; r.b.room.soil[1] = 70; r.run(5);
  float a, b; TEST_ASSERT_TRUE(r.c->measure(*r.c->area("a"), "soil_moisture", a)); TEST_ASSERT_TRUE(r.c->measure(*r.c->area("b"), "soil_moisture", b));
  TEST_ASSERT_FLOAT_WITHIN(1, 30, a); TEST_ASSERT_FLOAT_WITHIN(1, 70, b);
  TEST_ASSERT_FALSE(r.c->measure(*r.c->area("b"), "air_temp", a));
}
void test_vpd() { TEST_ASSERT_FLOAT_WITHIN(0.02, 1.27, vpdKpa(25, 60, 25)); }
void test_two_point_calibration() {
  Rig r; r.basics(); r.b.room.soil[0] = 50;
  r.ok("sensors", R"({"id":"soil","cal":{"moisture":[[20,10],[60,90]]}})");
  r.run(5); float v; r.c->sensorValue("soil.moisture", v); TEST_ASSERT_FLOAT_WITHIN(2, 70, v);
}
void test_connection_conflicts() {
  Rig r; r.basics();
  TEST_ASSERT_TRUE(r.put("sensors", R"({"driver":"soil_analog","conn":{"port":0}})").size());
  TEST_ASSERT_TRUE(r.put("sensors", R"({"driver":"soil_analog","conn":{"port":9}})").size());
  TEST_ASSERT_TRUE(r.put("outputs", R"({"name":"X","ch":0})").size());
  TEST_ASSERT_TRUE(r.c->remove("areas", "a").size());
}

// ------------------------------------------------------------ safety
void test_off_at_boot_and_settle() {
  Rig r; r.basics(); r.b.room.soil[0] = 10;
  r.ok("rules", R"({"id":"w","area":"a","output":"pump","quantity":"soil_moisture","below":true,"on":35,"off":45})");
  r.run(20); TEST_ASSERT_TRUE(r.on("pump"));
  r.b.level[2] = 1; r.boot(); TEST_ASSERT_EQUAL_FLOAT(0, r.b.level[2]);
  r.run(8); TEST_ASSERT_FALSE(r.on("pump")); r.run(6); TEST_ASSERT_TRUE(r.on("pump"));
}
void test_dead_sensor_switches_off() {  // the bug in the old firmware: -1 counted as dry
  Rig r; r.basics(); r.b.room.soil[0] = 20;
  r.ok("outputs", R"({"id":"pump","maxOnS":0})");
  r.ok("rules", R"({"id":"w","area":"a","output":"pump","quantity":"soil_moisture","below":true,"on":35,"off":45})");
  r.run(20); TEST_ASSERT_TRUE(r.on("pump"));
  r.b.dead.insert("soil1"); r.run(70); TEST_ASSERT_FALSE(r.on("pump"));
  r.run(120); TEST_ASSERT_TRUE(r.alerted("sensor_soil")); TEST_ASSERT_TRUE(r.alerted("rule_w"));
  r.b.dead.clear(); r.run(40); TEST_ASSERT_TRUE(r.on("pump")); TEST_ASSERT_FALSE(r.alerted("sensor_soil"));
}
void test_never_seen_sensor_keeps_off() {
  Rig r; r.basics(); r.b.dead.insert("soil1");
  r.ok("rules", R"({"id":"w","area":"a","output":"pump","quantity":"soil_moisture","below":true,"on":35,"off":45})");
  r.run(300); TEST_ASSERT_FALSE(r.on("pump")); TEST_ASSERT_FALSE(r.c->output("pump")->everOn);
}
void test_hysteresis() {
  Rig r; r.basics(); r.b.room.air = 29;
  r.ok("rules", R"({"id":"f","area":"a","output":"fan","quantity":"air_temp","below":false,"on":28,"off":25})");
  r.run(30); TEST_ASSERT_TRUE(r.on("fan")); r.b.room.air = 26.5; r.run(30); TEST_ASSERT_TRUE(r.on("fan"));
  r.b.room.air = 24.5; r.run(30); TEST_ASSERT_FALSE(r.on("fan")); r.b.room.air = 26.5; r.run(30); TEST_ASSERT_FALSE(r.on("fan"));
  TEST_ASSERT_TRUE(r.put("rules", R"({"area":"a","output":"fan","quantity":"air_temp","below":false,"on":25,"off":28})").size());
}
void test_longest_run_locks() {
  Rig r; r.basics(); r.b.room.soil[0] = 20; r.ok("outputs", R"({"id":"pump","maxOnS":60})");
  r.ok("rules", R"({"id":"w","area":"a","output":"pump","quantity":"soil_moisture","below":true,"on":35,"off":45})");
  r.run(100); TEST_ASSERT_FALSE(r.on("pump")); TEST_ASSERT_TRUE(r.alerted("trip_pump"));
  r.run(600); TEST_ASSERT_FALSE(r.on("pump"));
  TEST_ASSERT_TRUE(r.c->setMode("pump", "on", 60, 1, "me").size());
  r.boot(); r.run(60); TEST_ASSERT_FALSE(r.on("pump"));  // still locked after a restart
  r.c->resetTrip("pump", "me"); r.run(5); TEST_ASSERT_TRUE(r.on("pump"));
}
void test_overcurrent() {
  Rig r; r.basics(); r.ok("outputs", R"({"id":"pump","maxAmps":3})"); r.b.shortCircuit = true;
  r.run(12); r.c->setMode("pump", "on", 60, 1, "me"); r.run(6);
  TEST_ASSERT_FALSE(r.on("pump")); TEST_ASSERT_TRUE(r.alerted("trip_pump")); TEST_ASSERT_EQUAL_FLOAT(0, r.b.level[2]);
}
void test_leak_and_tank() {
  Rig r; r.basics(); r.ok("sensors", R"({"id":"lk","driver":"leak","area":"a","conn":{"port":3}})"); r.ok("sensors", R"({"id":"tk","driver":"float_low","area":"b","conn":{"port":4}})");
  r.run(12); r.c->setMode("pump", "on", 500, 1, "me"); r.c->setMode("pumpb", "on", 500, 1, "me"); r.run(5);
  TEST_ASSERT_TRUE(r.on("pump")); TEST_ASSERT_TRUE(r.on("pumpb"));
  r.b.leak = true; r.run(12); TEST_ASSERT_FALSE(r.on("pump")); TEST_ASSERT_TRUE(r.on("pumpb")); TEST_ASSERT_TRUE(r.alerted("leak_a"));
  r.b.tankEmpty = true; r.run(12); TEST_ASSERT_FALSE(r.on("pumpb"));
}
void test_heat_cutout() {
  Rig r; r.basics(); r.run(12); r.c->setMode("light", "on", 0, 1, "me"); r.c->setMode("heat", "on", 0, 1, "me"); r.run(5); TEST_ASSERT_TRUE(r.on("light"));
  r.b.room.air = 42; r.run(15); TEST_ASSERT_FALSE(r.on("light")); TEST_ASSERT_FALSE(r.on("heat")); TEST_ASSERT_TRUE(r.alerted("hot_a"));
}
void test_manual_expires() {
  Rig r; r.basics(); r.run(12); r.c->setMode("fan", "on", 30, 1, "me"); r.run(5); TEST_ASSERT_TRUE(r.on("fan")); r.run(30); TEST_ASSERT_FALSE(r.on("fan"));
}
void test_crash_loop_pauses_automation() {
  Rig r; r.basics(); r.b.room.soil[0] = 10;
  r.ok("rules", R"({"id":"w","area":"a","output":"pump","quantity":"soil_moisture","below":true,"on":35,"off":45})");
  for (int i = 0; i < 6; i++) { r.boot(); r.run(20); }
  TEST_ASSERT_TRUE(r.c->safeMode); TEST_ASSERT_FALSE(r.on("pump"));
  r.c->leaveSafeMode(); r.run(5); TEST_ASSERT_TRUE(r.on("pump"));
  r.run(310); r.boot(); TEST_ASSERT_FALSE(r.c->safeMode);
}
void test_condition_does_not_flicker() {
  Rig r; r.basics(); r.ok("outputs", R"({"id":"fan","minOnS":0,"minOffS":0})");
  r.ok("rules", R"({"id":"v","area":"a","output":"fan","quantity":"humidity","below":false,"on":50,"off":40,"conds":[{"quantity":"air_temp","above":true,"value":22}]})");
  r.b.room.air = 23; r.run(40); TEST_ASSERT_TRUE(r.on("fan")); r.b.room.air = 21.8; r.run(15); TEST_ASSERT_FALSE(r.on("fan"));
  r.b.room.air = 22.2; r.run(15); TEST_ASSERT_FALSE(r.on("fan")); r.b.room.air = 23; r.run(15); TEST_ASSERT_TRUE(r.on("fan"));
}
void test_interlock_and_stagger() {
  Rig r; r.basics(); r.ok("outputs", R"({"id":"heat","notWith":["fan"]})"); r.run(12);
  r.c->setMode("fan", "on", 60, 1, "me"); r.c->setMode("heat", "on", 60, 1, "me"); r.run(10);
  TEST_ASSERT_TRUE(r.on("fan")); TEST_ASSERT_FALSE(r.on("heat"));
  r.c->setMode("fan", "auto", 0, 1, "me"); r.run(5); TEST_ASSERT_TRUE(r.on("heat"));
}
void test_shared_pump_follows_valves() {
  Rig r; r.ok("areas", R"({"id":"a","name":"A"})");
  r.ok("outputs", R"({"id":"v1","name":"Valve 1","type":"valve","ch":0})"); r.ok("outputs", R"({"id":"v2","name":"Valve 2","type":"valve","ch":1})");
  r.ok("outputs", R"({"id":"p","name":"Main pump","type":"pump","ch":2,"follows":["v1","v2"]})");
  r.run(12); TEST_ASSERT_FALSE(r.on("p")); r.c->setMode("v1", "on", 20, 1, "me"); r.run(4); TEST_ASSERT_TRUE(r.on("p"));
  r.c->setMode("v2", "on", 60, 1, "me"); r.run(25); TEST_ASSERT_TRUE(r.on("p")); r.c->setMode("v2", "auto", 0, 1, "me"); r.run(3); TEST_ASSERT_FALSE(r.on("p"));
  r.boot(); TEST_ASSERT_EQUAL(2, r.c->output("p")->follows.size());
}
void test_remote_relay_board() {
  Rig r; TEST_ASSERT_NOT_EQUAL(0, r.put("outputs", R"({"id":"r","name":"Far fan","type":"fan","node":"relay1","ch":1})").size());
  r.b.pressPairButton(); r.run(5); TEST_ASSERT_EQUAL(0, r.c->wireless->nodes.size());   // not while pairing is closed
  r.c->wireless->pair(60); r.run(5); TEST_ASSERT_EQUAL(1, r.c->wireless->nodes.size()); TEST_ASSERT_EQUAL(4, r.c->wireless->nodes[0].channels); TEST_ASSERT_EQUAL(0, r.c->wireless->pairingLeft());
  r.ok("outputs", R"({"id":"r","name":"Far fan","type":"fan","node":"relay1","ch":1})"); r.run(12); r.c->setMode("r", "on", 0, 1, "me"); r.run(3);
  TEST_ASSERT_EQUAL_FLOAT(1, r.b.relayBoard->levels()[1]); TEST_ASSERT_FALSE(r.alerted("node_r"));
  r.b.relayDown = true; r.run(58); TEST_ASSERT_EQUAL_FLOAT(1, r.b.relayBoard->levels()[1]); r.run(40);
  TEST_ASSERT_TRUE(r.alerted("node_r")); TEST_ASSERT_EQUAL_FLOAT(0, r.b.relayBoard->levels()[1]);   // contact lost: it switched itself off
  r.b.relayDown = false; r.run(20); TEST_ASSERT_FALSE(r.alerted("node_r")); TEST_ASSERT_EQUAL_FLOAT(1, r.b.relayBoard->levels()[1]);
  r.boot(); r.run(20); TEST_ASSERT_EQUAL(1, r.c->wireless->nodes.size()); TEST_ASSERT_FALSE(r.alerted("node_r")); TEST_ASSERT_EQUAL_FLOAT(0, r.b.relayBoard->levels()[1]);
}
void test_relay_board_inputs() {   // a float switch at a relay board in another room is a sensor like any other
  Rig r; r.run(3); r.c->wireless->pair(60); r.b.pressPairButton(); r.run(15); TEST_ASSERT_EQUAL(1, r.c->wireless->nodes.size());
  r.b.relayBoard->input(0, false); r.b.relayBoard->input(1, false); r.run(12); TEST_ASSERT_EQUAL(0, r.c->found.size());   // open and unused: not worth showing
  r.b.relayBoard->input(1, true); r.run(2); TEST_ASSERT_EQUAL(1, r.c->found.size()); TEST_ASSERT_EQUAL_STRING("RELAY1-IN2", r.c->found[0].conn.dev.c_str()); TEST_ASSERT_EQUAL(2, r.c->found[0].drivers.size());
  r.ok("sensors", R"({"id":"tank","driver":"relay_float","conn":{"dev":"relay1-in2"}})"); r.run(6);
  auto empty = [&] { return r.c->sensor("tank")->vals["empty"].v; };
  TEST_ASSERT_EQUAL_FLOAT(0, empty()); r.b.relayBoard->input(1, false); r.run(2); TEST_ASSERT_EQUAL_FLOAT(1, empty());
  r.b.relayDown = true; r.run(90); TEST_ASSERT_GREATER_THAN(60000, r.b.now - r.c->sensor("tank")->vals["empty"].ms); TEST_ASSERT_EQUAL(60, r.c->sensor("tank")->stale());
}
void test_relay_protocol_rejects_replay() {
  float lv = 0; std::vector<Bytes> sent; RelayNode n(1, 42, {[&](const Mac&, const Bytes& f) { sent.push_back(f); }, [&](int, float l) { lv = l; }, [](const std::string&, const Bytes&) {}});
  n.gateway = "AA"; n.key = Bytes(16, 7);
  auto cmd = [&](uint32_t nonce, uint8_t ctr, uint8_t l, Bytes key) { return relay::seal(relay::Command, {(uint8_t)nonce, 0, 0, 0, ctr, 0, 0, 0, 60, 0, 1, l}, key); };
  auto on = cmd(42, 1, 255, n.key);
  n.received("AA", cmd(42, 1, 255, Bytes(16, 8)), 1000); TEST_ASSERT_EQUAL_FLOAT(0, lv);   // wrong key
  n.received("AA", cmd(41, 1, 255, n.key), 1000); TEST_ASSERT_EQUAL_FLOAT(0, lv);          // from before its restart
  n.received("AA", on, 1000); TEST_ASSERT_EQUAL_FLOAT(1, lv); n.received("AA", cmd(42, 2, 0, n.key), 1100); TEST_ASSERT_EQUAL_FLOAT(0, lv);
  n.received("AA", on, 1200); TEST_ASSERT_EQUAL_FLOAT(0, lv);                              // recorded and sent again
  auto bad = cmd(42, 3, 255, n.key); bad[14] ^= 1; n.received("AA", bad, 1300); TEST_ASSERT_EQUAL_FLOAT(0, lv);
}
void test_wifi_relays() {
  Rig r; JsonDocument d; std::string id; deserializeJson(d, R"({"name":"Plug","kind":"shelly2","host":"192.168.1.40"})");
  TEST_ASSERT_EQUAL_STRING("", r.c->wireless->saveNode(d.as<JsonObjectConst>(), id).c_str());
  r.ok("outputs", R"({"id":"r","name":"Heater plug","type":"heater","node":"relay1","ch":0})"); r.run(12); r.b.http.clear(); r.c->setMode("r", "on", 0, 1, "me"); r.run(2);
  TEST_ASSERT_EQUAL_STRING("http://192.168.1.40/rpc/Switch.Set?id=0&on=true&toggle_after=60", r.b.http.at(0).second.c_str());
  r.c->wireless->httpDone("relay1", true, ""); r.run(20); TEST_ASSERT_FALSE(r.alerted("node_r")); TEST_ASSERT_GREATER_THAN(1, r.b.http.size()); r.run(60); TEST_ASSERT_TRUE(r.alerted("node_r"));
  deserializeJson(d, R"({"name":"X","kind":"shelly1","host":"a/b?c"})"); id = ""; TEST_ASSERT_NOT_EQUAL(0, r.c->wireless->saveNode(d.as<JsonObjectConst>(), id).size());
}
void test_input_modes() {
  Rig r; float v;
  r.ok("drivers", R"J({"id":"depth","bus":"analog","input":"4-20ma","values":[{"id":"m","expr":"map(x,4,20,0,5)","min":0,"max":5}]})J");
  r.b.fixedMv = 1800; r.ok("sensors", R"({"id":"d","driver":"depth","conn":{"port":0}})"); r.run(70);
  TEST_ASSERT_TRUE(r.c->sensorValue("d.m", v)); TEST_ASSERT_FLOAT_WITHIN(0.01, 2.5, v);              // 12 mA is the middle
  r.b.fixedMv = 5; r.run(400); TEST_ASSERT_FALSE(r.c->sensorValue("d.m", v)); TEST_ASSERT_TRUE(r.c->sensor("d")->error.find("No current") == 0);
  r.b.fixedMv = 2325.6f; r.ok("sensors", R"({"id":"u","driver":"any_0_10v","conn":{"port":1}})"); r.run(70);
  TEST_ASSERT_TRUE(r.c->sensorValue("u.value", v)); TEST_ASSERT_FLOAT_WITHIN(0.1, 100, v);
  r.ok("drivers", R"({"id":"volt","bus":"analog","values":[{"id":"mv"}]})");
  r.ok("sensors", R"({"id":"w","driver":"volt","conn":{"port":2,"input":"0-10v"}})"); r.run(70);       // any analog type can use the other jumper setting
  TEST_ASSERT_TRUE(r.c->sensorValue("w.mv", v)); TEST_ASSERT_FLOAT_WITHIN(1, 10000, v);
  r.boot(); TEST_ASSERT_EQUAL_STRING("0-10v", r.c->sensor("w")->conn.input.c_str());
  TEST_ASSERT_TRUE(r.put("sensors", R"({"driver":"volt","conn":{"port":3,"input":"24v"}})").size());
  r.b.modes = false; TEST_ASSERT_TRUE(r.put("sensors", R"({"driver":"depth","conn":{"port":3}})").size());
}
void test_lorawan() {
  // Published examples: AES decryption, message signature and payload, join answer
  uint8_t k[16], b[16] = {0x69,0xc4,0xe0,0xd8,0x6a,0x7b,0x04,0x30,0xd8,0xcd,0xb7,0x80,0x70,0xb4,0xc5,0x5a}; for (int i = 0; i < 16; i++) k[i] = i;
  Aes128(k).decrypt(b); for (int i = 0; i < 16; i++) TEST_ASSERT_EQUAL_HEX8(i * 17, b[i]);
  Bytes m, nwk, app; unhex("40F17DBE4900020001954378762B11FF0D", m); unhex("44024241ed4ce9a68c6a8bc055233fd3", nwk); unhex("ec925802ae430ca77fd3dd73cb2cc588", app);
  uint8_t c[4]; lora::mic(nwk, false, 0x49BE7DF1, 2, m.data(), m.size() - 4, c); TEST_ASSERT_EQUAL_HEX8_ARRAY(&m[m.size() - 4], c, 4);
  lora::crypt(app, false, 0x49BE7DF1, 2, &m[9], 4); TEST_ASSERT_EQUAL_MEMORY("test", &m[9], 4);

  Rig r; auto& w = *r.c->wireless; w.loraRadio.ok = true;
  r.run(60); TEST_ASSERT_EQUAL_STRING(VirtualBoard::LORA_EUI, w.lora.lastUnknown.c_str());
  TEST_ASSERT_EQUAL_STRING("", w.lora.add("a8:40:41:00:01:81:c0:de", "", VirtualBoard::LORA_KEY, "Far bed").c_str());
  r.ok("sensors", R"({"id":"far","driver":"dragino_lse01","conn":{"dev":"a84041000181c0de"}})");
  r.run(60); TEST_ASSERT_TRUE(w.lora.devices[0].joined);
  float v; TEST_ASSERT_TRUE(r.c->sensorValue("far.moisture", v)); TEST_ASSERT_FLOAT_WITHIN(1.5, r.b.room.soil[1], v);
  uint32_t up = w.lora.devices[0].fcntUp; r.run(3600); TEST_ASSERT_GREATER_THAN(up + 4, w.lora.devices[0].fcntUp);
  r.boot(); r.run(1300); TEST_ASSERT_TRUE(r.c->sensorValue("far.moisture", v));   // the session survives a restart

  // Confirmed message: answered, repeated ones answered but not counted twice, old ones refused
  LoraServer s(r.b); int got = 0; s.onData = [&](const LoraDevice&, const Bytes&, int, const LoraRx&) { got++; };
  LoraDevice d; d.devEui = "X"; d.appKey = d.nwkSKey = d.appSKey = Bytes(16, 1); d.devAddr = 5; d.joined = true; s.devices.push_back(d);
  auto msg = [&](uint32_t f, uint8_t type) { LoraRx x; x.data = {type, 5, 0, 0, 0, 0, (uint8_t)f, (uint8_t)(f >> 8), 2, 9}; uint8_t q[4]; lora::mic(d.nwkSKey, false, 5, f, x.data.data(), x.data.size(), q); x.data.insert(x.data.end(), q, q + 4); return x; };
  LoraTx t; TEST_ASSERT_TRUE(s.received(msg(3, 0x80), t)); TEST_ASSERT_EQUAL(12, t.data.size()); TEST_ASSERT_EQUAL_HEX8(0x20, t.data[5]); TEST_ASSERT_EQUAL(1000000, t.tmst);
  TEST_ASSERT_TRUE(s.received(msg(3, 0x80), t)); TEST_ASSERT_EQUAL(1, got); TEST_ASSERT_EQUAL(1, t.data[6]);
  s.received(msg(2, 0x40), t); TEST_ASSERT_EQUAL(1, got); s.received(msg(60000 % 16000, 0x40), t); TEST_ASSERT_EQUAL(2, got);
  auto x = msg(12001, 0x40); x.data[9] ^= 1; s.received(x, t); TEST_ASSERT_EQUAL(2, got);
}

// ------------------------------------------------------------ time and dosing
void test_light_colours() {
  Rig r; r.basics(); r.c->remove("outputs", "light");
  TEST_ASSERT_TRUE(r.put("outputs", R"({"id":"x","name":"X","type":"light","ch":6})").size());                                     // a 0-10 V output cannot switch
  TEST_ASSERT_TRUE(r.put("outputs", R"({"id":"x","name":"X","type":"light","ch":0,"lamps":[{"colour":"red","ch":4}]})").size());   // a relay cannot dim
  TEST_ASSERT_TRUE(r.put("outputs", R"({"id":"x","name":"X","type":"light","ch":0,"lamps":[{"colour":"red","ch":1}]})").size());   // the fan is there
  r.ok("outputs", R"({"id":"light","name":"Light","type":"light","ch":0,"areas":["a"],"lamps":[{"colour":"white","ch":6},{"colour":"red","ch":7,"most":0.8},{"colour":"farred","ch":8}]})");
  TEST_ASSERT_TRUE(r.put("outputs", R"({"id":"y","name":"Y","type":"light","ch":0,"lamps":[{"colour":"red","ch":7}]})").size());
  r.c->setStage("a", "cannabis_photo", "veg", 0); r.run(12); r.c->setMode("light", "on", 0, 0.5, "me"); r.run(3);
  TEST_ASSERT_EQUAL_FLOAT(1, r.b.level[0]);   // the switch is fully on
  TEST_ASSERT_FLOAT_WITHIN(0.001, 0.5, r.b.level[6]); TEST_ASSERT_FLOAT_WITHIN(0.001, 0.5 * 0.6 * 0.8, r.b.level[7]); TEST_ASSERT_FLOAT_WITHIN(0.001, 0.05, r.b.level[8]);
  r.c->setStage("a", "cannabis_photo", "flower_early", 0); r.run(3); TEST_ASSERT_FLOAT_WITHIN(0.001, 0.2, r.b.level[8]);
  r.ok("outputs", R"({"id":"light","mix":"own","own":{"red":1}})"); r.run(3); TEST_ASSERT_EQUAL_FLOAT(0, r.b.level[6]); TEST_ASSERT_FLOAT_WITHIN(0.001, 0.4, r.b.level[7]);
  r.boot(); TEST_ASSERT_EQUAL(3, r.c->output("light")->lamps.size()); TEST_ASSERT_EQUAL_STRING("own", r.c->output("light")->mix.c_str());
  r.run(12); r.c->setMode("light", "off", 0, 1, "me"); r.run(3); TEST_ASSERT_EQUAL_FLOAT(0, r.b.level[7]); TEST_ASSERT_EQUAL_FLOAT(0, r.b.level[0]);
}
void test_light_fades_and_heat() {
  Rig r; r.basics(); r.c->remove("outputs", "light"); r.ok("outputs", R"({"id":"light","name":"Light","type":"light","ch":0,"areas":["a"],"mix":"full","lamps":[{"colour":"white","ch":0}]})");
  r.ok("rules", R"({"id":"l","type":"light","area":"a","output":"light","start":"08:10","hours":2,"fadeM":30,"level":0.8})");
  TEST_ASSERT_TRUE(r.put("rules", R"({"id":"m","type":"light","area":"a","output":"light","start":"08:10","hours":2,"fadeM":300})").size());
  r.run(60); TEST_ASSERT_FALSE(r.on("light"));
  r.run(24 * 60); TEST_ASSERT_FLOAT_WITHIN(0.02, 0.4, r.b.level[0]);      // 08:25, half way up
  r.run(30 * 60); TEST_ASSERT_FLOAT_WITHIN(0.001, 0.8, r.b.level[0]);
  r.b.room.air = 38; r.run(90); TEST_ASSERT_TRUE(r.on("light")); TEST_ASSERT_TRUE(r.b.level[0] < 0.45f && r.b.level[0] > 0.2f); TEST_ASSERT_TRUE(r.c->output("light")->reason.find("hot") != std::string::npos);
  r.b.room.air = 24; r.run(300); TEST_ASSERT_FLOAT_WITHIN(0.001, 0.8, r.b.level[0]);
  r.run(54 * 60 + 30); TEST_ASSERT_TRUE(r.b.level[0] < 0.45f && r.b.level[0] > 0.2f);                // 09:55:30, going down
  r.run(20 * 60); TEST_ASSERT_FALSE(r.on("light"));
}
void test_light_cycle() {
  Rig r; r.basics(); r.ok("rules", R"({"id":"l","type":"light","area":"a","output":"light","start":"06:00","hours":12})");
  r.run(15); TEST_ASSERT_TRUE(r.on("light"));
  r.run(10 * 3600 + 60, 10000); TEST_ASSERT_FALSE(r.on("light"));   // 18:01
  r.run(12 * 3600, 10000); TEST_ASSERT_TRUE(r.on("light"));
  r.b.clock = 0; r.boot(); r.run(200); TEST_ASSERT_FALSE(r.on("light")); TEST_ASSERT_TRUE(r.alerted("clock"));
}
void test_timed_watering() {
  Rig r; r.basics(); r.ok("rules", R"({"id":"t","type":"times","output":"pump","times":["08:10","20:00"],"runS":120})");
  r.run(9 * 60 + 55); TEST_ASSERT_FALSE(r.on("pump")); r.run(10); TEST_ASSERT_TRUE(r.on("pump")); r.run(120); TEST_ASSERT_FALSE(r.on("pump"));
  TEST_ASSERT_TRUE(r.put("rules", R"({"type":"times","output":"pump","times":["25:00"],"runS":10})").size());
  TEST_ASSERT_TRUE(r.put("rules", R"({"type":"times","output":"pump","times":["08:00"],"runS":900})").size());
}
void test_dosing() {
  Rig r; r.basics(); r.b.room.ph = 7; r.ok("sensors", R"({"id":"ph","driver":"ezo_ph","area":"a","conn":{"port":2,"addr":99}})");
  TEST_ASSERT_TRUE(r.put("rules", R"({"area":"a","output":"acid","quantity":"ph","below":false,"on":6.3,"off":6})").size());  // a doser may not free-run
  r.ok("rules", R"({"id":"d","type":"dose","area":"a","output":"acid","quantity":"ph","below":false,"on":6.3,"runS":5,"everyS":600,"maxPerDay":3})");
  r.run(20); int starts = 0; bool was = false; double onS = 0;
  auto go = [&](int s) { for (int i = 0; i < s; i++) { r.run(1); bool o = r.on("acid"); starts += o && !was; onS += o; was = o; } };
  starts = r.on("acid") || r.c->rule("d")->dosesToday; was = r.on("acid"); onS = 0;
  go(400); TEST_ASSERT_EQUAL(1, starts);
  r.boot(); r.run(300); TEST_ASSERT_FALSE(r.on("acid")); TEST_ASSERT_EQUAL(1, r.c->rule("d")->dosesToday);   // a restart must not dose again
  was = false; go(3600); TEST_ASSERT_EQUAL(3, starts); TEST_ASSERT_TRUE(r.alerted("dose_d")); TEST_ASSERT_TRUE(onS <= 13);
}
void test_crop_targets_and_stages() {
  Rig r; r.basics(); TEST_ASSERT_EQUAL_STRING("", r.c->setStage("a", "cannabis_photo", "veg", 0).c_str());
  r.ok("rules", R"({"id":"f","area":"a","output":"fan","quantity":"humidity","below":false,"useTarget":true})");
  r.ok("rules", R"({"id":"l","type":"light","area":"a","output":"light","start":"06:00","useTarget":true})");
  r.b.room.rh = 70; r.run(30); TEST_ASSERT_FALSE(r.on("fan"));          // veg allows 75 %
  r.c->setStage("a", "cannabis_photo", "flower_late", 0); r.run(5); TEST_ASSERT_TRUE(r.on("fan"));  // late flower only 55 %
  r.c->setStage("a", "cannabis_photo", "veg", 28); r.run(5);
  TEST_ASSERT_EQUAL_STRING("flower_early", r.c->area("a")->stage.c_str()); TEST_ASSERT_TRUE(r.alerted("stage_a"));
}

// ------------------------------------------------------------ setup, backup, web
void test_scan_and_auto_setup() {
  Rig r; r.ok("areas", R"({"id":"a","name":"Tent"})"); r.c->settings.autoSetup = true; r.c->requestScan(); r.c->runScan();
  int sht = 0, scd = 0, ph = 0, ds = 0; for (auto& s : r.c->sensors) { sht += s.driver == "sht3x"; scd += s.driver == "scd4x"; ph += s.driver == "ezo_ph"; ds += s.driver == "ds18b20"; }
  TEST_ASSERT_EQUAL(1, sht); TEST_ASSERT_EQUAL(1, scd); TEST_ASSERT_EQUAL(1, ph); TEST_ASSERT_EQUAL(1, ds);
  bool npk = false, par = false; for (auto& f : r.c->found) if (f.bus == Bus::Modbus) { for (auto& d : f.drivers) { npk |= d == "soil7in1" && f.conn.addr == 1; par |= d == "par_485" && f.conn.addr == 2; } }
  TEST_ASSERT_TRUE(npk); TEST_ASSERT_TRUE(par);
  size_t n = r.c->sensors.size(); r.c->runScan(); TEST_ASSERT_EQUAL(n, r.c->sensors.size());
}
void test_wireless_discovery() {
  Rig r; r.ok("areas", R"({"id":"a","name":"Tent"})"); Bytes b; unhex("0175640367100104686E", b);
  TEST_ASSERT_FALSE(r.c->ingest(Bus::LoRaWAN, "24e124136b502217", b, {})); TEST_ASSERT_EQUAL(1, r.c->found.size());
  r.ok("sensors", R"({"id":"w","driver":"milesight_em300th","area":"a","conn":{"dev":"24E124136B502217"}})");
  TEST_ASSERT_TRUE(r.c->ingest(Bus::LoRaWAN, "24e124136b502217", b, {})); float v; TEST_ASSERT_TRUE(r.c->measure(*r.c->area("a"), "air_temp", v)); TEST_ASSERT_FLOAT_WITHIN(0.01, 27.2, v);
}
void test_backup_round_trip() {
  Rig r; r.basics(); r.ok("rules", R"({"id":"w","area":"a","output":"pump","quantity":"soil_moisture","below":true,"on":35,"off":45,"days":[1,2]})");
  JsonDocument b; r.c->backup(b.to<JsonObject>()); std::string s1; serializeJson(b, s1);
  TEST_ASSERT_TRUE(s1.find("hash") == std::string::npos);
  Rig q; TEST_ASSERT_EQUAL_STRING("", q.c->applyBackup(b.as<JsonObjectConst>()).c_str()); q.c->hal.setEpoch(b["created"]);
  JsonDocument b2; q.c->backup(b2.to<JsonObject>()); std::string s2; serializeJson(b2, s2); TEST_ASSERT_EQUAL_STRING(s1.c_str(), s2.c_str());
  b["rules"][0]["output"] = "nope"; TEST_ASSERT_TRUE(q.c->applyBackup(b.as<JsonObjectConst>()).size()); TEST_ASSERT_EQUAL(1, q.c->rules.size());
  Rig z; z.b.files = r.b.files; z.boot(); TEST_ASSERT_EQUAL(6, z.c->outputs.size()); TEST_ASSERT_EQUAL(0x06, z.c->rule("w")->days);
}
void test_history() {
  Rig r(true); r.basics(); r.run(2 * 86400, 10000);
  auto p = r.c->history->query("a.air_temp", r.b.epoch() - 86400, r.b.epoch(), 300); TEST_ASSERT_TRUE(p.size() > 250); TEST_ASSERT_TRUE(p.size() <= 300);
  auto h = r.c->history->query("a.air_temp", r.b.epoch() - 5 * 86400, r.b.epoch(), 300); TEST_ASSERT_TRUE(h.size() > 40);
}
void test_api_access() {
  Rig r; TEST_ASSERT_EQUAL(401, r.call("GET", "state").code);
  TEST_ASSERT_EQUAL(400, r.call("POST", "setup", R"({"user":"admin","password":"short"})").code);
  auto s = r.call("POST", "setup", R"({"user":"admin","password":"longenough"})"); TEST_ASSERT_EQUAL(200, s.code); JsonDocument d; deserializeJson(d, s.body);
  TEST_ASSERT_EQUAL(401, r.call("POST", "setup", R"({"user":"evil","password":"longenough"})").code);
  TEST_ASSERT_EQUAL(401, r.call("GET", "state").code); r.token = d["token"].as<std::string>(); TEST_ASSERT_EQUAL(200, r.call("GET", "state").code);
  TEST_ASSERT_EQUAL(200, r.call("POST", "users", R"({"name":"eye","password":"lookonly1","role":"viewer"})").code);
  std::string admin = r.token; r.token.clear(); deserializeJson(d, r.call("POST", "login", R"({"user":"eye","password":"lookonly1"})").body); r.token = d["token"].as<std::string>();
  TEST_ASSERT_EQUAL(200, r.call("GET", "state").code); TEST_ASSERT_EQUAL(403, r.call("POST", "areas", R"({"name":"X"})").code); TEST_ASSERT_EQUAL(403, r.call("GET", "backup").code); TEST_ASSERT_EQUAL(403, r.call("GET", "users").code);
  r.token = admin; TEST_ASSERT_EQUAL(200, r.call("POST", "areas", R"({"name":"X"})").code); TEST_ASSERT_EQUAL(400, r.call("POST", "areas", "{oops").code);
  for (int i = 0; i < 5; i++) TEST_ASSERT_EQUAL(401, r.call("POST", "login", R"({"user":"admin","password":"wrong"})").code);
  TEST_ASSERT_EQUAL(429, r.call("POST", "login", R"({"user":"admin","password":"longenough"})").code);
  TEST_ASSERT_EQUAL(401, r.call("POST", "push/dev1", R"({"temperature":20})").code);
  TEST_ASSERT_EQUAL(200, r.call("POST", "push/dev1", R"({"temperature":20})", {{"key", r.c->settings.pushKey}}).code); TEST_ASSERT_EQUAL(1, r.c->found.size());
  auto t = r.call("POST", "try", R"({"driver":"par_485","conn":{"port":1,"addr":2}})"); TEST_ASSERT_TRUE(t.body.find("\"ok\":true") != std::string::npos);
}
void test_two_simulated_weeks() {  // whole system: the plants must stay in range with no false alarms
  Rig r(true); r.basics(); r.b.room.ph = 6.1;
  r.c->setStage("a", "cannabis_photo", "veg", 0);
  r.ok("rules", R"({"id":"l","type":"light","area":"a","output":"light","start":"06:00","useTarget":true})");
  r.ok("rules", R"({"id":"f","area":"a","output":"fan","quantity":"air_temp","below":false,"useTarget":true})");
  r.ok("rules", R"({"id":"h","area":"a","output":"heat","quantity":"air_temp","below":true,"useTarget":true})");
  r.ok("rules", R"({"id":"w","area":"a","output":"pump","quantity":"soil_moisture","below":true,"useTarget":true})");
  r.ok("rules", R"({"id":"wb","area":"b","output":"pumpb","quantity":"soil_moisture","below":true,"on":35,"off":50})");
  float lo = 99, hi = 0, tlo = 99, thi = 0; r.run(6 * 3600, 5000);
  for (int i = 0; i < 14 * 24; i++) { r.run(3600, 5000); lo = std::min<float>(lo, r.b.room.soil[0]); hi = std::max<float>(hi, r.b.room.soil[0]); tlo = std::min<float>(tlo, r.b.room.air); thi = std::max<float>(thi, r.b.room.air); }
  char m[120]; snprintf(m, sizeof m, "soil %.1f-%.1f, air %.1f-%.1f", lo, hi, tlo, thi); TEST_MESSAGE(m);
  TEST_ASSERT_TRUE_MESSAGE(lo > 38 && hi < 60, m); TEST_ASSERT_TRUE_MESSAGE(tlo > 17 && thi < 31, m);
  for (auto& a : r.c->alerts) TEST_ASSERT_TRUE_MESSAGE(a.severity != "critical", a.text.c_str());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_expr); RUN_TEST(test_crypto); RUN_TEST(test_builtin_drivers_parse); RUN_TEST(test_bme280_datasheet_example); RUN_TEST(test_wireless_payloads);
  RUN_TEST(test_bad_drivers_are_refused); RUN_TEST(test_custom_driver_end_to_end); RUN_TEST(test_areas_are_separate); RUN_TEST(test_vpd); RUN_TEST(test_two_point_calibration);
  RUN_TEST(test_connection_conflicts); RUN_TEST(test_off_at_boot_and_settle); RUN_TEST(test_dead_sensor_switches_off); RUN_TEST(test_never_seen_sensor_keeps_off); RUN_TEST(test_hysteresis);
  RUN_TEST(test_longest_run_locks); RUN_TEST(test_overcurrent); RUN_TEST(test_leak_and_tank); RUN_TEST(test_heat_cutout); RUN_TEST(test_manual_expires); RUN_TEST(test_crash_loop_pauses_automation);
  RUN_TEST(test_condition_does_not_flicker); RUN_TEST(test_interlock_and_stagger); RUN_TEST(test_shared_pump_follows_valves); RUN_TEST(test_remote_relay_board); RUN_TEST(test_relay_board_inputs); RUN_TEST(test_relay_protocol_rejects_replay); RUN_TEST(test_wifi_relays); RUN_TEST(test_input_modes); RUN_TEST(test_lorawan); RUN_TEST(test_light_cycle); RUN_TEST(test_light_colours); RUN_TEST(test_light_fades_and_heat); RUN_TEST(test_timed_watering); RUN_TEST(test_dosing);
  RUN_TEST(test_crop_targets_and_stages); RUN_TEST(test_scan_and_auto_setup); RUN_TEST(test_wireless_discovery); RUN_TEST(test_backup_round_trip); RUN_TEST(test_history); RUN_TEST(test_api_access); RUN_TEST(test_two_simulated_weeks);
  return UNITY_END();
}
