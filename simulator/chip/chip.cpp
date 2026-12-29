// The simulated processor: runs the firmware's tasks one at a time in simulated time and passes
// everything on its pins and radios to world.js.
#include <chip.h>
#include <ArduinoJson.h>
#include <deque>
#include <dirent.h>
#include <emscripten.h>
#include <emscripten/fiber.h>
#include <sys/stat.h>

// ------------------------------------------------------------- the outside ---
EM_JS(void, w_mode, (int pin, int mode), { Module.world.pinMode(pin, mode); });
EM_JS(void, w_write, (int pin, int level, double us), { Module.world.pinWrite(pin, level, us); });
EM_JS(int, w_read, (int pin, double us), { return Module.world.pinRead(pin, us); });
EM_JS(void, w_pwm, (int pin, double duty), { Module.world.pwm(pin, duty); });
EM_JS(double, w_adc, (int pin), { return Module.world.adc(pin); });
EM_JS(int, w_pulses, (int pin, double us), { return Module.world.pulses(pin, us); });
EM_JS(int, w_i2c, (int addr, const uint8_t* w, int wn, uint8_t* r, int rn), { var a = Module.world.i2c(addr, HEAPU8.slice(w, w + wn), rn); if (!a) return 0; if (rn) HEAPU8.set(a.slice(0, rn), r); return 1; });
EM_JS(int, w_uart, (int tx, const uint8_t* d, int n, int baud, int mode, uint8_t* r, int max), { var a = Module.world.uart(tx, HEAPU8.slice(d, d + n), baud, mode); if (!a) return 0; HEAPU8.set(a.slice(0, max), r); return Math.min(a.length, max); });
EM_JS(int, w_wire, (int pin, int op, int v), { return Module.world.oneWire(pin, op, v); });
EM_JS(int, w_rom, (int pin, int i, uint8_t* o), { var a = Module.world.oneWireRom(pin, i); if (!a) return 0; HEAPU8.set(a, o); return 1; });
EM_JS(void, w_leds, (const uint32_t* c, int n), { Module.world.leds(HEAPU32.slice(c >> 2, (c >> 2) + n)); });
EM_JS(int, w_card, (), { return Module.world.cardReady() ? 1 : 0; });
EM_JS(void, w_lora, (const uint8_t* d, int n, double at), { Module.world.loraDown(HEAPU8.slice(d, d + n), at); });
EM_JS(void, w_air, (const char* to, const uint8_t* d, int n), { Module.world.air(UTF8ToString(to), HEAPU8.slice(d, d + n)); });
EM_JS(void, w_print, (const char* s), { Module.world.print(UTF8ToString(s)); });
EM_JS(void, w_reset, (int reason), { Module.world.chipReset(reason); });
EM_JS(void, w_reply, (int id, const char* status, const char* type, const char* b, int n), { Module.world.httpReply(id, UTF8ToString(status), UTF8ToString(type), HEAPU8.slice(b, b + n)); });
EM_JS(char*, w_ask, (const char* what, const char* arg), { return stringToNewUTF8(String(Module.world.ask(UTF8ToString(what), UTF8ToString(arg)))); });
EM_JS(double, w_random, (), { return Math.random(); });

// ------------------------------------------------------------------- tasks ---
struct chip_task {
  emscripten_fiber_t fiber; std::vector<char> stack, saved; TaskFunction_t fn; void* arg; std::string name; int prio;
  uint64_t until = 0; std::function<bool()> ready; uint32_t notes = 0; uint64_t turn = 0; bool watched = false; uint64_t fed = 0; bool dead = false;
};
struct chip_queue { size_t max, size; std::deque<std::vector<uint8_t>> q; };
static uint64_t now; static std::vector<chip_task*> tasks; static chip_task* cur; static emscripten_fiber_t home; static std::vector<char> homeStack(65536);
static uint64_t turns, wdtUs; static bool halted; static int why;
static int64_t clockUs;                               // system clock minus time since start, 0 = 1970

