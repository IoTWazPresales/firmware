#include "radio.h"
#include <NimBLEDevice.h>
#include <WiFi.h>
#include <esp_now.h>
#include "board_hal.h"
#include "gateway.h"
#include "ng_wireless.h"

using namespace ng;
namespace radio {
static Controller* ctl;

// ------------------------------------------------ our relay boards (ESP-NOW) ---
struct Air { uint8_t mac[6]; int8_t rssi; uint8_t n; uint8_t data[250]; };
static QueueHandle_t airQ;
static void onAir(const uint8_t* mac, const uint8_t* d, int n) {
  if (n < 12 || n > 250 || d[0] != 'N' || d[1] != 'G') return;
  Air a; memcpy(a.mac, mac, 6); a.n = n; memcpy(a.data, d, n); a.rssi = 0;
  // The bytes sit inside the received radio frame; the signal strength is in the header before it
  auto* p = (const wifi_promiscuous_pkt_t*)(d - 39 - sizeof(wifi_pkt_rx_ctrl_t)); a.rssi = p->rx_ctrl.rssi;
  xQueueSend(airQ, &a, 0);
}
static void airTask(void*) { Air a; for (;;) if (xQueueReceive(airQ, &a, portMAX_DELAY) == pdTRUE) ctl->wireless->relayReceived(hex(a.mac, 6), Bytes(a.data, a.data + a.n), a.rssi); }
static void sendAir(const std::string& to, const Bytes& f) {
  Bytes m; if (!unhex(to, m) || m.size() != 6) return;
  if (!esp_now_is_peer_exist(m.data())) {
    esp_now_peer_info_t p{}; memcpy(p.peer_addr, m.data(), 6); p.ifidx = WIFI_IF_STA;
    if (esp_now_add_peer(&p) != ESP_OK) { esp_now_peer_info_t old; if (esp_now_fetch_peer(true, &old) == ESP_OK) esp_now_del_peer(old.peer_addr); esp_now_add_peer(&p); }   // the radio remembers only 20
  }
  esp_now_send(m.data(), f.data(), f.size());
}

// -------------------------------------------------------------- Bluetooth ---
struct Adv { std::string mac, name, service; Bytes data; int rssi, company; };
static QueueHandle_t advQ;
class Heard : public NimBLEAdvertisedDeviceCallbacks {
  void onResult(NimBLEAdvertisedDevice* d) override {
    if (!d->haveManufacturerData() && !d->haveServiceData()) return;
    auto put = [&](Adv* a) { a->mac = hex((const uint8_t*)d->getAddress().getNative(), 6); std::string r; for (int i = 10; i >= 0; i -= 2) r += a->mac.substr(i, 2); a->mac = r; a->name = d->getName(); a->rssi = d->getRSSI(); if (xQueueSend(advQ, &a, 0) != pdTRUE) delete a; };
    if (d->haveManufacturerData()) { std::string m = d->getManufacturerData(); if (m.size() > 2) { auto* a = new Adv; a->company = (uint8_t)m[0] | (uint8_t)m[1] << 8; a->data.assign(m.begin() + 2, m.end()); put(a); } }
    if (d->haveServiceData()) { auto* a = new Adv; a->company = -1; std::string u = d->getServiceDataUUID().toString(); a->service = u.size() >= 6 && u[1] == 'x' ? u.substr(2, 4) : u; std::string s = d->getServiceData(); a->data.assign(s.begin(), s.end()); put(a); }
  }
};
static void advTask(void*) {
  for (;;) {
    Adv* a; if (xQueueReceive(advQ, &a, portMAX_DELAY) != pdTRUE) continue;
    Controller::RadioMeta m; m.name = a->name; m.rssi = a->rssi; m.company = a->company; m.service = a->service;
    ctl->ingest(Bus::Ble, a->mac, a->data, m);
    delete a;
  }
}

void begin(Controller& c) {
  ctl = &c;
  airQ = xQueueCreate(12, sizeof(Air));
  if (esp_now_init() == ESP_OK) { esp_now_set_wake_window(65535); esp_now_register_recv_cb(onAir); hal.onRelay = sendAir; xTaskCreatePinnedToCore(airTask, "relays", 6144, nullptr, 6, nullptr, 0); }
  advQ = xQueueCreate(24, sizeof(Adv*)); xTaskCreatePinnedToCore(advTask, "ble in", 6144, nullptr, 2, nullptr, 0);
  NimBLEDevice::init("");
  auto* s = NimBLEDevice::getScan();
  s->setAdvertisedDeviceCallbacks(new Heard, true); s->setMaxResults(0); s->setActiveScan(true); s->setInterval(320); s->setWindow(60);   // listens a fifth of the time, the rest is for Wi-Fi
  bool ble = s->start(0, nullptr, false);
  { std::lock_guard<std::recursive_mutex> g(c.mx); c.wireless->ble.ok = ble; if (!ble) c.wireless->ble.note = "Bluetooth did not start"; }
  gateway::begin(c);
}
}  // namespace radio
