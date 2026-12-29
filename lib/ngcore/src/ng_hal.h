#pragma once
// Everything the core needs from the outside world. The board, the simulator
// and the tests each implement this once; nothing else in ngcore touches hardware.
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace ng {

using Bytes = std::vector<uint8_t>;

struct Hal {
  virtual ~Hal() = default;

  // --- time ---
  virtual uint64_t ms() = 0;             // monotonic since boot
  virtual uint32_t epoch() = 0;          // UTC seconds, 0 while the clock is not set
  virtual void setEpoch(uint32_t) {}
  virtual void delayMs(uint32_t) = 0;
  virtual void random(uint8_t* out, size_t n) = 0;

  // --- wired sensors. Every call returns false on failure, never a fake value ---
  virtual int i2cChannels() { return 0; }
  virtual bool i2c(uint8_t ch, uint8_t addr, const uint8_t* w, size_t wn, uint8_t* r, size_t rn) { return false; }
  virtual int modbusBuses() { return 0; }
  // Sends a raw RTU frame and returns the number of bytes received (0 = no answer)
  virtual size_t modbus(uint8_t bus, uint32_t baud, char parity, const uint8_t* tx, size_t n, uint8_t* rx, size_t max) { return 0; }
  virtual int sensorPorts() { return 0; }
  // Where a person finds it on the board and which pin it is, for the web page: {"X5", "GPIO 1"}
  struct Place { std::string plug, pin; };
  virtual Place portPlace(uint8_t port) { return {}; }
  virtual Place i2cPlace(uint8_t ch) { return {}; }
  virtual Place modbusPlace(uint8_t bus) { return {}; }
  virtual Place outputPlace(uint8_t ch) { return {}; }
  virtual bool inputModes() { return false; }   // the sensor ports have a jumper for 0-10 V and 4-20 mA
  virtual bool analogMv(uint8_t port, float& mv) { return false; }
  virtual bool digital(uint8_t port, bool& level) { return false; }
  virtual bool pulses(uint8_t port, uint32_t& total) { return false; }
  virtual std::vector<uint64_t> oneWireScan(uint8_t port) { return {}; }
  virtual bool ds18b20(uint8_t port, uint64_t rom, float& c) { return false; }
  virtual bool dht(uint8_t port, int type, float& c, float& rh) { return false; }

  // --- outputs ---
  virtual int outputChannels() { return 0; }
  virtual std::string outputLabel(uint8_t ch) { return "Output " + std::to_string(ch + 1); }
  virtual bool outputDimmable(uint8_t ch) { return false; }
  virtual bool outputIsSignal(uint8_t ch) { return false; }    // a 0-10 V dimming output: sets the brightness of a lamp driver, cannot switch it off
  virtual bool outputPresent(uint8_t ch) { return true; }      // false: only newer versions of the board have it
  virtual void setOutput(uint8_t ch, float level) = 0;                // 0..1
  virtual bool outputCurrent(uint8_t ch, float& amps) { return false; }

  // --- wireless outputs. Neither may block; answers go to Wireless::relayReceived and httpDone ---
  virtual void relaySend(const std::string& mac, const Bytes& frame) {}
  virtual void httpCommand(const std::string& node, const std::string& url) {}

  // --- storage ---
  virtual bool readFile(const std::string& path, std::string& out) = 0;
  virtual bool writeFile(const std::string& path, const std::string& data) = 0;  // must be atomic
  virtual bool appendFile(const std::string& path, const std::string& data) = 0;
  virtual bool removeFile(const std::string& path) = 0;
  virtual std::vector<std::string> listFiles(const std::string& dir) = 0;        // names only

  // --- misc ---
  virtual void notify(const std::string& url, const std::string& json) {}        // must not block
  virtual void restart() {}
  virtual std::string fault() { return ""; }   // what is wrong with the board itself, in words for the user
  virtual void log(const char* msg) {}
};

}  // namespace ng
