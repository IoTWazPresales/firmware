#pragma once
// The parts of the ESP32 framework the firmware uses, for the board simulator. The program itself
// (src/, lib/, relay_board/) is compiled unchanged: this file and chip.cpp stand in for the processor,
// and world.js stands in for everything that is soldered or plugged to its pins.
#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <sys/time.h>
#include <time.h>
#include <vector>
#undef ESP_OK

// ---------------------------------------------------------------- the chip ---
namespace chip {
uint64_t us();                                        // since power-on
void wait(uint64_t until, std::function<bool()> ready = {});   // lets the other tasks run
void spend(uint32_t us);                              // busy for a while, nobody else runs
std::string ask(const char* what, const std::string& arg = "");   // a question to the world outside
struct Mutex { void* owner = nullptr; int depth = 0; void lock(); bool try_lock(); void unlock(); };
}
namespace std { struct ng_mutex : chip::Mutex {}; struct ng_recursive_mutex : chip::Mutex {}; }
#define recursive_mutex ng_recursive_mutex            // locks that know about the simulated tasks
#define mutex ng_mutex

#define IRAM_ATTR
#define HIGH 1
#define LOW 0
#define INPUT 1
#define OUTPUT 3
#define INPUT_PULLUP 5
#define OUTPUT_OPEN_DRAIN 0x13
#define FALLING 2
#define MSBFIRST 1
#define constrain(v, a, b) ((v) < (a) ? (a) : (v) > (b) ? (b) : (v))
typedef int esp_err_t;
constexpr int ESP_OK = 0, ESP_FAIL = -1;
constexpr int ADC_11db = 3;

void pinMode(int pin, int mode); void digitalWrite(int pin, int level); int digitalRead(int pin);
void ledcSetup(int ch, int hz, int bits); void ledcAttachPin(int pin, int ch); void ledcWrite(int ch, uint32_t duty);
uint32_t analogReadMilliVolts(int pin); void analogSetAttenuation(int);
void attachInterruptArg(int pin, void (*f)(void*), void* arg, int mode); void detachInterrupt(int pin);
uint32_t millis(); uint32_t micros(); void delay(uint32_t ms); void delayMicroseconds(uint32_t us);
extern "C" size_t strlcpy(char*, const char*, size_t);

enum gpio_num_t : int {}; constexpr int GPIO_DRIVE_CAP_3 = 3; inline int gpio_set_drive_capability(gpio_num_t, int) { return 0; }

struct String : std::string {
  using std::string::string; String() = default; String(const std::string& s) : std::string(s) {} explicit String(int v) : std::string(std::to_string(v)) {}
};
struct IPAddress {
  uint8_t b[4] = {};
  IPAddress() = default; IPAddress(uint8_t a, uint8_t c, uint8_t d, uint8_t e) : b{a, c, d, e} {} explicit IPAddress(uint32_t v) { memcpy(b, &v, 4); }
  bool fromString(const char* s) { unsigned v[4]; char x; if (sscanf(s, "%u.%u.%u.%u%c", v, v + 1, v + 2, v + 3, &x) != 4) return false; for (int i = 0; i < 4; i++) { if (v[i] > 255) return false; b[i] = v[i]; } return true; }
  String toString() const { char t[20]; snprintf(t, sizeof t, "%u.%u.%u.%u", b[0], b[1], b[2], b[3]); return String(t); }
  bool set() const { return b[0] | b[1] | b[2] | b[3]; }
};

