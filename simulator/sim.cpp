// The real control core and web API on a pretend board, compiled for the browser.
#include <memory>
#include "ng_api.h"
#include "ng_history.h"
#include "ng_wireless.h"
#include "virtual_board.h"
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#else
#define EMSCRIPTEN_KEEPALIVE
#endif

using namespace ng;
static std::unique_ptr<ngsim::VirtualBoard> board;
static std::unique_ptr<Controller> ctl;
static std::unique_ptr<Api> api;

static void boot() {
  api.reset(); ctl.reset(new Controller(*board)); ctl->begin();
  ctl->wireless->loraRadio.ok = true; ctl->wireless->ble.ok = true;
  api.reset(new Api(*ctl));
  api->systemInfo = [](JsonObject o) {
    o["simulator"] = true; o["version"] = "simulator"; o["board"] = "Pretend NeuroGrow v18";
    auto w = o["wifi"].to<JsonObject>(); w["ssid"] = "Simulated"; w["rssi"] = -52; w["ip"] = "192.168.1.50";
  };
  api->platform = [](const Request& q, const std::string&, Response& r) {
    if (q.path == "wifi/scan") { r.body = R"({"running":false,"networks":[{"ssid":"Farm","rssi":-48},{"ssid":"Guest","rssi":-71,"open":true}]})"; return true; }
    if (q.path == "wifi") { r.body = "{\"ok\":true}"; return true; }
    return false;
  };
}
static void ble() {   // a Xiaomi thermometer with ATC firmware, heard now and then
  static uint64_t next = 0; if (board->now < next && next - board->now < 100000) return;
  next = board->now + 15000;
  auto& m = board->room; int t = std::lround((m.air + 0.6) * 10), h = std::lround(m.rh);
  Bytes p{0xA4, 0xC1, 0x38, 0x5B, 0x0E, 0xDF, (uint8_t)(t >> 8), (uint8_t)t, (uint8_t)h, 87, 0x0B, 0x9A, (uint8_t)(board->now / 15000)};
  Controller::RadioMeta meta; meta.name = "ATC_5B0EDF"; meta.rssi = -66; meta.service = "181A";
  ctl->ingest(Bus::Ble, "A4C1385B0EDF", p, meta);
}

extern "C" {
EMSCRIPTEN_KEEPALIVE void sim_start(double epoch) { board.reset(new ngsim::VirtualBoard()); board->clock = epoch; boot(); }
EMSCRIPTEN_KEEPALIVE void sim_step(int seconds) {
  while (seconds-- > 0) {
    board->advance(1000);
    if (board->restarted) { board->restarted = false; boot(); }
    if (ctl->scanWanted()) ctl->runScan();
    while (ctl->pollSensors()) {}
    ble(); board->pump(*ctl->wireless); ctl->tick();
    for (auto& h : board->http) ctl->wireless->httpDone(h.first, true, "");
    board->http.clear();
  }
}
EMSCRIPTEN_KEEPALIVE const char* sim_call(const char* method, const char* path, const char* body, const char* token) {
  static std::string out;
  Request q; q.method = method; q.token = token; q.body = body; q.ip = "you"; q.path = "/api/v1/" + std::string(path);
  size_t s = q.path.find('?');
  if (s != std::string::npos) {
    std::string a = q.path.substr(s + 1); q.path.resize(s);
    auto dec = [](const std::string& v) { std::string o; for (size_t i = 0; i < v.size(); i++) if (v[i] == '%' && i + 2 < v.size()) { o += (char)strtol(v.substr(i + 1, 2).c_str(), nullptr, 16); i += 2; } else o += v[i]; return o; };
    for (size_t i = 0; i < a.size();) { size_t e = a.find('&', i); if (e == std::string::npos) e = a.size(); std::string p = a.substr(i, e - i); size_t k = p.find('='); if (k != std::string::npos) q.query[p.substr(0, k)] = dec(p.substr(k + 1)); i = e + 1; }
  }
  { std::string p; for (size_t i = 0; i < q.path.size(); i++) if (q.path[i] == '%' && i + 2 < q.path.size()) { p += (char)strtol(q.path.substr(i + 1, 2).c_str(), nullptr, 16); i += 2; } else p += q.path[i]; q.path = p; }
  Response r = api->handle(q);
  out = std::to_string(r.code) + "\n" + r.body;
  return out.c_str();
}
EMSCRIPTEN_KEEPALIVE void sim_set(const char* what, int on) {
  std::string w = what;
  if (w == "leak") board->leak = on; else if (w == "tank") { board->tankEmpty = on; if (!on) board->room.tank = 100; }
  else if (w == "pump") board->pumpBlocked = on; else if (w == "short") board->shortCircuit = on; else if (w == "relay") board->relayDown = on;
  else if (w == "relaybutton") board->pressPairButton(); else if (w == "storage") board->storageFull = on;
  else if (w == "power") { for (auto& l : board->level) l = 0; board->restarted = true; }
  else if (w == "hot") board->room.air = 41;
  else if (on) board->dead.insert(w); else board->dead.erase(w);
}
EMSCRIPTEN_KEEPALIVE const char* sim_room() {
  static std::string out; auto& r = board->room; JsonDocument d;
  d["air"] = r.air; d["rh"] = r.rh; d["soil1"] = r.soil[0]; d["soil2"] = r.soil[1]; d["tank"] = r.tank; d["ph"] = r.ph; d["time"] = board->epoch();
  auto o = d["out"].to<JsonArray>(); for (float l : board->level) o.add(l);
  auto e = d["relay"].to<JsonArray>(); for (float l : board->relayBoard->levels()) e.add(l);
  out.clear(); serializeJson(d, out); return out.c_str();
}
}
