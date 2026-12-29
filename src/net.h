#pragma once
// Wi-Fi, web server, updates, and the queue for outgoing web requests
#include <ArduinoJson.h>
#include "ng_api.h"
#include "ng_wireless.h"

namespace net {
void begin(ng::Controller& c, ng::Api& a);
void loop();                                   // Wi-Fi upkeep, call about 5 times a second
bool platform(const ng::Request& q, const std::string& role, ng::Response& r);
void info(JsonObject o);
bool serving();
#ifdef QEMU
constexpr bool hasRadio = false;
#else
constexpr bool hasRadio = true;
#endif
void queueHttp(const std::string& url, const std::string& json, const std::string& node);   // never blocks
}
