#pragma once
// Runs an SX1302 gateway card with two SX1250 radios (Elecrow LR1302, RAK2287 SPI) on the eight EU868
// channels. Packets go to the LoRaWAN server in ngcore, answers are sent at the moment the sensor listens.
#include <string>
#include "ng_wireless.h"

namespace ng {
class Gateway {
 public:
  // sx1302_port has to be filled in and the card freshly reset, also when starting again after a fault
  bool start(std::string& err);
  // Call every few milliseconds. false: the card no longer answers, reset it and start again
  bool poll(Wireless& w, uint64_t nowMs);
  uint32_t received = 0, damaged = 0, sent = 0, refused = 0;
 private:
  bool send(const LoraTx& tx, uint64_t nowMs);
  double _budget[2] = {36000, 360000}; uint64_t _budgetAt = 0;   // ms on air left: 1 % of an hour, and 10 % for the 869.4-869.65 MHz band
  int _errors = 0; uint32_t _lastCount = 0; uint64_t _checkedMs = 0; int _stuck = 0;
};
}
