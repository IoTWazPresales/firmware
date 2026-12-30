// Program for a wireless relay board. All decisions are made by the NeuroGrow controller; this board
// obeys signed messages and switches everything off when the controller has been silent for its time limit.
//
// First use: the light blinks fast, choose "Pair a relay board" under System in the app. Hold the button for 3 seconds to pair
// again, for example with another controller. Pins and number of relays are set in platformio.ini.
#include <Arduino.h>
#include <Preferences.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_task_wdt.h>
#include <esp_wifi.h>
#include "ng_util.h"
#include "ng_relay.h"

using namespace ng;
static const int PINS[] = {RELAY_PINS};
static constexpr int N = sizeof PINS / sizeof PINS[0];
#ifndef RELAY_ACTIVE_LOW
#define RELAY_ACTIVE_LOW 0
#endif
#ifndef LED_PIN
#define LED_PIN -1
#endif
#ifndef LED_ACTIVE_LOW
#define LED_ACTIVE_LOW 0
#endif
#ifdef INPUT_PINS
static const int INPUTS[] = {INPUT_PINS};      // low while the switch is closed
#endif
#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
#define NEW_ARDUINO 1
#endif

struct Air { uint8_t mac[6]; uint8_t n; uint8_t data[250]; };
static QueueHandle_t airQ;
static volatile bool heard;                    // the gateway confirmed a message: this is its radio channel
static Preferences store;
static RelayNode* node;
static int channel = 1;

static void tune(int ch) { channel = ch; esp_wifi_set_channel(ch, WIFI_SECOND_CHAN_NONE); }
static void send(const Mac& to, const Bytes& f) {
  Bytes m; if (!unhex(to, m) || m.size() != 6) return;
  if (!esp_now_is_peer_exist(m.data())) { esp_now_peer_info_t p{}; memcpy(p.peer_addr, m.data(), 6); p.ifidx = WIFI_IF_STA; esp_now_add_peer(&p); }
  esp_now_send(m.data(), f.data(), f.size());
}
static void set(int i, float level) { digitalWrite(PINS[i], (level >= 0.5f) != (RELAY_ACTIVE_LOW != 0)); }

static void received(const uint8_t* mac, const uint8_t* d, int n) { if (n < 1 || n > 250) return; Air a; memcpy(a.mac, mac, 6); a.n = n; memcpy(a.data, d, n); xQueueSend(airQ, &a, 0); }
static void delivered(const uint8_t* mac, bool ok) { if (mac[0] != 0xFF && ok) heard = true; }
static void readInputs() {
#ifdef INPUT_PINS
  static uint8_t same[sizeof INPUTS / sizeof INPUTS[0]]; static uint8_t last[sizeof same];
  for (size_t i = 0; i < sizeof same; i++) {
    uint8_t on = !digitalRead(INPUTS[i]);
    if (on != last[i]) { last[i] = on; same[i] = 0; }
    if (same[i] < 10 && ++same[i] == 10) node->input(i, on);   // steady for 50 ms: switches bounce
  }
#endif
}

void setup() {
  for (int i = 0; i < N; i++) { digitalWrite(PINS[i], RELAY_ACTIVE_LOW); pinMode(PINS[i], OUTPUT); set(i, 0); }
  if (LED_PIN >= 0) pinMode(LED_PIN, OUTPUT);
  pinMode(BUTTON_PIN, INPUT_PULLUP);
#ifdef INPUT_PINS
  for (int p : INPUTS) pinMode(p, INPUT_PULLUP);
#endif
  Serial.begin(115200);
#ifdef NEW_ARDUINO
  esp_task_wdt_config_t dog = {.timeout_ms = 10000, .idle_core_mask = 0, .trigger_panic = true};
  if (esp_task_wdt_reconfigure(&dog) != ESP_OK) esp_task_wdt_init(&dog);
#else
  esp_task_wdt_init(10, true);
#endif
  esp_task_wdt_add(nullptr);
  store.begin("pair");
  airQ = xQueueCreate(8, sizeof(Air));
  WiFi.persistent(false); WiFi.mode(WIFI_STA); WiFi.disconnect(); esp_wifi_set_ps(WIFI_PS_NONE);
  esp_now_init();
#ifdef NEW_ARDUINO
  esp_now_register_recv_cb([](const esp_now_recv_info_t* from, const uint8_t* d, int n) { received(from->src_addr, d, n); });
  esp_now_register_send_cb([](const wifi_tx_info_t* to, esp_now_send_status_t s) { delivered(to->des_addr, s == ESP_NOW_SEND_SUCCESS); });
#else
  esp_now_register_recv_cb(received);
  esp_now_register_send_cb([](const uint8_t* mac, esp_now_send_status_t s) { delivered(mac, s == ESP_NOW_SEND_SUCCESS); });
#endif
  RelayNode::Io io;
  io.send = send; io.set = set;
  io.remember = [](const std::string& g, const Bytes& k) { store.putString("gw", g.c_str()); store.putBytes("key", k.data(), k.size()); store.putInt("ch", channel); Serial.printf("Paired with %s\n", g.c_str()); };
  node = new RelayNode(N, esp_random(), io);
  node->gateway = store.getString("gw", "").c_str(); uint8_t k[16];
  if (store.getBytes("key", k, 16) == 16) node->key.assign(k, k + 16);
  tune(constrain(store.getInt("ch", 1), 1, 13));
  Serial.printf("NeuroGrow relay board, %d relays, %s\n", N, WiFi.macAddress().c_str());
  if (node->key.empty()) node->startPairing(millis());
}

void loop() {
  static uint32_t hopped, lastHeard, down; static bool held;
  esp_task_wdt_reset();
  uint32_t now = millis();
  uint64_t t = esp_timer_get_time() / 1000;
  Air a; while (xQueueReceive(airQ, &a, 0) == pdTRUE) { node->received(hex(a.mac, 6), Bytes(a.data, a.data + a.n), t); }
  if (heard) { heard = false; if (now - lastHeard > 60000 && channel != store.getInt("ch", 0)) store.putInt("ch", channel); lastHeard = now; }
  // The controller follows the channel of the home Wi-Fi. Nobody confirms our messages here: try the next one
  bool lost = node->pairing(t) || !lastHeard || now - lastHeard > 16000;
  if (lost && now - hopped > 1100) { hopped = now; tune(channel % 13 + 1); node->sendSoon(); }
  readInputs();
  node->tick(t);
  if (digitalRead(BUTTON_PIN)) { down = now; held = false; }
  else if (now - down > 3000 && !held) { held = true; node->startPairing(t); Serial.println("Ready to pair"); }
  if (node->key.empty() && !node->pairing(t)) node->startPairing(t);
  if (LED_PIN >= 0) digitalWrite(LED_PIN, (LED_ACTIVE_LOW != 0) != (bool)(node->pairing(t) ? now / 125 % 2 : node->inContact(t) ? HIGH : now / 1000 % 2));
  delay(5);
}