static void entry(void* p) { auto* t = (chip_task*)p; t->fn(t->arg); t->dead = true; chip::wait(UINT64_MAX); }
namespace chip {
uint64_t us() { return now; }
void spend(uint32_t u) { now += u; }
void wait(uint64_t until, std::function<bool()> ready) { cur->until = until; cur->ready = std::move(ready); emscripten_fiber_swap(&cur->fiber, &home); }
std::string ask(const char* what, const std::string& a) { char* p = w_ask(what, a.c_str()); std::string s = p; free(p); return s; }
void Mutex::lock() { if (!cur || owner == cur) { depth++; return; } if (owner) wait(UINT64_MAX, [this] { return !owner; }); owner = cur; depth = 1; }
bool Mutex::try_lock() { if (owner && owner != cur) return false; owner = cur; depth++; return true; }
void Mutex::unlock() { if (--depth <= 0) { depth = 0; owner = nullptr; } }
}
int xTaskCreatePinnedToCore(TaskFunction_t f, const char* name, uint32_t, void* arg, int prio, TaskHandle_t* h, int) {
  auto* t = new chip_task; t->fn = f; t->arg = arg; t->name = name; t->prio = prio; t->stack.resize(262144 + 16); t->saved.resize(65536);
  char* base = (char*)(((uintptr_t)t->stack.data() + 15) & ~(uintptr_t)15);
  emscripten_fiber_init(&t->fiber, entry, t, base, 262144, t->saved.data(), t->saved.size());
  tasks.push_back(t); if (h) *h = t; return pdTRUE;
}
static void pulsesIn();
static void run(uint64_t end) {
  while (!halted) {
    chip_task* best = nullptr; uint64_t next = UINT64_MAX;
    for (auto* t : tasks) {
      if (t->dead) continue;
      if (t->until <= now || (t->ready && t->ready())) { if (!best || t->prio > best->prio || (t->prio == best->prio && t->turn < best->turn)) best = t; }
      else next = std::min(next, t->until);
      if (t->watched && now - t->fed > wdtUs) { w_print("Task watchdog got triggered, restarting\n"); halted = true; w_reset(6); return; }
    }
    if (!best) { if (next > end) { now = std::max(now, end); pulsesIn(); return; } now = next; pulsesIn(); continue; }
    if (now >= end) return;
    best->turn = ++turns; cur = best; best->ready = nullptr; emscripten_fiber_swap(&home, &best->fiber); cur = nullptr;
  }
}
void vTaskDelay(TickType_t t) { chip::wait(now + t * 1000ull); }
void vTaskDelayUntil(TickType_t* last, TickType_t t) { *last += t; chip::wait(*last * 1000ull); }
TickType_t xTaskGetTickCount() { return now / 1000; }
TaskHandle_t xTaskGetCurrentTaskHandle() { return cur; }
static uint64_t deadline(TickType_t t) { return t == portMAX_DELAY ? UINT64_MAX : now + t * 1000ull; }
void xTaskNotifyGive(TaskHandle_t t) { t->notes++; }
uint32_t ulTaskNotifyTake(int, TickType_t t) { auto* me = cur; if (!me->notes) chip::wait(deadline(t), [me] { return me->notes > 0; }); uint32_t n = me->notes; me->notes = 0; return n; }
QueueHandle_t xQueueCreate(int n, int size) { return new chip_queue{(size_t)n, (size_t)size, {}}; }
int xQueueSend(QueueHandle_t q, const void* d, TickType_t t) { if (q->q.size() >= q->max) { if (!t) return pdFALSE; chip::wait(deadline(t), [q] { return q->q.size() < q->max; }); if (q->q.size() >= q->max) return pdFALSE; } q->q.emplace_back((const uint8_t*)d, (const uint8_t*)d + q->size); return pdTRUE; }
int xQueueReceive(QueueHandle_t q, void* d, TickType_t t) { if (q->q.empty()) { if (!t) return pdFALSE; chip::wait(deadline(t), [q] { return !q->q.empty(); }); if (q->q.empty()) return pdFALSE; } memcpy(d, q->q.front().data(), q->size); q->q.pop_front(); return pdTRUE; }
void delay(uint32_t ms) { vTaskDelay(ms); }
void delayMicroseconds(uint32_t u) { now += u; }
uint32_t millis() { now++; return now / 1000; }
uint32_t micros() { return ++now; }
int64_t esp_timer_get_time() { return now; }

