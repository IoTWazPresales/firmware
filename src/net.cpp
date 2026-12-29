#include "net.h"
#include <esp_image_format.h>
#include <ArduinoOTA.h>
#include <DNSServer.h>
#include <ESPmDNS.h>
#include <HTTPClient.h>
#include <LittleFS.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <esp_http_server.h>
#include <esp_ota_ops.h>
#include <esp_sntp.h>
#include <lwip/sockets.h>
#include "board_hal.h"

using namespace ng;
extern const uint8_t ca_start[] asm("_binary_x509_crt_bundle_start");
extern const uint8_t page_start[] asm("_binary_web_index_html_gz_start");
extern const uint8_t page_end[] asm("_binary_web_index_html_gz_end");

// Written into every firmware file, and looked for in every uploaded one
// (printed at the start as well: the linker drops what nobody uses)
extern const char fwTag[] = "NEUROGROW-FW|" FW_BOARD "|" FW_VERSION "|";

namespace net {
static Controller* ctl; static Api* api;
static httpd_handle_t server; static DNSServer dns;
static volatile bool scanWanted, updating;

// ------------------------------------------------------------------ Wi-Fi ---
static struct { std::string ssid, pass, host = "neurogrow", ip, gateway, mask, dns, dns2; } wifi;
static std::mutex wifiMx;
// Own setup network, internet time and updates over the network (/cfg/net.json)
static struct {
  int apMode = 1; std::string apSsid, apPass = "setup12345678", apIp = "192.168.4.1", apGateway = "192.168.4.1", apMask = "255.255.255.0"; int apChannel = 1, apClients = 4; bool apHidden = false;
  bool ntp = true; std::string ntpServer = "pool.ntp.org", tzLabel;
  bool ota = false; int otaPort = 3232; std::string otaPass;
} cfg;
static volatile uint32_t ntpAt; static volatile bool ntpChanged, apChanged, otaChanged; static bool otaOn;
static bool apOn, wasUp; static uint32_t lastTry, upSince; static std::string apName;
static volatile bool wifiChanged;

static void loadWifi() {
  std::string t; JsonDocument d;
  if (!hal.readFile("/cfg/wifi.json", t) || deserializeJson(d, t)) return;
  wifi.ssid = str(d["ssid"]); wifi.pass = str(d["password"]); wifi.host = str(d["host"], "neurogrow");
  wifi.ip = str(d["ip"]); wifi.gateway = str(d["gateway"]); wifi.mask = str(d["mask"], "255.255.255.0"); wifi.dns = str(d["dns"]); wifi.dns2 = str(d["dns2"]);
}
static bool address(const std::string& s) { IPAddress a; return a.fromString(s.c_str()); }
static void loadNet() {
  std::string t; JsonDocument d;
  if (!hal.readFile("/cfg/net.json", t) || deserializeJson(d, t)) return;
  cfg.apMode = d["apMode"] | 1; cfg.apSsid = str(d["apSsid"]); cfg.apPass = str(d["apPass"], cfg.apPass.c_str()); cfg.apChannel = d["apChannel"] | 1; cfg.apClients = d["apClients"] | 4; cfg.apHidden = d["apHidden"] | false;
  cfg.apIp = str(d["apIp"], "192.168.4.1"); cfg.apGateway = str(d["apGateway"], cfg.apIp.c_str()); cfg.apMask = str(d["apMask"], "255.255.255.0");
  cfg.ntp = d["ntp"] | true; cfg.ntpServer = str(d["ntpServer"], "pool.ntp.org"); cfg.tzLabel = str(d["tzLabel"]);
  cfg.ota = d["ota"] | false; cfg.otaPort = d["otaPort"] | 3232; cfg.otaPass = str(d["otaPass"]);
}
static bool saveNet() {
  JsonDocument d; d["apMode"] = cfg.apMode; d["apSsid"] = cfg.apSsid; d["apPass"] = cfg.apPass; d["apChannel"] = cfg.apChannel; d["apClients"] = cfg.apClients; d["apHidden"] = cfg.apHidden;
  d["apIp"] = cfg.apIp; d["apGateway"] = cfg.apGateway; d["apMask"] = cfg.apMask; d["ntp"] = cfg.ntp; d["ntpServer"] = cfg.ntpServer; d["tzLabel"] = cfg.tzLabel; d["ota"] = cfg.ota; d["otaPort"] = cfg.otaPort; d["otaPass"] = cfg.otaPass;
  std::string s; serializeJson(d, s); return hal.writeFile("/cfg/net.json", s);
}
static bool saveWifi() {
  JsonDocument d; d["ssid"] = wifi.ssid; d["password"] = wifi.pass; d["host"] = wifi.host;
  if (!wifi.ip.empty()) { d["ip"] = wifi.ip; d["gateway"] = wifi.gateway; d["mask"] = wifi.mask; d["dns"] = wifi.dns; d["dns2"] = wifi.dns2; }
  std::string s; serializeJson(d, s); return hal.writeFile("/cfg/wifi.json", s);
}
static void startAp() {
  if (apOn) return;
  WiFi.mode(WIFI_AP_STA);
  if (!cfg.apSsid.empty()) apName = cfg.apSsid;
  if (!WiFi.softAP(apName.c_str(), cfg.apPass.empty() ? nullptr : cfg.apPass.c_str(), cfg.apChannel, cfg.apHidden, cfg.apClients)) return;
  delay(150);
  IPAddress ip(192, 168, 4, 1), gw, mask(255, 255, 255, 0); ip.fromString(cfg.apIp.c_str()); gw = ip; gw.fromString(cfg.apGateway.c_str()); mask.fromString(cfg.apMask.c_str());
  WiFi.softAPConfig(ip, gw, mask);
  dns.setErrorReplyCode(DNSReplyCode::NoError); dns.start(53, "*", ip);   // makes phones open the page by themselves
  apOn = true; Serial.printf("Setup network %s, open http://%s\n", apName.c_str(), ip.toString().c_str());
}
static void stopAp() { if (!apOn) return; dns.stop(); WiFi.softAPdisconnect(true); WiFi.mode(WIFI_STA); apOn = false; }
static void startNtp() {
  if (sntp_enabled()) sntp_stop();
  if (!cfg.ntp) return;
  static char server[64]; strlcpy(server, cfg.ntpServer.c_str(), sizeof server);   // the client keeps the pointer
  sntp_setoperatingmode(SNTP_OPMODE_POLL); sntp_setservername(0, server); sntp_setservername(1, (char*)"time.google.com");
  sntp_set_time_sync_notification_cb([](timeval*) { hal.clockWasSet(); ntpAt = millis() | 1; }); sntp_init();
}
// Updates from PlatformIO or the Arduino IDE. Off until somebody sets a password for it
static bool ownImage(const esp_partition_t* p) {   // the same check as for an upload from the web page
  const std::string want = std::string("NEUROGROW-FW|") + BOARD.id + "|"; std::vector<char> b(4096 + 64); size_t keep = 0;
  for (size_t at = 0; p && at < p->size; at += 4096) { if (esp_partition_read(p, at, &b[keep], 4096) != ESP_OK) return false; auto e = b.begin() + keep + 4096; if (std::search(b.begin(), e, want.begin(), want.end()) != e) return true; std::copy(e - 63, e, b.begin()); keep = 63; if (at % 65536 == 0) delay(1); }
  return false;
}
static void startOta() {
  if (otaOn) { ArduinoOTA.end(); otaOn = false; }
  if (!cfg.ota || cfg.otaPass.size() < 8) return;
  ArduinoOTA.setPort(cfg.otaPort); ArduinoOTA.setPassword(cfg.otaPass.c_str()); ArduinoOTA.setHostname(wifi.host.c_str()); ArduinoOTA.setMdnsEnabled(false); ArduinoOTA.setRebootOnSuccess(false);
  ArduinoOTA.onEnd([] { if (ownImage(esp_ota_get_boot_partition())) hal.restart(); else { esp_ota_set_boot_partition(esp_ota_get_running_partition()); Serial.println("Update refused: not firmware for this board"); } });
  ArduinoOTA.begin(); otaOn = true;
}
void loop() {
  if (apOn) dns.processNextRequest();
  if (otaOn) ArduinoOTA.handle();
  static uint32_t last; uint32_t now = millis();
  if (scanWanted) { scanWanted = false; WiFi.scanNetworks(true); lastTry = now; return; }
  if (now - last < 1000 && !wifiChanged) return;
  last = now;
  if (WiFi.scanComplete() == WIFI_SCAN_RUNNING) return;
  std::lock_guard<std::mutex> g(wifiMx);
  if (ntpChanged) { ntpChanged = false; if (WiFi.isConnected()) startNtp(); }
  if (apChanged) { apChanged = false; stopAp(); if (cfg.apMode == 0) startAp(); }
  if (otaChanged) { otaChanged = false; if (WiFi.isConnected()) startOta(); }
  if (wifiChanged) { wifiChanged = false; WiFi.disconnect(false); wasUp = false; lastTry = 0; }
  if (WiFi.isConnected()) {
    if (!wasUp) {
      wasUp = true; upSince = now; Serial.printf("Wi-Fi connected, http://%s\n", WiFi.localIP().toString().c_str());
      MDNS.end(); if (MDNS.begin(wifi.host.c_str())) MDNS.addService("http", "tcp", 80);
      startNtp(); startOta();
    }
    if (cfg.apMode == 0) startAp();
    else if (apOn && now - upSince > 120000) stopAp();   // long enough to read the new address
    return;
  }
  if (wasUp) { wasUp = false; lastTry = 0; Serial.println("Wi-Fi lost"); }
  if (wifi.ssid.empty()) { startAp(); return; }
  static uint32_t downSince; if (!lastTry) downSince = now;
  if (cfg.apMode == 0 || (cfg.apMode == 1 && now - downSince > 25000)) startAp();   // a way in, but not for every short dropout. With "never", holding the button for ten seconds is the way back
  // Looking for the network disturbs people on the setup network, so do it less often while they are there
  if (lastTry && now - lastTry < (apOn && WiFi.softAPgetStationNum() ? 90000 : 20000)) return;
  lastTry = now ? now : 1;
  WiFi.setHostname(wifi.host.c_str());
  IPAddress ip, gw, mask, d, d2((uint32_t)0);
  if (ip.fromString(wifi.ip.c_str()) && gw.fromString(wifi.gateway.c_str()) && mask.fromString(wifi.mask.c_str())) { if (!d.fromString(wifi.dns.c_str())) d = gw; d2.fromString(wifi.dns2.c_str()); WiFi.config(ip, gw, mask, d, d2); }
  else WiFi.config(IPAddress((uint32_t)0), IPAddress((uint32_t)0), IPAddress((uint32_t)0));
  WiFi.begin(wifi.ssid.c_str(), wifi.pass.c_str());
}

// ----------------------------------------------------------- extra API parts ---
void info(JsonObject o) {
  o["version"] = FW_VERSION; o["board"] = BOARD.name; o["freeHeap"] = ESP.getFreeHeap(); o["minHeap"] = ESP.getMinFreeHeap(); o["psram"] = ESP.getPsramSize(); o["freePsram"] = ESP.getFreePsram(); o["maxAlloc"] = ESP.getMaxAllocHeap();
  o["chip"] = ESP.getChipModel(); o["cpuMhz"] = ESP.getCpuFreqMHz(); o["sdk"] = ESP.getSdkVersion(); o["flashSize"] = ESP.getFlashChipSize(); o["flashSpeed"] = ESP.getFlashChipSpeed();
  static const uint32_t sketch = [] {      // reads the headers only; ESP.getSketchSize() checks the whole image and holds everything up
    auto* p = esp_ota_get_running_partition(); esp_partition_pos_t at = {p->address, p->size}; esp_image_metadata_t m = {}; return esp_image_get_metadata(&at, &m) == ESP_OK ? m.image_len : 0u; }();
  auto* next = esp_ota_get_next_update_partition(nullptr); o["sketchSize"] = sketch; o["sketchFree"] = next ? next->size : 0;
  static const char* const why[] = {"unknown", "power on", "reset pin", "restarted on purpose", "program error", "watchdog", "watchdog", "watchdog", "sleep", "power dip", "sdio"};
  int r = esp_reset_reason(); o["resetReason"] = why[r >= 0 && r <= 10 ? r : 0];
  auto s = o["storage"].to<JsonObject>(); static size_t used, total; static uint32_t at; if (!at || millis() - at > 60000) { used = LittleFS.usedBytes(); total = LittleFS.totalBytes(); at = millis(); }
  s["used"] = used; s["total"] = total;
  auto w = o["wifi"].to<JsonObject>();
  if (WiFi.isConnected()) { w["ssid"] = WiFi.SSID(); w["rssi"] = WiFi.RSSI(); w["ip"] = WiFi.localIP().toString(); }
  if (apOn) w["ap"] = apName;
}
static Response bad(const char* t) { return jsonError(400, t); }
static std::string stamp(time_t t, bool local) { struct tm u; if (local) localtime_r(&t, &u); else gmtime_r(&t, &u); char b[24]; strftime(b, sizeof b, "%Y-%m-%dT%H:%M:%S", &u); return b; }
bool platform(const Request& q, const std::string& role, Response& r) {
  const std::string& p = q.path; bool post = q.method == "POST";
  if (p != "wifi" && p != "wifi/scan" && p != "ap" && p != "ntp" && p != "ota") return false;
  if (role != "admin") { r = jsonError(403, "Only an admin can do this"); return true; }
  JsonDocument d, in; r = {};
  if (post && deserializeJson(in, q.body)) { r = bad("The request is not valid JSON"); return true; }
  if (p == "wifi/scan") {
    auto st = q.query.find("start"); if (st != q.query.end()) { WiFi.scanDelete(); scanWanted = true; }
    int n = scanWanted ? WIFI_SCAN_RUNNING : WiFi.scanComplete();
    d["running"] = n == WIFI_SCAN_RUNNING; d["scanned"] = n >= 0; auto a = d["networks"].to<JsonArray>();
    std::map<std::string, bool> seen;
    for (int i = 0; i < n; i++) {
      std::string s = WiFi.SSID(i).c_str(); if (s.empty() || seen[s]) continue; seen[s] = true;
      auto o = a.add<JsonObject>(); o["ssid"] = s; o["rssi"] = WiFi.RSSI(i); o["bssid"] = WiFi.BSSIDstr(i); o["channel"] = WiFi.channel(i); o["security"] = (int)WiFi.encryptionType(i); if (WiFi.encryptionType(i) == WIFI_AUTH_OPEN) o["open"] = true;
    }
  } else if (p == "wifi") {
    std::lock_guard<std::mutex> g(wifiMx);
    if (post) {
      std::string s = str(in["ssid"]), pw = in["password"].is<const char*>() ? str(in["password"]) : s == wifi.ssid ? wifi.pass : "", h = str(in["host"], wifi.host.c_str());
      if (s.empty() || s.size() > 32) { r = bad("Choose a network"); return true; }
      if (!pw.empty() && (pw.size() < 8 || pw.size() > 64)) { r = bad("A Wi-Fi password has at least 8 characters"); return true; }
      if (!validId(h)) { r = bad("The network name of the controller can have letters, digits and -"); return true; }
      std::string ip = str(in["ip"]), gw = str(in["gateway"]), mask = str(in["mask"], "255.255.255.0"), n1 = str(in["dns"]), n2 = str(in["dns2"]);
      if (!ip.empty() && !(address(ip) && address(gw) && address(mask) && (n1.empty() || address(n1)) && (n2.empty() || address(n2)))) { r = bad("Check the fixed addresses: address, gateway and subnet are needed, such as 192.168.1.50"); return true; }
      wifi.ssid = s; wifi.pass = pw; wifi.host = h; wifi.ip = ip; wifi.gateway = gw; wifi.mask = mask; wifi.dns = n1; wifi.dns2 = n2;
      if (!saveWifi()) { r = jsonError(500, "The settings could not be stored"); return true; }
      wifiChanged = true;
    }
    d["ssid"] = wifi.ssid; d["hasPassword"] = !wifi.pass.empty(); d["host"] = wifi.host; d["ip"] = wifi.ip; d["gateway"] = wifi.gateway; d["mask"] = wifi.mask; d["dns"] = wifi.dns; d["dns2"] = wifi.dns2;
    auto s = d["status"].to<JsonObject>(); s["state"] = (int)WiFi.status(); s["mac"] = WiFi.macAddress();
    if (WiFi.isConnected()) { s["ssid"] = WiFi.SSID(); s["bssid"] = WiFi.BSSIDstr(); s["channel"] = WiFi.channel(); s["rssi"] = WiFi.RSSI(); s["ip"] = WiFi.localIP().toString(); s["mask"] = WiFi.subnetMask().toString(); s["gateway"] = WiFi.gatewayIP().toString(); s["dns"] = WiFi.dnsIP(0).toString(); s["dns2"] = WiFi.dnsIP(1).toString(); }
  } else if (p == "ap") {
    if (post) {
      auto n = cfg; n.apMode = in["mode"] | cfg.apMode; n.apSsid = str(in["ssid"], cfg.apSsid.c_str()); if (in["password"].is<const char*>()) n.apPass = str(in["password"]); n.apChannel = in["channel"] | cfg.apChannel; n.apClients = in["maxClients"] | cfg.apClients; n.apHidden = in["hidden"] | cfg.apHidden;
      n.apIp = str(in["ip"], cfg.apIp.c_str()); n.apGateway = str(in["gateway"], cfg.apGateway.c_str()); n.apMask = str(in["mask"], cfg.apMask.c_str());
      if (n.apMode < 0 || n.apMode > 2 || n.apChannel < 1 || n.apChannel > 13 || n.apClients < 1 || n.apClients > 8 || n.apSsid.size() > 32) { r = bad("Check the access point settings"); return true; }
      if (n.apPass.size() < 8 || n.apPass.size() > 63) { r = bad("The access point needs a password of at least 8 characters"); return true; }
      if (!address(n.apIp) || !address(n.apGateway) || !address(n.apMask)) { r = bad("Check the addresses, such as 192.168.4.1"); return true; }
      std::lock_guard<std::mutex> g(wifiMx); cfg = n;
      if (!saveNet()) { r = jsonError(500, "The settings could not be stored"); return true; }
      apChanged = true;
    }
    d["mode"] = cfg.apMode; d["ssid"] = cfg.apSsid.empty() ? apName : cfg.apSsid; d["password"] = cfg.apPass; d["channel"] = cfg.apChannel; d["hidden"] = cfg.apHidden; d["maxClients"] = cfg.apClients; d["ip"] = cfg.apIp; d["gateway"] = cfg.apGateway; d["mask"] = cfg.apMask;
    auto s = d["status"].to<JsonObject>(); s["active"] = apOn; s["leaving"] = apOn && WiFi.isConnected() && cfg.apMode != 0; s["ip"] = apOn ? WiFi.softAPIP().toString() : String("0.0.0.0"); s["mac"] = WiFi.softAPmacAddress(); s["clients"] = apOn ? WiFi.softAPgetStationNum() : 0;
  } else if (p == "ntp") {
    if (post) {
      std::string h = str(in["server"], cfg.ntpServer.c_str()), tz = str(in["tz"]);
      if (h.empty() || h.size() > 60 || h.find(' ') != std::string::npos) { r = bad("Give a time server, such as pool.ntp.org"); return true; }
      std::lock_guard<std::mutex> g(wifiMx);
      cfg.ntp = in["enabled"] | cfg.ntp; cfg.ntpServer = h; cfg.tzLabel = str(in["tzLabel"], cfg.tzLabel.c_str());
      if (!saveNet()) { r = jsonError(500, "The settings could not be stored"); return true; }
      if (!tz.empty()) { std::lock_guard<std::recursive_mutex> c(ctl->mx); ctl->settings.tz = tz; ctl->applyTz(); ctl->save("settings"); }
      ntpChanged = true;
    }
    d["enabled"] = cfg.ntp; d["server"] = cfg.ntpServer; d["tz"] = ctl->settings.tz; d["tzLabel"] = cfg.tzLabel;
    time_t t = time(nullptr); auto s = d["status"].to<JsonObject>(); s["active"] = cfg.ntp && WiFi.isConnected(); s["syncedS"] = ntpAt ? (int)((millis() - ntpAt) / 1000) : -1; s["utc"] = stamp(t, false); s["local"] = stamp(t, true); s["uptime"] = millis() / 1000;
  } else {
    if (post) {
      bool on = in["enabled"] | cfg.ota; int port = in["port"] | cfg.otaPort; std::string pw = str(in["password"], cfg.otaPass.c_str());
      if (on && (pw.size() < 8 || pw.size() > 63)) { r = bad("Updates over the network need a password of at least 8 characters"); return true; }
      if (port < 1025 || port > 65535) { r = bad("The port must be between 1025 and 65535"); return true; }
      std::lock_guard<std::mutex> g(wifiMx); cfg.ota = on; cfg.otaPort = port; cfg.otaPass = pw;
      if (!saveNet()) { r = jsonError(500, "The settings could not be stored"); return true; }
      otaChanged = true;
    }
    d["enabled"] = cfg.ota; d["port"] = cfg.otaPort; d["password"] = cfg.otaPass;
  }
  serializeJson(d, r.body); return true;
}

// ------------------------------------------------------------- web requests ---
struct Out { std::string url, json, node; };
static QueueHandle_t outQ;
void queueHttp(const std::string& url, const std::string& json, const std::string& node) {
  auto* o = new Out{url, json, node};
  if (xQueueSend(outQ, &o, 0) != pdTRUE) { delete o; if (!node.empty()) ctl->wireless->httpDone(node, false, "too many commands at once"); }
}
static void outTask(void*) {
  for (;;) {
    Out* o; if (xQueueReceive(outQ, &o, portMAX_DELAY) != pdTRUE) continue;
    int code = -1;
    for (int attempt = 0; attempt < (o->node.empty() ? 5 : 1); attempt++) {
      if (attempt) delay(5000 << attempt);              // alerts are worth trying again, switching commands are repeated anyway
      if (!WiFi.isConnected()) continue;
      HTTPClient h; WiFiClientSecure tls; WiFiClient plain;
      bool https = !o->url.compare(0, 8, "https://");
      if (https) tls.setCACertBundle(ca_start);         // the maker certificates that come with the framework
      h.setConnectTimeout(4000); h.setTimeout(5000);
      if (!(https ? h.begin(tls, o->url.c_str()) : h.begin(plain, o->url.c_str()))) break;
      if (o->json.empty()) code = h.GET(); else { h.addHeader("Content-Type", "application/json"); code = h.POST(o->json.c_str()); }
      h.end();
      if (code >= 200 && code < 500) break;
    }
    if (!o->node.empty()) ctl->wireless->httpDone(o->node, code >= 200 && code < 300, code < 0 ? "does not answer" : "answered with error " + std::to_string(code));
    delete o;
  }
}

// -------------------------------------------------------------- web server ---
static std::string decode(const std::string& v) { std::string o; for (size_t i = 0; i < v.size(); i++) if (v[i] == '%' && i + 2 < v.size()) { o += (char)strtol(v.substr(i + 1, 2).c_str(), nullptr, 16); i += 2; } else o += v[i] == '+' ? ' ' : v[i]; return o; }
static std::string header(httpd_req_t* r, const char* n) { size_t l = httpd_req_get_hdr_value_len(r, n); if (!l || l > 512) return ""; std::string s(l + 1, 0); httpd_req_get_hdr_value_str(r, n, &s[0], l + 1); s.resize(l); return s; }
static std::string token(httpd_req_t* r) { std::string a = header(r, "Authorization"); return a.compare(0, 7, "Bearer ") ? "" : a.substr(7); }
static esp_err_t send(httpd_req_t* r, const Response& a) {
  static const std::map<int, const char*> text{{200, "200 OK"}, {400, "400 Bad Request"}, {401, "401 Unauthorized"}, {403, "403 Forbidden"}, {404, "404 Not Found"}, {429, "429 Too Many Requests"}};
  auto t = text.find(a.code); httpd_resp_set_status(r, t == text.end() ? "500 Internal Server Error" : t->second);
  httpd_resp_set_type(r, "application/json"); httpd_resp_set_hdr(r, "Cache-Control", "no-store"); httpd_resp_set_hdr(r, "X-Content-Type-Options", "nosniff");
  return httpd_resp_send(r, a.body.data(), a.body.size());
}

static esp_err_t update(httpd_req_t* r) {
  if (api->roleOf(token(r)) != "admin") return send(r, jsonError(403, "Only an admin can do this"));
  const esp_partition_t* to = esp_ota_get_next_update_partition(nullptr);
  if (updating || !to || r->content_len < 100000 || r->content_len > to->size) return send(r, jsonError(400, "This is not a firmware file for this controller"));
  updating = true;
  esp_ota_handle_t h; std::string err; size_t left = r->content_len;
  const std::string tag = "NEUROGROW-FW|", want = tag + BOARD.id + "|"; std::string tail; bool found = false, other = false;
  std::vector<char> buf(4096);
  if (esp_ota_begin(to, OTA_WITH_SEQUENTIAL_WRITES, &h) != ESP_OK) err = "The update could not be started";
  int stalls = 0;
  while (err.empty() && left) {
    int n = httpd_req_recv(r, buf.data(), std::min(left, buf.size()));
    if (n == HTTPD_SOCK_ERR_TIMEOUT && ++stalls < 6) continue;
    if (n <= 0) { err = "The connection broke"; break; }
    stalls = 0;
    std::string look = tail + std::string(buf.data(), n);
    for (size_t p = 0; (p = look.find(tag, p)) != std::string::npos; p++) if (look.size() - p >= want.size()) { if (!look.compare(p, want.size(), want)) found = true; else if (isalnum((uint8_t)look[p + tag.size()])) other = true; }
    tail = look.substr(look.size() - std::min<size_t>(look.size(), 63));
    if (esp_ota_write(h, buf.data(), n) != ESP_OK) err = "This is not a firmware file, or it is damaged";
    left -= n;
  }
  if (err.empty() && !found) err = other ? "This firmware is for another board" : "This is not NeuroGrow firmware";
  if (!err.empty()) esp_ota_abort(h);
  else if (esp_ota_end(h) != ESP_OK) err = "The file is damaged";
  else if (esp_ota_set_boot_partition(to) != ESP_OK) err = "The new version could not be activated";
  updating = false;
  { std::lock_guard<std::recursive_mutex> g(ctl->mx); ctl->event("system", err.empty() ? "Firmware updated" : "Update refused: " + err); }
  if (!err.empty()) return send(r, jsonError(400, err));
  esp_err_t e = send(r, Response{200, "{\"ok\":true}"});
  hal.restart();
  return e;
}

static esp_err_t onApi(httpd_req_t* r) {
  std::string uri = r->uri; size_t qm = uri.find('?');
  if (uri == "/api/v1/firmware" && r->method == HTTP_POST) return update(r);
  Request q; q.method = r->method == HTTP_GET ? "GET" : r->method == HTTP_POST ? "POST" : "DELETE"; q.path = decode(uri.substr(0, qm)); q.token = token(r);
  if (qm != std::string::npos) for (size_t i = qm + 1; i < uri.size();) { size_t e = uri.find('&', i); if (e == std::string::npos) e = uri.size(); std::string p = uri.substr(i, e - i); size_t k = p.find('='); q.query[decode(p.substr(0, k))] = k == std::string::npos ? "" : decode(p.substr(k + 1)); i = e + 1; }
  sockaddr_in6 a; socklen_t al = sizeof a; if (!getpeername(httpd_req_to_sockfd(r), (sockaddr*)&a, &al)) { char b[48]; inet_ntop(AF_INET6, &a.sin6_addr, b, sizeof b); q.ip = b; }
  // Before anybody proved who they are, only small requests
  size_t max = q.path == "/api/v1/backup" && !api->roleOf(q.token).empty() ? 300000 : 16384;
  if (r->content_len > max) return send(r, jsonError(400, "The request is too large"));
  q.body.resize(r->content_len);
  for (size_t got = 0; got < q.body.size();) { int n = httpd_req_recv(r, &q.body[got], q.body.size() - got); if (n <= 0) return ESP_FAIL; got += n; }
  return send(r, api->handle(q));
}
static esp_err_t onPage(httpd_req_t* r) {
  std::string u = r->uri, host = header(r, "Host");
  // A phone that just joined the setup network asks for some address of its maker: show it the way
  if (apOn && u != "/" && host != cfg.apIp && host.find("neurogrow") == std::string::npos && !WiFi.isConnected()) { httpd_resp_set_status(r, "302 Found"); std::string to = "http://" + cfg.apIp + "/"; httpd_resp_set_hdr(r, "Location", to.c_str()); return httpd_resp_send(r, nullptr, 0); }
  if (u == "/favicon.ico") { httpd_resp_set_status(r, "404 Not Found"); return httpd_resp_send(r, nullptr, 0); }
  static const char etag[] = "\"" FW_VERSION "-" __TIME__ "\"";
  httpd_resp_set_hdr(r, "ETag", etag); httpd_resp_set_hdr(r, "Cache-Control", "no-cache");
  if (header(r, "If-None-Match") == etag) { httpd_resp_set_status(r, "304 Not Modified"); return httpd_resp_send(r, nullptr, 0); }
  httpd_resp_set_type(r, "text/html; charset=utf-8"); httpd_resp_set_hdr(r, "Content-Encoding", "gzip"); httpd_resp_set_hdr(r, "X-Frame-Options", "DENY");
  const char* p = (const char*)page_start; size_t left = page_end - page_start;
  while (left) { size_t n = std::min<size_t>(left, 8192); if (httpd_resp_send_chunk(r, p, n) != ESP_OK) return ESP_FAIL; p += n; left -= n; }
  return httpd_resp_send_chunk(r, nullptr, 0);
}
bool serving() { return server; }

void begin(Controller& c, Api& a) {
  ctl = &c; api = &a;
  loadWifi(); loadNet();
  outQ = xQueueCreate(24, sizeof(Out*)); xTaskCreatePinnedToCore(outTask, "http out", 8192, nullptr, 2, nullptr, 0);
  WiFi.persistent(false); WiFi.setAutoReconnect(false); WiFi.mode(WIFI_STA); WiFi.setSleep(true);   // Bluetooth needs Wi-Fi to pause now and then
  uint8_t m[6]; esp_read_mac(m, ESP_MAC_WIFI_STA); char n[24]; snprintf(n, sizeof n, "NeuroGrow-%02X%02X", m[4], m[5]); apName = n;
  httpd_config_t hc = HTTPD_DEFAULT_CONFIG();
  hc.stack_size = 14336; hc.uri_match_fn = httpd_uri_match_wildcard; hc.lru_purge_enable = true; hc.max_open_sockets = 7; hc.core_id = 0; hc.task_priority = 3; hc.recv_wait_timeout = 8; hc.send_wait_timeout = 8;
  if (httpd_start(&server, &hc) != ESP_OK) { Serial.println("Web server failed to start"); return; }
  for (auto method : {HTTP_GET, HTTP_POST, HTTP_DELETE}) { httpd_uri_t u{}; u.uri = "/api/v1/*"; u.method = method; u.handler = onApi; httpd_register_uri_handler(server, &u); }
  httpd_uri_t u{}; u.uri = "/*"; u.method = HTTP_GET; u.handler = onPage; httpd_register_uri_handler(server, &u);
}
}  // namespace net
