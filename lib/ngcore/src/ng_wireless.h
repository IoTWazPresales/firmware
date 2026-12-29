#pragma once
// Everything without a cable: LoRaWAN sensors, our own relay boards, and
// relays with their own Wi-Fi (Shelly, Tasmota). Belongs to the Controller and
// shares its lock.
#include "ng_lorawan.h"
#include "ng_relay.h"
#include "ng_util.h"

namespace ng {
class Controller;

struct Node {
  std::string id, name, kind = "board";   // board (ours) | shelly1 | shelly2 | tasmota | custom
  int channels = 1;
  std::string mac; Bytes key;             // board
  std::string host, onUrl, offUrl;        // Wi-Fi relays. {ch} {ch1} {ttl} are filled in
  // runtime
  uint32_t nonce = 0, ctr = 0; uint64_t seenMs = 0, sentMs = 0, addedMs = 0; bool dirty = false;
  std::vector<float> level;
  int rssi = 0; std::string error;
};

class Wireless {
 public:
  explicit Wireless(Controller& c);
  LoraServer lora;
  std::vector<Node> nodes;
  struct Radio { bool ok = false; std::string note = "Not fitted on this board"; } loraRadio, ble;

  void load();
  void tick();
  Node* node(const std::string& id);
  bool setOutput(const std::string& node, uint8_t ch, float level, uint32_t ttlS);  // true while the board answers
  std::string saveNode(JsonObjectConst j, std::string& id);
  std::string removeNode(const std::string& id);
  void pair(int seconds);
  int pairingLeft() const;
  void dump(JsonArray nodes, bool secrets) const;
  void status(JsonObject o) const;

  // Called by the hardware layer, from any task
  void relayReceived(const Mac& from, const Bytes& frame, int rssi);
  void httpDone(const std::string& node, bool ok, const std::string& error);
  bool loraReceived(const LoraRx& rx, LoraTx& tx);
 private:
  void saveNodes();
  void send(Node&, uint32_t ttl);
  Controller& _c; uint64_t _pairUntil = 0; uint32_t _ttl = 60;
};
}  // namespace ng