#define SERIAL_8N1 0x800001c
#define SERIAL_8E1 0x800001e
#define SERIAL_8O1 0x800001f
struct HardwareSerial {
  int n; uint32_t baud = 0; int mode = SERIAL_8N1, tx = -1; std::vector<std::pair<uint64_t, uint8_t>> in; uint64_t sentAt = 0;
  explicit HardwareSerial(int i) : n(i) {}
  void setRxBufferSize(int) {} void begin(uint32_t b, int m = SERIAL_8N1, int rxPin = -1, int txPin = -1) { baud = b; mode = m; if (txPin >= 0) tx = txPin; }
  void end() { baud = 0; } int available(); int read(); size_t write(const uint8_t* d, size_t k);
  void print(const char* s); void println(const char* s = "") { print(s); print("\n"); } void println(const String& s) { println(s.c_str()); }
  void printf(const char* f, ...) __attribute__((format(printf, 2, 3)));
};
extern HardwareSerial Serial, Serial1, Serial2;
void ets_printf(const char* f, ...);
typedef int uart_port_t;
#define UART_PIN_NO_CHANGE -1
#define UART_MODE_RS485_HALF_DUPLEX 1
inline int uart_set_pin(uart_port_t, int, int, int, int) { return 0; } inline int uart_set_mode(uart_port_t, int) { return 0; } inline int uart_flush_input(uart_port_t) { return 0; }
int uart_wait_tx_done(uart_port_t u, uint32_t ticks);

struct TwoWire {
  uint8_t addr = 0; std::vector<uint8_t> out, in; size_t at = 0; bool up = false; uint32_t hz = 100000;
  bool begin(int, int, uint32_t f) { up = true; hz = f; return true; } void end() { up = false; } void setTimeOut(int) {}
  void beginTransmission(uint8_t a) { addr = a; out.clear(); } size_t write(const uint8_t* d, size_t n) { out.insert(out.end(), d, d + n); return n; }
  int endTransmission(bool = true); int requestFrom(int a, int n); int read() { return at < in.size() ? in[at++] : -1; }
};
extern TwoWire Wire;
#define FSPI 0
#define SPI_MODE0 0
struct SPISettings { SPISettings(int, int, int) {} };
struct SPIClass { SPIClass(int) {} void begin(int, int, int, int) {} void beginTransaction(SPISettings) {} void endTransaction() {} void transferBytes(const uint8_t* tx, uint8_t* rx, size_t n); };
struct OneWire {
  int pin; int next = 0; explicit OneWire(int p) : pin(p) {}
  bool reset(); void write(uint8_t b, int power = 0); uint8_t read(); void select(const uint8_t rom[8]) { write(0x55); for (int i = 0; i < 8; i++) write(rom[i]); } void skip() { write(0xCC); } bool search(uint8_t* a);
  static uint8_t crc8(const uint8_t* d, uint8_t n);
};
#define NEO_GRB 0
#define NEO_KHZ800 0
struct Adafruit_NeoPixel { std::vector<uint32_t> px; Adafruit_NeoPixel(int n, int, int) : px(n) {} void begin() {} void setPixelColor(int i, uint32_t c) { px[i] = c; } void show(); };

// --------------------------------------------------------------- FreeRTOS ---
typedef struct chip_task* TaskHandle_t; typedef struct chip_queue* QueueHandle_t; typedef uint32_t TickType_t; typedef int BaseType_t; typedef void (*TaskFunction_t)(void*);
#define pdTRUE 1
#define pdFALSE 0
#define portMAX_DELAY 0xFFFFFFFFu
#define pdMS_TO_TICKS(m) ((TickType_t)(m))
struct portMUX_TYPE {};
#define portMUX_INITIALIZER_UNLOCKED {}
#define portENTER_CRITICAL(m) ((void)(m))
#define portEXIT_CRITICAL(m) ((void)(m))
int xTaskCreatePinnedToCore(TaskFunction_t f, const char* name, uint32_t stack, void* arg, int prio, TaskHandle_t* h, int core);
void vTaskDelay(TickType_t t); void vTaskDelayUntil(TickType_t* last, TickType_t t); TickType_t xTaskGetTickCount(); TaskHandle_t xTaskGetCurrentTaskHandle();
void xTaskNotifyGive(TaskHandle_t t); uint32_t ulTaskNotifyTake(int clear, TickType_t t);
QueueHandle_t xQueueCreate(int n, int size); int xQueueSend(QueueHandle_t q, const void* item, TickType_t t); int xQueueReceive(QueueHandle_t q, void* item, TickType_t t);

