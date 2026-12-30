#pragma once
// A small LoRaWAN 1.0 network server for class A sensors (EU868), so the board
// is gateway and server in one and needs no internet service.
#include <functional>
#include <vector>
#include "ng_crypto.h"

namespace ng {
struct LoraRx { Bytes data; uint32_t freqHz = 868100000; uint8_t sf = 7; uint16_t bwKhz = 125; float rssi = 0, snr = 0; uint32_t tmst = 0; };
struct LoraTx { Bytes data; uint32_t freqHz = 0; uint8_t sf = 7; uint16_t bwKhz = 125; uint32_t tmst = 0; int dbm = 14; };  // tmst: concentrator time in microseconds

struct LoraDevice {
  std::string devEui, joinEui, name;    // upper case hex
  Bytes appKey, nwkSKey, appSKey;
  uint32_t devAddr = 0, fcntUp = 0, fcntDown = 0;
  bool joined = false, first = true;    // first: no uplink since the join
  std::vector<uint16_t> nonces;         // join numbers already used
  uint32_t lastEpoch = 0; float rssi = 0, snr = 0;
};

class LoraServer {
 public:
  explicit LoraServer(Hal& h) : _h(h) {}
  std::vector<LoraDevice> devices;
  uint32_t packets = 0;
  std::string lastUnknown;              // DevEUI of the last join attempt nobody expected
  std::function<void(const LoraDevice&, const Bytes& payload, int port, const LoraRx&)> onData;
  void load();
  void save();
  std::string add(const std::string& devEui, const std::string& joinEui, const std::string& appKey, const std::string& name);
  bool remove(const std::string& devEui);
  // True when tx was filled and must be sent at tx.tmst
  bool received(const LoraRx& rx, LoraTx& tx);
 private:
  bool join(const LoraRx&, LoraTx&);
  bool data(const LoraRx&, LoraTx&);
  Hal& _h;
  uint32_t _joinNonce = 0; uint64_t _savedMs = 0;
};

namespace lora {
void mic(const Bytes& key, bool down, uint32_t addr, uint32_t fcnt, const uint8_t* m, size_t n, uint8_t out[4]);
void crypt(const Bytes& key, bool down, uint32_t addr, uint32_t fcnt, uint8_t* m, size_t n);
}  // namespace lora
}  // namespace ng
