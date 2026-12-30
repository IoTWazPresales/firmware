#pragma once
// The web API. Transport independent: the board's web server and the simulator
// both hand requests to handle(). docs/API.md lists the routes.
#include <functional>
#include <map>
#include <string>
#include "ng_controller.h"

namespace ng {
struct Request {
  std::string method, path, body, token, ip;
  std::map<std::string, std::string> query;
};
struct Response { int code = 200; std::string body; std::string type = "application/json"; std::string filename; };

class Api {
 public:
  explicit Api(Controller& c) : _c(c) {}
  Response handle(const Request&);
  // Extra routes supplied by the platform (Wi-Fi, updates). Return false when the path is not theirs.
  std::function<bool(const Request&, const std::string& role, Response&)> platform;
  // Extra live facts for /state, e.g. Wi-Fi signal and memory
  std::function<void(JsonObject)> systemInfo;
  std::string roleOf(const std::string& token);  // "" when not signed in
 private:
  struct Session { std::string token, user, role; uint64_t seen; };
  Response login(const Request&);
  Response route(const Request&, const std::string& role, const std::string& user);
  std::vector<Session> _sessions;
  std::map<std::string, std::pair<int, uint64_t>> _tries;
  Controller& _c;
};
Response jsonError(int code, const std::string& msg);
}  // namespace ng
