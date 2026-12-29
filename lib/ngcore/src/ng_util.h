#pragma once
#include <ArduinoJson.h>
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <string>
#include "ng_hal.h"

namespace ng {

inline std::string hex(const uint8_t* d, size_t n) {
  static const char* H = "0123456789ABCDEF";
  std::string s;
  s.reserve(n * 2);
  for (size_t i = 0; i < n; i++) { s += H[d[i] >> 4]; s += H[d[i] & 15]; }
  return s;
}
inline std::string hex(const Bytes& b) { return hex(b.data(), b.size()); }

inline bool unhex(const std::string& s, Bytes& out) {
  out.clear();
  int hi = -1;
  for (char c : s) {
    int v;
    if (c >= '0' && c <= '9') v = c - '0';
    else if (c >= 'a' && c <= 'f') v = c - 'a' + 10;
    else if (c >= 'A' && c <= 'F') v = c - 'A' + 10;
    else if (c == ' ' || c == ':' || c == '-') continue;
    else return false;
    if (hi < 0) hi = v; else { out.push_back(uint8_t(hi << 4 | v)); hi = -1; }
  }
  return hi < 0;
}

inline std::string str(JsonVariantConst v, const char* def = "") {
  if (v.is<const char*>()) return v.as<const char*>();
  return def;
}
inline float num(JsonVariantConst v, float def = NAN) { return v.is<float>() ? v.as<float>() : def; }
// Takes the element by template: converting a missing member to JsonVariant would not create it
template <class V> void putNum(V&& v, float f) {
  if (std::isfinite(f)) v.set(std::round(f * 1000.0) / 1000.0); else v.set(nullptr);
}

// "06:30" -> minutes after midnight, -1 when malformed
inline int parseHm(const std::string& s) {
  int h, m; char tail;
  if (sscanf(s.c_str(), "%d:%d%c", &h, &m, &tail) != 2 || h < 0 || h > 23 || m < 0 || m > 59) return -1;
  return h * 60 + m;
}

inline bool validId(const std::string& s) {
  if (s.empty() || s.size() > 32) return false;
  for (char c : s) if (!isalnum((unsigned char)c) && c != '_' && c != '-') return false;
  return true;
}

inline struct tm localTime(uint32_t epoch) {
  time_t t = epoch; struct tm out{};
  localtime_r(&t, &out);
  return out;
}
inline int dayKey(const struct tm& t) { return (t.tm_year + 1900) * 10000 + (t.tm_mon + 1) * 100 + t.tm_mday; }

}  // namespace ng