// -------------------------------------------------------------------- ESP ---
int64_t esp_timer_get_time(); void esp_fill_random(void* o, size_t n); uint32_t esp_random(); [[noreturn]] void esp_restart(); int esp_reset_reason();
int esp_task_wdt_init(uint32_t s, bool panic); int esp_task_wdt_add(TaskHandle_t); int esp_task_wdt_reset();
#define SET_LOOP_TASK_STACK_SIZE(n)
#define ESP_MAC_WIFI_STA 0
int esp_read_mac(uint8_t* m, int);
#define MALLOC_CAP_8BIT 0
inline size_t heap_caps_get_largest_free_block(int) { return 2000000; }
struct EspClass {
  uint32_t getFreeHeap() { return 182000; } uint32_t getMinFreeHeap() { return 150000; } uint32_t getPsramSize() { return 2097152; } uint32_t getFreePsram() { return 1900000; } uint32_t getMaxAllocHeap() { return 110000; }
  const char* getChipModel() { return "ESP32-S3"; } uint32_t getCpuFreqMHz() { return 240; } const char* getSdkVersion() { return "simulated"; } uint32_t getFlashChipSize() { return 16777216; } uint32_t getFlashChipSpeed() { return 80000000; }
};
extern EspClass ESP;
struct LittleFSClass { bool begin(bool, const char*, int, const char*) { return true; } size_t usedBytes(); size_t totalBytes() { return 10158080; } };
extern LittleFSClass LittleFS;
struct esp_partition_t { uint32_t address; size_t size; }; struct esp_partition_pos_t { uint32_t offset, size; }; struct esp_image_metadata_t { uint32_t image_len; };
inline const esp_partition_t* chipApp() { static esp_partition_t p{0x10000, 3145728}; return &p; } inline int esp_image_get_metadata(const esp_partition_pos_t*, esp_image_metadata_t* m) { m->image_len = 1850000; return 0; }
 typedef int esp_ota_handle_t;      // no firmware update inside the simulator
#define OTA_WITH_SEQUENTIAL_WRITES 0
inline const esp_partition_t* esp_ota_get_next_update_partition(const esp_partition_t*) { return chipApp(); } inline const esp_partition_t* esp_ota_get_boot_partition() { return nullptr; } inline const esp_partition_t* esp_ota_get_running_partition() { return chipApp(); }
inline int esp_ota_set_boot_partition(const esp_partition_t*) { return -1; } inline int esp_partition_read(const esp_partition_t*, size_t, void*, size_t) { return -1; } inline int esp_ota_begin(const esp_partition_t*, int, esp_ota_handle_t*) { return -1; }
inline int esp_ota_write(esp_ota_handle_t, const void*, size_t) { return -1; } inline int esp_ota_end(esp_ota_handle_t) { return -1; } inline int esp_ota_abort(esp_ota_handle_t) { return 0; } inline int esp_ota_mark_app_valid_cancel_rollback() { return 0; }
struct Preferences {                                  // small settings of the relay board
  std::map<std::string, std::string> v; std::string file; void begin(const char* n); void save();
  String getString(const char* k, const char* d) { return v.count(k) ? String(v[k]) : String(d); } int getInt(const char* k, int d) { return v.count(k) ? atoi(v[k].c_str()) : d; }
  size_t getBytes(const char* k, void* o, size_t n) { if (!v.count(k)) return 0; n = std::min(n, v[k].size()); memcpy(o, v[k].data(), n); return n; }
  void putString(const char* k, const char* s) { v[k] = s; save(); } void putInt(const char* k, int i) { v[k] = std::to_string(i); save(); } void putBytes(const char* k, const void* d, size_t n) { v[k].assign((const char*)d, n); save(); }
};