// -------------------------------------------------------------- processor ---
void esp_restart() { halted = true; w_reset(3); for (;;) chip::wait(UINT64_MAX); }
int esp_reset_reason() { return why; }
int esp_task_wdt_init(uint32_t s, bool) { wdtUs = s * 1000000ull; return 0; }
int esp_task_wdt_add(TaskHandle_t) { cur->watched = true; cur->fed = now; return 0; }
int esp_task_wdt_reset() { cur->fed = now; return 0; }
uint32_t esp_random() { return w_random() * 4294967296.0; }
void esp_fill_random(void* o, size_t n) { for (size_t i = 0; i < n; i++) ((uint8_t*)o)[i] = w_random() * 256; }
static std::string mac() { static std::string m = chip::ask("mac"); return m; }
int esp_read_mac(uint8_t* m, int) { for (int i = 0; i < 6; i++) m[i] = strtol(mac().substr(i * 2, 2).c_str(), nullptr, 16); return 0; }
EspClass ESP; LittleFSClass LittleFS; MDNSClass MDNS; OtaClass ArduinoOTA;
static size_t weigh(const std::string& p) { size_t n = 0; if (DIR* d = opendir(p.c_str())) { while (auto e = readdir(d)) { std::string f = e->d_name; if (f == "." || f == "..") continue; struct stat s; if (stat((p + "/" + f).c_str(), &s)) continue; n += S_ISDIR(s.st_mode) ? weigh(p + "/" + f) + 8192 : (s.st_size + 4095) / 4096 * 4096; } closedir(d); } return n; }
size_t LittleFSClass::usedBytes() { return weigh("/fs"); }
void Preferences::begin(const char* n) { file = std::string("/fs/") + n; if (FILE* f = fopen(file.c_str(), "r")) { char k[32]; unsigned l; while (fscanf(f, "%31s %u:", k, &l) == 2) { std::string s(l, 0); fread(&s[0], 1, l, f); v[k] = s; } fclose(f); } }
void Preferences::save() { if (FILE* f = fopen(file.c_str(), "w")) { for (auto& i : v) { fprintf(f, "%s %u:", i.first.c_str(), (unsigned)i.second.size()); fwrite(i.second.data(), 1, i.second.size(), f); } fclose(f); } }

// ------------------------------------------------------------------- clock ---
struct Zone { int off = 0, dst = 0; bool has = false; struct { int m, w, d, t; } a{}, b{}; };
static Zone zone() {   // the time zone the way the ESP32 understands it, such as CET-1CEST,M3.5.0,M10.5.0/3
  Zone z; const char* p = getenv("TZ"); if (!p) return z;
  auto name = [&] { if (*p == '<') { while (*p && *p != '>') p++; if (*p) p++; } else while (isalpha(*p)) p++; };
  auto hms = [&] { int s = 1, v[3] = {}; if (*p == '-') { s = -1; p++; } else if (*p == '+') p++; for (int i = 0; i < 3; i++) { v[i] = strtol(p, (char**)&p, 10); if (*p != ':') break; p++; } return s * (v[0] * 3600 + v[1] * 60 + v[2]); };
  name(); z.off = -hms(); if (!*p) return z;
  z.has = true; name(); z.dst = *p && *p != ',' ? -hms() : z.off + 3600;
  for (auto* r : {&z.a, &z.b}) { r->t = 7200; if (sscanf(p, ",M%d.%d.%d", &r->m, &r->w, &r->d) != 3) { z.has = false; break; } p++; while (*p && *p != ',' && *p != '/') p++; if (*p == '/') { p++; r->t = hms(); } }
  return z;
}
static long daysOf(int y, int m, int d) { y -= m <= 2; int e = y / 400; unsigned yo = y - e * 400, doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1; return e * 146097L + yo * 365 + yo / 4 - yo / 100 + doy - 719468; }
extern "C" struct tm* localtime_r(const time_t* t, struct tm* o) {
  Zone z = zone(); int off = z.off;
  if (z.has) {
    struct tm u; gmtime_r(t, &u); int y = u.tm_year + 1900;
    auto at = [&](auto& r) { long first = daysOf(y, r.m, 1); int wd = (first + 4) % 7; long d = first + (r.d - wd + 7) % 7 + (r.w - 1) * 7; long end = r.m == 12 ? daysOf(y + 1, 1, 1) : daysOf(y, r.m + 1, 1); while (d >= end) d -= 7; return d * 86400LL + r.t; };
    long long s = at(z.a) - z.off, e = at(z.b) - z.dst; bool d = s < e ? *t >= s && *t < e : *t >= s || *t < e; if (d) off = z.dst;
  }
  time_t l = *t + off; gmtime_r(&l, o); o->tm_isdst = off != z.off; return o;
}
extern "C" void tzset() {}
extern "C" time_t time(time_t* o) { time_t t = (clockUs + (int64_t)now) / 1000000; if (o) *o = t; return t; }
extern "C" int settimeofday(const timeval* v, const struct timezone*) { clockUs = v->tv_sec * 1000000ll + v->tv_usec - (int64_t)now; return 0; }
extern "C" int gettimeofday(timeval* v, void*) { int64_t t = clockUs + now; v->tv_sec = t / 1000000; v->tv_usec = t % 1000000; return 0; }

