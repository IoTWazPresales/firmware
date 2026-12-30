#pragma once
#include <Arduino.h>
#include <atomic>
#include <functional>
#include "board.h"
#include "ng_hal.h"

struct BoardHal : ng::Hal {
  void outputsOff();          // first thing at power-on
  bool begin();               // buses, clock and storage; false when the storage cannot be used
  std::atomic<uint8_t> expander{0xFF}; volatile bool expanderOk = false;
  volatile uint32_t beat = 0; // last sign of life from the sensor side
  void housekeeping();        // own task: everything on I2C that belongs to the board, so that the control step never waits for a bus
  void setExpander(int bit, bool on);
  std::function<void(const std::string& url, const std::string& json)> onNotify;
  std::function<void(const std::string& mac, const ng::Bytes&)> onRelay;
  std::function<void(const std::string& node, const std::string& url)> onHttp;
  volatile bool restartWanted = false;

  uint64_t ms() override { return esp_timer_get_time() / 1000; }
  uint32_t epoch() override;
  void setEpoch(uint32_t) override;
  void clockWasSet();         // copies the system clock to the battery-backed one
  void delayMs(uint32_t m) override { vTaskDelay(pdMS_TO_TICKS(m) + 1); }
  void random(uint8_t* o, size_t n) override { esp_fill_random(o, n); }

  int i2cChannels() override { return BOARD.i2cPorts; }
  bool i2c(uint8_t ch, uint8_t addr, const uint8_t* w, size_t wn, uint8_t* r, size_t rn) override;
  bool cardI2c(uint8_t addr, const uint8_t* w, size_t wn, uint8_t* r, size_t rn);   // on the gateway card
  int modbusBuses() override { return BOARD.rs485Count; }
  size_t modbus(uint8_t bus, uint32_t baud, char parity, const uint8_t* tx, size_t n, uint8_t* rx, size_t max) override;
  bool inputModes() override { return BOARD.inputModes; }
  int sensorPorts() override { return BOARD.portCount; }
  Place portPlace(uint8_t p) override { return {BOARD.port[p].plug, "GPIO " + std::to_string(BOARD.port[p].pin)}; }
  Place i2cPlace(uint8_t c) override { return {BOARD.i2cPlug[c], BOARD.mux ? "TCA9548A channel " + std::to_string(c) : "GPIO " + std::to_string(BOARD.sda) + "/" + std::to_string(BOARD.scl)}; }
  Place modbusPlace(uint8_t b) override { auto& r = BOARD.rs485[b]; return {r.plug, "GPIO " + std::to_string(r.tx) + "/" + std::to_string(r.rx) + "/" + std::to_string(r.de)}; }
  Place outputPlace(uint8_t c) override { auto& o = BOARD.out[c]; return {o.plug, o.dac ? "0-10 V" : o.expander ? "TCA9539 P0" + std::to_string(o.pin) : "GPIO " + std::to_string(o.pin)}; }
  bool analogMv(uint8_t port, float& mv) override;
  bool digital(uint8_t port, bool& level) override;
  bool pulses(uint8_t port, uint32_t& total) override;
  std::vector<uint64_t> oneWireScan(uint8_t port) override;
  bool ds18b20(uint8_t port, uint64_t rom, float& c) override;
  bool dht(uint8_t port, int type, float& c, float& rh) override;

  int outputChannels() override { return BOARD.outCount; }
  std::string outputLabel(uint8_t ch) override { return BOARD.out[ch].label; }
  bool outputDimmable(uint8_t ch) override { return ch < BOARD.outCount && (BOARD.out[ch].pwm || BOARD.out[ch].dac); }
  bool outputIsSignal(uint8_t ch) override { return ch < BOARD.outCount && BOARD.out[ch].dac; }
  bool outputPresent(uint8_t ch) override { return ch < BOARD.outCount && (!BOARD.out[ch].dac || _dacSeen); }
  void setOutput(uint8_t ch, float level) override;
  bool outputCurrent(uint8_t ch, float& amps) override;
  void relaySend(const std::string& mac, const ng::Bytes& f) override { if (onRelay) onRelay(mac, f); }
  void httpCommand(const std::string& node, const std::string& url) override { if (onHttp) onHttp(node, url); }

  bool readFile(const std::string& path, std::string& out) override;
  bool writeFile(const std::string& path, const std::string& data) override;
  bool appendFile(const std::string& path, const std::string& data) override;
  bool removeFile(const std::string& path) override;
  std::vector<std::string> listFiles(const std::string& dir) override;
  void notify(const std::string& url, const std::string& json) override { if (onNotify) onNotify(url, json); }
  void restart() override { restartWanted = true; }
  std::string fault() override;
  void log(const char* m) override { Serial.println(m); }

 private:
  enum Use : uint8_t { None, Analog, Digital, Pulse, Wire1 };
  Use _use[8] = {};
  float _level[10] = {};
  volatile bool _dacSeen = false, _dacWanted = false; int _dacFails = 0; uint32_t _dacAt = 0; uint16_t _dacSent[4] = {};
  void dimmers();
  int _busErrors = 0, _currentFails = 0;
  volatile float _amps[4] = {NAN, NAN, NAN, NAN}; volatile uint32_t _ampsAt[4] = {};
  uint32_t _muxDownAt = 0; bool _muxDown = false;
  TaskHandle_t _house = nullptr;
  bool measureCurrent(uint8_t ch, float& amps);
  bool writeExpander();
  void resetMux();
  bool muxed(uint8_t ch, uint8_t addr, const uint8_t* w, size_t wn, uint8_t* r, size_t rn);
  volatile int _expanderFails = 0;
  bool xfer(uint8_t addr, const uint8_t* w, size_t wn, uint8_t* r, size_t rn);   // takes no lock
  void recoverBus();
  void use(uint8_t port, Use u);
};
extern BoardHal hal;