// ------------------------------------------------------------------ Wi-Fi ---
enum { WIFI_STA = 1, WIFI_AP_STA = 3, WIFI_SCAN_RUNNING = -1, WIFI_AUTH_OPEN = 0, WL_NO_SSID_AVAIL = 1, WL_CONNECTED = 3, WL_CONNECT_FAILED = 4, WL_DISCONNECTED = 6, WIFI_IF_STA = 0, WIFI_PS_NONE = 0, WIFI_SECOND_CHAN_NONE = 0 };
struct WiFiClass {
  void persistent(bool) {} void setAutoReconnect(bool) {} void setSleep(bool) {} void setHostname(const char* h) { host = h; } void mode(int m);
  void begin(const char* s, const char* p); void disconnect(bool = false); void config(IPAddress i, IPAddress g, IPAddress m, IPAddress d = {}, IPAddress d2 = {}) { fixed[0] = i; fixed[1] = g; fixed[2] = m; fixed[3] = d; fixed[4] = d2; }
  bool isConnected() { return state == WL_CONNECTED; } int status() { return state; }
  String SSID() { return ssid; } int RSSI(); String BSSIDstr() { return bssid; } int channel() { return ch; } IPAddress localIP() { return now[0]; } IPAddress gatewayIP() { return now[1]; } IPAddress subnetMask() { return now[2]; } IPAddress dnsIP(int i) { return now[3 + i]; }
  String macAddress(); String softAPmacAddress();
  void scanNetworks(bool); int scanComplete() { return scan; } void scanDelete() { scan = -2; nets.clear(); } String SSID(int i) { return nets[i].ssid; } int RSSI(int i) { return nets[i].rssi; } String BSSIDstr(int i) { return nets[i].bssid; } int channel(int i) { return nets[i].ch; } int encryptionType(int i) { return nets[i].sec; }
  bool softAP(const char* s, const char* p, int c, bool hidden, int max); void softAPConfig(IPAddress i, IPAddress, IPAddress) { apIp = i; tell(); } IPAddress softAPIP() { return apIp; } void softAPdisconnect(bool); int softAPgetStationNum();
  void tick(); void tell();                           // once in a while: is the router still there?
  struct Net { String ssid, bssid; int rssi, ch, sec; }; std::vector<Net> nets; int scan = -2, state = WL_DISCONNECTED, ch = 1; uint64_t joinAt = 0, scanAt = 0, checkAt = 0;
  String ssid, pass, bssid, host, apSsid, apPass; bool ap = false; int apCh = 1; IPAddress fixed[5], now[5], apIp{192, 168, 4, 1};
};
extern WiFiClass WiFi;
int esp_wifi_set_channel(int c, int); inline int esp_wifi_set_ps(int) { return 0; }
struct WiFiClient {}; struct WiFiClientSecure : WiFiClient { void setCACertBundle(const uint8_t*) {} };
struct HTTPClient { String url; void setConnectTimeout(int) {} void setTimeout(int) {} bool begin(WiFiClient&, const char* u) { url = u; return true; } int GET() { return go(""); } int POST(const char* b) { return go(b); } void addHeader(const char*, const char*) {} void end() {} int go(const char* body); };
enum class DNSReplyCode { NoError }; struct DNSServer { void setErrorReplyCode(DNSReplyCode) {} void start(int, const char*, IPAddress) {} void stop() {} void processNextRequest() {} };
struct MDNSClass { void end() {} bool begin(const char*) { return true; } void addService(const char*, const char*, int) {} }; extern MDNSClass MDNS;
struct OtaClass { void end() {} void setPort(int) {} void setPassword(const char*) {} void setHostname(const char*) {} void setMdnsEnabled(bool) {} void setRebootOnSuccess(bool) {} void onEnd(std::function<void()>) {} void begin() {} void handle() {} }; extern OtaClass ArduinoOTA;
#define SNTP_OPMODE_POLL 0
typedef void (*sntp_cb)(timeval*); bool sntp_enabled(); void sntp_stop(); void sntp_init(); inline void sntp_setoperatingmode(int) {} inline void sntp_setservername(int, char*) {} void sntp_set_time_sync_notification_cb(sntp_cb f);