// -------------------------------------------------------------------- pins ---
static struct { void (*f)(void*); void* arg; } irq[49]; static int ledcPin[16]; static int ledcMax[16];
void pinMode(int p, int m) { w_mode(p, m); }
void digitalWrite(int p, int l) { now++; w_write(p, l ? 1 : 0, now); }
int digitalRead(int p) { now++; return w_read(p, now); }
void ledcSetup(int c, int, int bits) { ledcMax[c] = 1 << bits; }
void ledcAttachPin(int p, int c) { ledcPin[c] = p; w_pwm(p, 0); }
void ledcWrite(int c, uint32_t d) { if (ledcPin[c]) w_pwm(ledcPin[c], (double)d / ledcMax[c]); }
uint32_t analogReadMilliVolts(int p) { now += 40; return lround(std::max(0.0, w_adc(p))); }
void analogSetAttenuation(int) {}
void attachInterruptArg(int p, void (*f)(void*), void* a, int) { irq[p] = {f, a}; w_pulses(p, now); }
void detachInterrupt(int p) { irq[p] = {}; }
static void pulsesIn() { static uint64_t last; if (now - last < 10000) return; last = now; for (int p = 0; p < 49; p++) if (irq[p].f) { int n = std::min(w_pulses(p, now), 2000); while (n-- > 0) { now += 301; irq[p].f(irq[p].arg); } } }

// ------------------------------------------------------------------- buses ---
HardwareSerial Serial(0), Serial1(1), Serial2(2); TwoWire Wire;
int HardwareSerial::available() { now++; int n = 0; for (auto& b : in) { if (b.first > now) break; n++; } return n; }
int HardwareSerial::read() { if (!available()) return -1; int v = in.front().second; in.erase(in.begin()); return v; }
size_t HardwareSerial::write(const uint8_t* d, size_t k) {
  if (!n) { w_print(std::string((const char*)d, k).c_str()); return k; }
  uint8_t r[300]; double byte = 11e6 / baud; int got = w_uart(tx, d, k, baud, mode, r, sizeof r); sentAt = now + k * byte;
  for (int i = 0; i < got; i++) in.push_back({sentAt + 6000 + (uint64_t)((i + 1) * byte), r[i]});
  return k;
}
int uart_wait_tx_done(uart_port_t u, uint32_t) { auto& s = u == 1 ? Serial1 : Serial2; if (s.sentAt > now) chip::wait(s.sentAt); return ESP_OK; }
void HardwareSerial::print(const char* s) { if (!n) w_print(s); }
static std::string vf(const char* f, va_list a) { va_list b; va_copy(b, a); std::string s(vsnprintf(nullptr, 0, f, a), 0); vsnprintf(&s[0], s.size() + 1, f, b); va_end(b); return s; }
void HardwareSerial::printf(const char* f, ...) { va_list a; va_start(a, f); print(vf(f, a).c_str()); va_end(a); }
void ets_printf(const char* f, ...) { va_list a; va_start(a, f); w_print(vf(f, a).c_str()); va_end(a); }
int TwoWire::endTransmission(bool) { if (!up) return 4; now += (out.size() + 1) * 9000000ull / hz + 20; return w_i2c(addr, out.data(), out.size(), nullptr, 0) ? 0 : 2; }
int TwoWire::requestFrom(int a, int n) { in.assign(n, 0xFF); at = 0; if (!up) return 0; now += (n + 1) * 9000000ull / hz + 20; if (!w_i2c(a, nullptr, 0, in.data(), n)) { in.clear(); return 0; } return n; }
bool OneWire::reset() { now += 960; next = 0; return w_wire(pin, 0, 0); }
void OneWire::write(uint8_t b, int) { now += 560; w_wire(pin, 1, b); }
uint8_t OneWire::read() { now += 560; return w_wire(pin, 2, 0); }
bool OneWire::search(uint8_t* a) { now += 14000; if (!w_rom(pin, next, a)) return false; next++; return true; }
uint8_t OneWire::crc8(const uint8_t* d, uint8_t n) { uint8_t c = 0; while (n--) { uint8_t b = *d++; for (int i = 0; i < 8; i++) { uint8_t m = (c ^ b) & 1; c >>= 1; if (m) c ^= 0x8C; b >>= 1; } } return c; }
void Adafruit_NeoPixel::show() { w_leds(px.data(), px.size()); }

