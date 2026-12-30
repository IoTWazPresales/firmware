#pragma once
// Protocol between the controller and our own wireless relay boards (ESP-NOW).
// Every message is signed with a key the board receives when it is paired. A
// command names the board's boot number and a counter, so old ones cannot be
// replayed, and carries a time limit after which the board switches off.
#include <functional>
#include <map>
#include "ng_crypto.h"

namespace ng {
using Mac = std::string;               // 12 hex digits
constexpr const char* MAC_ALL = "FFFFFFFFFFFF";

namespace relay {
enum Type : uint8_t { Hello = 1, Pair = 2, Command = 3, Status = 4 };
Bytes seal(Type t, const Bytes& body, const Bytes& key);                 // adds header and signature
bool open(const Bytes& frame, const Bytes& key, Type& t, Bytes& body);   // false when damaged or signed with another key
}  // namespace relay

// The program of a relay board, without its hardware
class RelayNode {
 public:
  struct Io {
    std::function<void(const Mac& to, const Bytes&)> send;
    std::function<void(int ch, float level)> set;
    std::function<void(const std::string& gateway, const Bytes& key)> remember;   // store the pairing
  };
  RelayNode(int channels, uint32_t bootNonce, Io io) : _io(std::move(io)), _nonce(bootNonce), _level(channels, 0) {}
  std::string gateway; Bytes key;      // empty = not paired
  void received(const Mac& from, const Bytes& frame, uint64_t nowMs);
  void tick(uint64_t nowMs);           // call often; sends the status and enforces the time limit
  void startPairing(uint64_t nowMs) { _pairUntil = nowMs + 120000; _nextSend = 0; }
  bool pairing(uint64_t nowMs) const { return nowMs < _pairUntil; }
  void sendSoon() { _nextSend = 0; }
  void input(size_t i, bool on);       // a switch at the board's own inputs, reported to the controller at once
  bool inContact(uint64_t nowMs) const { return _lastCmd && nowMs - _lastCmd < 30000; }
  const std::vector<float>& levels() const { return _level; }
 private:
  void allOff();
  void status();
  Io _io; uint32_t _nonce, _ctr = 0; std::vector<float> _level; std::vector<uint8_t> _inputs;
  uint64_t _offAt = 0, _nextSend = 0, _pairUntil = 0, _lastCmd = 0;
};
}  // namespace ng
