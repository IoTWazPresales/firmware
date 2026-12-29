// NeuroGrow controller. The decisions are made in lib/ngcore, which knows
// nothing about hardware and runs unchanged in the tests and the simulator.
//
//   control (core 1, highest)   once a second: rules, safety limits, outputs. Watched by the watchdog.
//   sensors (core 1)            reads one sensor after the other, may wait for slow ones
//   web server, radios (core 0) hand their results over through queues or the controller's lock
#include <Arduino.h>
#include <esp_ota_ops.h>
#include <esp_task_wdt.h>
#include "board_hal.h"
#include "gateway.h"
#include "net.h"
#include "radio.h"
#include "status_leds.h"

using namespace ng;
static Controller* ctl; static Api* api;
static volatile uint32_t controlTicks;

extern "C" bool verifyRollbackLater() { return true; }   // a new version has to prove itself first, see control()

extern const char fwTag[];   // net.cpp
static void control(void*) {
  esp_task_wdt_add(nullptr);
  TickType_t next = xTaskGetTickCount();
  bool proven = false;
  for (;;) {
    ctl->tick();
    leds::show(*ctl);
    controlTicks++;
    // A sensor bus that hangs for good cannot be repaired from outside: start again, outputs are off meanwhile
    if (millis() - hal.beat < 60000) esp_task_wdt_reset();
    if (!proven && controlTicks > 60 && (net::serving() || !net::hasRadio)) { proven = true; esp_ota_mark_app_valid_cancel_rollback(); }
    if (hal.restartWanted) { hal.outputsOff(); delay(800); esp_restart(); }
    // Always leave time for the others, however long this round took: they need the controller's lock
    if (xTaskGetTickCount() - next < pdMS_TO_TICKS(800)) { vTaskDelayUntil(&next, pdMS_TO_TICKS(1000)); }
    else { vTaskDelay(pdMS_TO_TICKS(250)); next = xTaskGetTickCount(); }
  }
}
static void sensors(void*) {
  for (;;) {
    hal.beat = millis();
    if (ctl->scanWanted()) ctl->runScan();
    if (!ctl->pollSensors()) delay(50); else delay(2);
  }
}
// Hold the button for ten seconds: forgets the accounts and the Wi-Fi, keeps the grow
static void button() {
  static uint32_t since; bool down = BOARD.button >= 0 && !digitalRead(BOARD.button);
  if (!down) { since = 0; return; }
  if (!since) since = millis();
  if (millis() - since > 10000) { Serial.println("Accounts and Wi-Fi forgotten"); hal.removeFile("/cfg/users.json"); hal.removeFile("/cfg/wifi.json"); hal.removeFile("/cfg/net.json"); since = 0; hal.restart(); }
}

static void say(const Response& r) {
#ifdef QEMU   // the emulator loses the interrupt that ordinary printing waits for
  ets_printf("%d ", r.code); for (char ch : r.body) ets_write_char_uart(ch); ets_printf("\n");
#else
  Serial.printf("%d ", r.code); Serial.println(r.body.c_str());
#endif
}
// The web API over the USB cable, for the workbench: <method> <path> [token or -] [json]
static void console() {
  static std::string line; static uint32_t last;
  if (!line.empty() && millis() - last > 5000) { ets_printf("? %u characters without an end\n", (unsigned)line.size()); line.clear(); }
  while (Serial.available()) {
    last = millis(); char ch = Serial.read(); if (ch == '\r') continue;
    if (ch != '\n') { if (line.size() < 4000) line += ch; continue; }
    size_t a = line.find(' '), b = line.find(' ', a + 1), c = line.find(' ', b + 1);
    if (a != std::string::npos) {
      Request q; q.method = line.substr(0, a); q.path = "/api/v1/" + line.substr(a + 1, b == std::string::npos ? b : b - a - 1); q.ip = "usb";
      if (b != std::string::npos) q.token = line.substr(b + 1, c == std::string::npos ? c : c - b - 1);
      if (c != std::string::npos) q.body = line.substr(c + 1);
      Response r = api->handle(q); say(r);
    }
    line.clear();
  }
}

SET_LOOP_TASK_STACK_SIZE(16384);   // the console answers whole API requests from this task
void setup() {
  hal.outputsOff();
  Serial.setRxBufferSize(2048);
  Serial.begin(115200);
  Serial.printf("\nNeuroGrow %s on %s\n%s\n", FW_VERSION, BOARD.name, fwTag);
  if (BOARD.button >= 0) pinMode(BOARD.button, INPUT_PULLUP);
  esp_task_wdt_init(20, true);
  bool storage = hal.begin();
  if (!storage) Serial.println("Storage failed, settings cannot be kept");
  ctl = new Controller(hal); ctl->begin();
  api = new Api(*ctl);
  api->systemInfo = net::info; api->platform = net::platform;
  hal.onNotify = [](const std::string& u, const std::string& j) { net::queueHttp(u, j, ""); };
  hal.onHttp = [](const std::string& n, const std::string& u) { net::queueHttp(u, "", n); };
#ifndef QEMU   // the emulator has no radio
  net::begin(*ctl, *api);
#endif
  hal.beat = millis();
  xTaskCreatePinnedToCore([](void*) { hal.housekeeping(); }, "board", 4096, nullptr, 8, nullptr, 1);
  xTaskCreatePinnedToCore(control, "control", 12288, nullptr, 10, nullptr, 1);
  xTaskCreatePinnedToCore(sensors, "sensors", 12288, nullptr, 4, nullptr, 1);
#ifndef QEMU
  radio::begin(*ctl);
#else
  gateway::begin(*ctl);   // with a stand-in for the card
#endif
  Serial.println("Ready");
}
void loop() {
#ifndef QEMU
  net::loop(); button();
#endif
  console(); delay(20);
}