#ifdef MAIN_BOARD
// ------------------------------------------------- LoRaWAN card and packets ---
#include "fake_sx1302.h"
static FakeSx1302 card;
void SPIClass::transferBytes(const uint8_t* tx, uint8_t* rx, size_t n) {
  static std::vector<uint8_t> none; if (!rx) { none.resize(n); rx = none.data(); }
  bool there = w_card(); if (there && !card.present) card = FakeSx1302{};   // switched on: it has forgotten everything
  card.present = there; card.frozen = true; card.us = now; now += n * 2 + 5; card.spi(tx, rx, n);
  for (; !card.sent.empty(); card.sent.erase(card.sent.begin())) { auto& s = card.sent[0]; w_lora(s.data.data(), s.data.size(), now + ((int32_t)((s.at - (uint32_t)now) << 5) >> 5)); }
}
extern "C" EMSCRIPTEN_KEEPALIVE int chip_lora(const uint8_t* d, int n) { if (!card.present || !w_card()) return 0; card.us = now; card.deliver({d, d + n}, 2, 9); return 1; }
extern "C" { extern const uint8_t ca_[] asm("_binary_x509_crt_bundle_start"), pa_[] asm("_binary_web_index_html_gz_start"), pb_[] asm("_binary_web_index_html_gz_end"); const uint8_t ca_[1] = {}, pa_[1] = {}, pb_[1] = {}; }
#endif