// ESP-NOW
struct wifi_pkt_rx_ctrl_t { int8_t rssi; uint8_t rest[39]; }; struct wifi_promiscuous_pkt_t { wifi_pkt_rx_ctrl_t rx_ctrl; uint8_t payload[1]; };
struct esp_now_peer_info_t { uint8_t peer_addr[6]; int ifidx; }; enum esp_now_send_status_t { ESP_NOW_SEND_SUCCESS, ESP_NOW_SEND_FAIL };
int esp_now_init(); inline int esp_now_set_wake_window(int) { return 0; } void esp_now_register_recv_cb(void (*f)(const uint8_t*, const uint8_t*, int)); void esp_now_register_send_cb(void (*f)(const uint8_t*, esp_now_send_status_t));
inline bool esp_now_is_peer_exist(const uint8_t*) { return true; } inline int esp_now_add_peer(const esp_now_peer_info_t*) { return 0; } inline int esp_now_fetch_peer(bool, esp_now_peer_info_t*) { return -1; } inline int esp_now_del_peer(const uint8_t*) { return 0; }
int esp_now_send(const uint8_t* mac, const uint8_t* d, size_t n);

// Bluetooth
struct NimBLEAddress { uint8_t a[6]; const uint8_t* getNative() const { return a; } }; struct NimBLEUUID { std::string s; std::string toString() const { return s; } };
struct NimBLEAdvertisedDevice { NimBLEAddress addr; std::string name, maker, service, data; int rssi; bool haveManufacturerData() { return !maker.empty(); } bool haveServiceData() { return !data.empty(); } NimBLEAddress getAddress() { return addr; } std::string getName() { return name; } int getRSSI() { return rssi; } std::string getManufacturerData() { return maker; } NimBLEUUID getServiceDataUUID() { return {service}; } std::string getServiceData() { return data; } };
struct NimBLEAdvertisedDeviceCallbacks { virtual ~NimBLEAdvertisedDeviceCallbacks() = default; virtual void onResult(NimBLEAdvertisedDevice*) = 0; };
struct NimBLEScan { NimBLEAdvertisedDeviceCallbacks* cb = nullptr; bool on = false; void setAdvertisedDeviceCallbacks(NimBLEAdvertisedDeviceCallbacks* c, bool) { cb = c; } void setMaxResults(int) {} void setActiveScan(bool) {} void setInterval(int) {} void setWindow(int) {} bool start(int, void*, bool) { return on = true; } };
struct NimBLEDevice { static void init(const char*) {} static NimBLEScan* getScan() { static NimBLEScan s; return &s; } };

// Web server
enum { HTTP_GET = 1, HTTP_POST = 3, HTTP_DELETE = 0, HTTPD_SOCK_ERR_TIMEOUT = -3 };
struct httpd_req_t { char uri[2048]; int method; size_t content_len; std::string body, token, type, status, out; size_t got; };
struct httpd_uri_t { const char* uri; int method; esp_err_t (*handler)(httpd_req_t*); void* user_ctx; }; typedef void* httpd_handle_t; typedef bool (*httpd_uri_match_func_t)(const char*, const char*, size_t);
struct httpd_config_t { int stack_size; httpd_uri_match_func_t uri_match_fn; bool lru_purge_enable; int max_open_sockets, core_id, task_priority, recv_wait_timeout, send_wait_timeout; };
#define HTTPD_DEFAULT_CONFIG() httpd_config_t{}
inline bool httpd_uri_match_wildcard(const char*, const char*, size_t) { return true; }
int httpd_start(httpd_handle_t* h, const httpd_config_t* c); int httpd_register_uri_handler(httpd_handle_t, const httpd_uri_t* u);
size_t httpd_req_get_hdr_value_len(httpd_req_t* r, const char* n); int httpd_req_get_hdr_value_str(httpd_req_t* r, const char* n, char* o, size_t l); int httpd_req_recv(httpd_req_t* r, char* b, size_t n); inline int httpd_req_to_sockfd(httpd_req_t*) { return -1; }
int httpd_resp_send(httpd_req_t* r, const char* b, long n); int httpd_resp_send_chunk(httpd_req_t* r, const char* b, long n); int httpd_resp_set_hdr(httpd_req_t*, const char*, const char*); int httpd_resp_set_status(httpd_req_t* r, const char* s); int httpd_resp_set_type(httpd_req_t* r, const char* t);
