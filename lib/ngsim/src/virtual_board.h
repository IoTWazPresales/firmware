#pragma once
// A pretend v19 board in a pretend grow room. Sensors answer on the same buses
// with the same bytes as the real parts, so the real drivers are exercised.
#include <functional>
#include <map>
#include <memory>
#include <set>
#include "ng_wireless.h"

namespace ngsim {
using namespace ng;

struct Room {
  double air = 22, rh = 60, co2 = 420, soil[2] = {48, 52}, water = 20, par = 0, tank = 100, ph = 6.6;
  double outside = 18, outsideRh = 55;
  // What is plugged into the four outputs and two relays
  double light = 0, fan = 0, pump[2] = {0, 0}, heater = 0, phDown = 0;
};

class VirtualBoard : public Hal {
 public:
  VirtualBoard();
  // --- controls for tests and the simulator ---
  uint64_t now = 0;
  uint32_t clock = 1767225600;            // 2026-01-01 00:00 UTC, 0 = clock not set
  uint32_t bootEpochOffset = 0;
  Room room;
  std::set<std::string> dead;             // unplugged sensors: sht31 scd41 soil1 soil2 water npk leak
  bool leak = false, tankEmpty = false, pumpBlocked = false, shortCircuit = false;
  std::map<std::string, std::string> files;
  std::vector<float> level = std::vector<float>(10, 0);
  std::vector<std::string> notified;
  bool restarted = false, storageFull = false;
  bool plants = true;                     // false freezes the room, for exact tests
  void advance(uint32_t ms);              // moves time and the room forward

  uint64_t ms() override { return now; }
  uint32_t epoch() override { return clock ? clock + now / 1000 - bootEpochOffset : 0; }
  void setEpoch(uint32_t e) override { clock = e; bootEpochOffset = now / 1000; }
  void delayMs(uint32_t m) override { if (blockingDelays) advance(m); }
  bool blockingDelays = false;
  void random(uint8_t* o, size_t n) override;

  int i2cChannels() override { return 4; }
  bool i2c(uint8_t ch, uint8_t addr, const uint8_t* w, size_t wn, uint8_t* r, size_t rn) override;
  int modbusBuses() override { return 2; }
  size_t modbus(uint8_t bus, uint32_t baud, char parity, const uint8_t* tx, size_t n, uint8_t* rx, size_t max) override;
  bool inputModes() override { return modes; }
  bool modes = true; float fixedMv = -1;   // tests: every analog port reads this
  int sensorPorts() override { return 5; }
  bool analogMv(uint8_t port, float& mv) override;
  bool digital(uint8_t port, bool& l) override;
  bool pulses(uint8_t, uint32_t& t) override { t = _pulses; return true; }
  std::vector<uint64_t> oneWireScan(uint8_t port) override;
  bool ds18b20(uint8_t port, uint64_t rom, float& c) override;

  int outputChannels() override { return 10; }
  bool outputIsSignal(uint8_t ch) override { return ch > 5; }
  std::string outputLabel(uint8_t ch) override { return ch < 4 ? "Output " + std::to_string(ch + 1) : ch < 6 ? "Relay " + std::to_string(ch - 3) : "Dimmer " + std::to_string(ch - 5); }
  bool outputDimmable(uint8_t ch) override { return ch < 4 || ch > 5; }
  void setOutput(uint8_t ch, float l) override { if (ch < 10) level[ch] = l; }
  bool outputCurrent(uint8_t ch, float& a) override;
  void relaySend(const std::string& mac, const Bytes& f) override { if (!relayDown && (mac == RELAY_MAC || mac == MAC_ALL)) _toRelay.push_back(f); }
  void httpCommand(const std::string& node, const std::string& url) override { http.push_back({node, url}); }

  // --- a wireless relay board and a LoRaWAN soil sensor, speaking the real protocols ---
  static constexpr const char* RELAY_MAC = "A0B1C2D3E4F5";
  static constexpr const char* LORA_EUI = "A84041000181C0DE";
  static constexpr const char* LORA_KEY = "2B7E151628AED2A6ABF7158809CF4F3C";
  bool relayDown = false, loraOff = false;
  std::unique_ptr<RelayNode> relayBoard;
  std::vector<std::pair<std::string, std::string>> http;
  void pressPairButton() { relayBoard->startPairing(now); }
  void pump(Wireless& w);                 // delivers everything that is in the air

  bool readFile(const std::string& p, std::string& o) override { auto i = files.find(p); if (i == files.end()) return false; o = i->second; return true; }
  bool writeFile(const std::string& p, const std::string& d) override { if (storageFull) return false; files[p] = d; return true; }
  bool appendFile(const std::string& p, const std::string& d) override { if (storageFull) return false; files[p] += d; return true; }
  bool removeFile(const std::string& p) override { return files.erase(p) > 0; }
  std::vector<std::string> listFiles(const std::string& d) override;
  void notify(const std::string&, const std::string& j) override { notified.push_back(j); }
  void restart() override { restarted = true; }

 private:
  void step(double s);
  std::map<uint16_t, uint8_t> _lastCmd;
  std::map<uint16_t, Bytes> _reply;
  double _flow = 0; uint32_t _pulses = 0; uint32_t _seed = 12345;
  double noise(double a);
  std::vector<Bytes> _toRelay, _fromRelay;
  struct { bool joined = false; uint16_t nonce = 0; uint32_t addr = 0, up = 0; Bytes nwk, app; uint64_t next = 5000; } _lora;
  void relayBoot();
};
constexpr uint64_t WATER_ROM = 0x3C01B5569A0AFF28ull;
}  // namespace ngsim