// ------------------------------------------------------------------ radios ---
WiFiClass WiFi; static int radioCh = 1;
String WiFiClass::macAddress() { std::string m = mac(), o; for (int i = 0; i < 6; i++) o += (i ? ":" : "") + m.substr(i * 2, 2); return o; }
String WiFiClass::softAPmacAddress() { std::string m = macAddress(); m[1] = '6'; return m; }
void WiFiClass::tell() { JsonDocument d; d["ap"] = ap; d["ssid"] = apSsid; d["ip"] = apIp.toString().c_str(); d["up"] = isConnected(); d["sta"] = isConnected() ? ssid.c_str() : ""; d["staIp"] = now[0].toString().c_str(); d["host"] = host; radioCh = isConnected() ? ch : ap ? apCh : radioCh; d["ch"] = radioCh; std::string s; serializeJson(d, s); chip::ask("net", s); }
void WiFiClass::mode(int) {}
void WiFiClass::begin(const char* s, const char* p) { ssid = s; pass = p; state = WL_DISCONNECTED; joinAt = ::now + 2200000; }
void WiFiClass::disconnect(bool) { state = WL_DISCONNECTED; joinAt = 0; tell(); }
int WiFiClass::RSSI() { return atoi(chip::ask("rssi", ssid).c_str()); }
void WiFiClass::scanNetworks(bool) { scan = WIFI_SCAN_RUNNING; scanAt = ::now + 2600000; }
bool WiFiClass::softAP(const char* s, const char* p, int c, bool, int) { ap = true; apSsid = s; apPass = p ? p : ""; apCh = c; tell(); return true; }
void WiFiClass::softAPdisconnect(bool) { ap = false; tell(); }
int WiFiClass::softAPgetStationNum() { return atoi(chip::ask("stations").c_str()); }
static bool ntpOn; static uint64_t ntpNext; static sntp_cb ntpCb;
void WiFiClass::tick() {
  if (scan == WIFI_SCAN_RUNNING && ::now > scanAt) { JsonDocument d; deserializeJson(d, chip::ask("scan")); nets.clear(); for (JsonObject o : d.as<JsonArray>()) nets.push_back({String(o["ssid"].as<const char*>()), String(o["bssid"].as<const char*>()), o["rssi"], o["channel"], o["sec"]}); scan = nets.size(); }
  if (joinAt && ::now > joinAt) {
    joinAt = 0; JsonDocument q, d; q["ssid"] = ssid; q["pass"] = pass; std::string s; serializeJson(q, s); deserializeJson(d, chip::ask("join", s)); state = d["state"];
    if (isConnected()) { bssid = d["bssid"].as<const char*>(); ch = d["channel"]; const char* a[] = {"192.168.1.50", "192.168.1.1", "255.255.255.0", "192.168.1.1", "0.0.0.0"}; for (int i = 0; i < 5; i++) if (fixed[0].set()) now[i] = fixed[i]; else now[i].fromString(a[i]); tell(); }
  }
  if (isConnected() && ::now > checkAt) { checkAt = ::now + 2000000; if (chip::ask("rssi", ssid) == "0") { state = WL_NO_SSID_AVAIL; tell(); } }
  if (ntpOn && isConnected() && ::now > ntpNext) { ntpNext = ::now + 3600000000ull; double e = atof(chip::ask("internet time").c_str()); if (e > 0) { timeval v{(time_t)e, 0}; settimeofday(&v, nullptr); if (ntpCb) ntpCb(&v); } else ntpNext = ::now + 60000000; }
}
bool sntp_enabled() { return ntpOn; } void sntp_stop() { ntpOn = false; } void sntp_init() { ntpOn = true; ntpNext = now + 1500000; } void sntp_set_time_sync_notification_cb(sntp_cb f) { ntpCb = f; }
int HTTPClient::go(const char* body) { chip::wait(now + 60000); JsonDocument q; q["url"] = url; q["body"] = body; std::string s; serializeJson(q, s); return atoi(chip::ask("http", s).c_str()); }
int esp_wifi_set_channel(int c, int) { radioCh = c; chip::ask("channel", std::to_string(c)); return 0; }
static void (*airIn)(const uint8_t*, const uint8_t*, int); static void (*airOut)(const uint8_t*, esp_now_send_status_t); static std::deque<std::pair<std::array<uint8_t, 6>, bool>> acks;
int esp_now_init() { return 0; } void esp_now_register_recv_cb(void (*f)(const uint8_t*, const uint8_t*, int)) { airIn = f; } void esp_now_register_send_cb(void (*f)(const uint8_t*, esp_now_send_status_t)) { airOut = f; }
static std::string hexOf(const uint8_t* d, int n) { std::string s; char b[3]; for (int i = 0; i < n; i++) { snprintf(b, 3, "%02X", d[i]); s += b; } return s; }
int esp_now_send(const uint8_t* m, const uint8_t* d, size_t n) { std::string to = hexOf(m, 6); w_air(to.c_str(), d, n); std::array<uint8_t, 6> a; memcpy(a.data(), m, 6); acks.push_back({a, chip::ask("heard", to) == "1"}); return 0; }
static std::string unhexed(const char* h) { std::string o; for (size_t i = 0; h && h[i] && h[i + 1]; i += 2) o += (char)strtol(std::string(h + i, 2).c_str(), nullptr, 16); return o; }
static void radios(void*) {   // what the radio parts of the framework do in the background
  uint64_t ble = 0;
  for (;;) {
    WiFi.tick();
    while (!acks.empty()) { auto a = acks.front(); acks.pop_front(); if (airOut) airOut(a.first.data(), a.second ? ESP_NOW_SEND_SUCCESS : ESP_NOW_SEND_FAIL); }
    auto* s = NimBLEDevice::getScan();
    if (s->on && s->cb && now > ble) { ble = now + 1000000; JsonDocument d; deserializeJson(d, chip::ask("bluetooth")); for (JsonObject o : d.as<JsonArray>()) { NimBLEAdvertisedDevice a; std::string m = unhexed(o["mac"]); for (int i = 0; i < 6; i++) a.addr.a[i] = m[5 - i]; a.name = o["name"] | ""; a.rssi = o["rssi"]; a.service = o["service"] | ""; a.data = unhexed(o["data"] | ""); a.maker = unhexed(o["maker"] | ""); s->cb->onResult(&a); } }
    delay(20);
  }
}

