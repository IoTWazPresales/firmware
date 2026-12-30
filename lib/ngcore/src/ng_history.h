#pragma once
// Measurements on flash: one file per day at 5 minute steps, one per month at
// hourly steps. Oldest files are dropped when the space budget is used up.
#include <map>
#include <string>
#include <vector>
#include "ng_hal.h"
#include "ng_util.h"

namespace ng {
struct Point { uint32_t t; float v; };
class History {
 public:
  explicit History(Hal& h) : _h(h) {}
  size_t budget = 6 * 1024 * 1024;
  void begin();
  void add(uint32_t epoch, const std::map<std::string, float>& series);
  // Averages down to at most maxPoints
  std::vector<Point> query(const std::string& series, uint32_t from, uint32_t to, size_t maxPoints);
  std::vector<std::string> series() const { return _names; }
 private:
  struct Agg { double sum = 0; int n = 0; };
  int idOf(const std::string&);
  void prune();
  Hal& _h;
  std::vector<std::string> _names;
  std::map<int, Agg> _hour;
  uint32_t _hourStart = 0;
  std::string _lastDay;
};
}  // namespace ng
