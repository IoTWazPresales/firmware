// Runs the SX1302 LoRaWAN gateway card. The radio work is in lib/nggateway and lib/sx1302, this file connects it to the board.
#include "gateway.h"
#include <SPI.h>
#include "board_hal.h"
#include "ng_gateway.h"
#include "sx1302_port.h"
#ifdef QEMU
#include "fake_sx1302.h"
#endif

using namespace ng;
namespace gateway {
static Gateway gw;
static SPIClass bus(FSPI);
static float cardTemp = 25; static uint32_t tempAt;

static int spi(const uint8_t* tx, uint8_t* rx, size_t n) {
#ifdef QEMU
  static FakeSx1302 card; return card.spi(tx, rx, n);
#else
  bus.beginTransaction(SPISettings(4000000, MSBFIRST, SPI_MODE0));
  digitalWrite(BOARD.lora.cs, LOW); bus.transferBytes(tx, rx, n); digitalWrite(BOARD.lora.cs, HIGH);
  bus.endTransaction();
  return 0;
#endif
}
static void waitUs(uint32_t us) { if (us >= 2000) vTaskDelay(pdMS_TO_TICKS((us + 999) / 1000) + 1); else delayMicroseconds(us); }
// STTS751 on the card, on the multiplexer channel behind the four sensor connectors
static float temperature() {
  if (!tempAt || millis() - tempAt > 30000) {
    tempAt = millis() | 1; uint8_t reg = 0, hi, lo = 0; float t;
    if (hal.cardI2c(0x39, &reg, 1, &hi, 1)) { reg = 2; hal.cardI2c(0x39, &reg, 1, &lo, 1); t = (int8_t)hi + lo / 256.0f; if (t > -40 && t < 110) cardTemp = t; }
  }
  return cardTemp;
}
static void power(bool on) {
  digitalWrite(BOARD.lora.reset, HIGH);                    // this card is in reset while the line is high
  hal.setExpander(BOARD.lora.powerExp, on); delay(on ? 100 : 500);
  if (on) { delay(20); digitalWrite(BOARD.lora.reset, LOW); delay(50); }
}
static void task(void* arg) {
  auto& c = *(Controller*)arg; auto& radio = c.wireless->loraRadio;
  auto say = [&](bool ok, const std::string& note) { std::lock_guard<std::recursive_mutex> g(c.mx); radio.ok = ok; radio.note = note; };
  uint32_t pause = 5000; bool told = false;
  for (;;) {
    std::string err; power(true);
    if (gw.start(err)) {
      say(true, "Listening on eight channels (EU868)"); hal.setExpander(2, true); hal.log("LoRaWAN gateway started"); told = false;
      uint32_t since = millis();
      while (gw.poll(*c.wireless, hal.ms())) { delay(10); if (millis() - since > 600000) pause = 5000; }
      err = "The gateway card stopped answering and is being restarted";
    }
    hal.setExpander(2, false); power(false); say(false, err);
    if (!told) { hal.log(err.c_str()); told = true; }
    delay(pause); pause = std::min<uint32_t>(pause * 2, 300000);   // a slot can stay empty for good
  }
}
void begin(Controller& c) {
  if (BOARD.lora.cs < 0) return;
  c.wireless->loraRadio.note = "Starting";
  pinMode(BOARD.lora.reset, OUTPUT); digitalWrite(BOARD.lora.reset, HIGH);
  pinMode(BOARD.lora.cs, OUTPUT); digitalWrite(BOARD.lora.cs, HIGH);
#ifndef QEMU
  bus.begin(BOARD.lora.sck, BOARD.lora.miso, BOARD.lora.mosi, -1);
#endif
  sx1302_port.spi = spi; sx1302_port.wait_us = waitUs; sx1302_port.temperature = temperature;
  xTaskCreatePinnedToCore(task, "gateway", 10240, &c, 6, nullptr, 0);
}
}  // namespace gateway