// -------------------------------------------------------------- web server ---
static std::vector<httpd_uri_t> pages; struct Ask { int id; httpd_req_t* r; }; static std::deque<Ask> asked; static bool webUp;
int httpd_start(httpd_handle_t* h, const httpd_config_t* c) {
  *h = &pages; webUp = true;
  xTaskCreatePinnedToCore([](void*) { for (;;) {
    if (asked.empty()) chip::wait(UINT64_MAX, [] { return !asked.empty(); });
    Ask a = asked.front(); asked.pop_front(); a.r->status = "200 OK"; a.r->type = "text/html"; bool done = false;
    for (auto& p : pages) { size_t n = strlen(p.uri) - 1; if (p.method == a.r->method && !strncmp(p.uri, a.r->uri, n)) { p.handler(a.r); done = true; break; } }
    if (!done) a.r->status = "404 Not Found";
    w_reply(a.id, a.r->status.c_str(), a.r->type.c_str(), a.r->out.data(), a.r->out.size()); delete a.r;
  } }, "httpd", 0, nullptr, c->task_priority, nullptr, 0);
  return ESP_OK;
}
int httpd_register_uri_handler(httpd_handle_t, const httpd_uri_t* u) { pages.push_back(*u); return ESP_OK; }
size_t httpd_req_get_hdr_value_len(httpd_req_t* r, const char* n) { return strcmp(n, "Authorization") || r->token.empty() ? 0 : r->token.size() + 7; }
int httpd_req_get_hdr_value_str(httpd_req_t* r, const char*, char* o, size_t l) { snprintf(o, l, "Bearer %s", r->token.c_str()); return 0; }
int httpd_req_recv(httpd_req_t* r, char* b, size_t n) { n = std::min(n, r->body.size() - r->got); memcpy(b, r->body.data() + r->got, n); r->got += n; return n; }
int httpd_resp_send(httpd_req_t* r, const char* b, long n) { if (b) r->out.append(b, n); return ESP_OK; } int httpd_resp_send_chunk(httpd_req_t* r, const char* b, long n) { return httpd_resp_send(r, b, n); }
int httpd_resp_set_hdr(httpd_req_t*, const char*, const char*) { return 0; } int httpd_resp_set_status(httpd_req_t* r, const char* s) { r->status = s; return 0; } int httpd_resp_set_type(httpd_req_t* r, const char* t) { r->type = t; return 0; }

// ------------------------------------------------------- called from world.js ---
void setup(); void loop();
extern "C" {
EMSCRIPTEN_KEEPALIVE void chip_start(int reason) {
  why = reason; emscripten_fiber_init_from_current_context(&home, homeStack.data(), homeStack.size());
  xTaskCreatePinnedToCore([](void*) { setup(); for (;;) { loop(); chip::wait(now + 10); } }, "main", 0, nullptr, 1, nullptr, 1);
  xTaskCreatePinnedToCore(radios, "radios", 0, nullptr, 20, nullptr, 0);
}
EMSCRIPTEN_KEEPALIVE int chip_run(double us) { run(now + (uint64_t)us); return halted; }
EMSCRIPTEN_KEEPALIVE double chip_us() { return now; }
EMSCRIPTEN_KEEPALIVE double chip_clock() { return (clockUs + (double)now) / 1e6; }
EMSCRIPTEN_KEEPALIVE void chip_key(const char* s) { while (*s) Serial.in.push_back({0, (uint8_t)*s++}); }
EMSCRIPTEN_KEEPALIVE int chip_http(int id, const char* method, const char* uri, const char* token, const char* body) {
  if (!webUp) return 0; auto* r = new httpd_req_t{}; snprintf(r->uri, sizeof r->uri, "%s", uri); r->method = !strcmp(method, "GET") ? HTTP_GET : !strcmp(method, "POST") ? HTTP_POST : HTTP_DELETE; r->token = token; r->body = body; r->content_len = r->body.size(); asked.push_back({id, r}); return 1;
}
EMSCRIPTEN_KEEPALIVE void chip_air(const char* from, const uint8_t* d, int n, int rssi) {
  if (!airIn) return; std::vector<uint8_t> b(sizeof(wifi_pkt_rx_ctrl_t) + 39 + n); ((wifi_promiscuous_pkt_t*)b.data())->rx_ctrl.rssi = rssi; memcpy(&b[b.size() - n], d, n); std::string m = unhexed(from); airIn((const uint8_t*)m.data(), &b[b.size() - n], n);
}
EMSCRIPTEN_KEEPALIVE const char* chip_tasks() { static std::string s; s.clear(); for (auto* t : tasks) if (!t->dead) s += t->name + "," + std::to_string(t->prio) + "," + (t->until == UINT64_MAX ? "waiting" : "sleeping") + "\n"; return s.c_str(); }
}
