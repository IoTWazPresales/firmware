#pragma once
// A driver describes a sensor in data instead of code, so new sensors can be
// added from the web page. docs/DRIVERS.md explains the format.
#include <map>
#include <memory>
#include <string>
#include <vector>
#include "ng_hal.h"
#include "ng_util.h"

namespace ng {

enum class Bus { I2C, Modbus, Analog, Digital, Pulse, OneWire, Dht, LoRaWAN, Ble, Push };
const char* busName(Bus);
bool parseBus(const std::string&, Bus&);
inline bool isWireless(Bus b) { return b == Bus::LoRaWAN || b == Bus::Ble || b == Bus::Push; }

struct Step {
  enum Kind { Write, Read, Delay, Regs, WaitBit } kind = Delay;
  Bytes data;           // Write: bytes to send. Read: optional register prefix
  uint16_t count = 0;   // Read: bytes, Regs: registers
  uint16_t ms = 0;
  uint8_t fn = 3;       // Modbus function
  uint16_t reg = 0;
  bool crc8 = false;    // Sensirion style: every 2 data bytes followed by a CRC
  uint8_t mask = 0, want = 0;
};

struct Field {
  std::string id, label, quantity, unit, type = "u16be", expr, tag, path;
  int at = 0;
  float min = NAN, max = NAN;
  bool hidden = false;    // intermediate result, not shown
  bool required = false;  // when this one is rejected the whole reading is (e.g. an unplugged probe)
};

struct Driver {
  std::string id, name, maker;
  Bus bus = Bus::Analog;
  std::vector<uint8_t> addresses;
  uint32_t baud = 9600;
  char parity = 'N';
  int dhtType = 22;
  std::string input;             // analog: "" up to 3.1 V directly, "0-10v" or "4-20ma"
  std::string format = "fixed";  // fixed | tlv | lpp | json (wireless payloads)
  uint32_t staleS = 0;           // wireless: silent for longer means lost, 0 = the usual time
  int fport = 0;                 // LoRaWAN port, 0 = any
  std::string bleName;           // advertised-name prefix
  int bleCompany = -1;           // manufacturer id
  std::string bleService;        // 16 bit service data UUID
  bool hasDetect = false;
  std::vector<Step> detect;
  Bytes detectEquals;            // expected start of the detect reply, empty = any valid reply
  std::vector<Step> init, coefRead, read;
  std::vector<Field> coef, values;
  bool builtin = false;
  std::string json;              // source text, exactly what export returns

  static std::shared_ptr<Driver> parse(const std::string& json, std::string& err);
};
using DriverPtr = std::shared_ptr<Driver>;

struct Conn {
  uint8_t port = 0;     // I2C channel, RS-485 bus or sensor port
  uint8_t addr = 0;     // I2C or Modbus address
  uint32_t baud = 0;    // 0 = driver default
  uint64_t rom = 0;     // 1-Wire
  std::string dev;      // LoRaWAN DevEUI, BLE MAC or push device id
  std::string input;    // analog: how the port's jumper is set: direct, 0-10v or 4-20ma. Empty = as the driver says
  void load(JsonVariantConst);
  void save(JsonObject) const;
  bool operator==(const Conn& o) const { return port == o.port && addr == o.addr && rom == o.rom && dev == o.dev && input == o.input; }
};

struct ReadResult {
  bool ok = false;
  std::string error;
  Bytes raw;
  std::map<std::string, float> values;    // only values that decoded and are inside their range
  std::map<std::string, std::string> bad;  // value id -> why it was rejected
};

// Keeps what has to survive between reads of one sensor
struct DriverState {
  bool inited = false;
  std::map<std::string, double> coef;
  bool pulseSeen = false;
  uint32_t lastPulses = 0;
  uint64_t lastPulseMs = 0;
};

ReadResult readSensor(Hal&, const Driver&, const Conn&, DriverState&);
ReadResult decodePayload(const Driver&, const Bytes& payload, const DriverState& = {});
ReadResult decodeJson(const Driver&, JsonVariantConst);
bool validInput(const std::string&);
bool detectSensor(Hal&, const Driver&, const Conn&);

uint16_t modbusCrc(const uint8_t*, size_t);
uint8_t crc8Sensirion(const uint8_t*, size_t);
// Returns data bytes of a read, or false with a readable error
bool modbusRead(Hal&, uint8_t bus, uint32_t baud, char parity, uint8_t addr, uint8_t fn, uint16_t reg, uint16_t count,
                Bytes& out, std::string& err);

extern const char* const kBuiltinDrivers[];
extern const size_t kBuiltinDriverCount;

}  // namespace ng
