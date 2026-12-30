#include "ng_history.h"
#include <algorithm>
#include <cstring>

namespace ng {
// Record: u32 time, u16 series, f32 value, little endian = 10 bytes
static constexpr size_t REC = 10;
static void put(std::string& s, uint32_t t, uint16_t id, float v) {
  char b[REC];
  memcpy(b, &t, 4); memcpy(b + 4, &id, 2); memcpy(b + 6, &v, 4);
  s.append(b, REC);
}
static std::string dayName(uint32_t t) { time_t x = t; struct tm g{}; gmtime_r(&x, &g); char b[40]; snprintf(b, sizeof b, "%04d%02d%02d", g.tm_year + 1900, g.tm_mon + 1, g.tm_mday); return b; }

void History::begin() {
  std::string s;
  if (_h.readFile("/hist/series.txt", s)) {
    size_t i = 0;
    while (i < s.size()) { size_t e = s.find('\n', i); if (e == std::string::npos) break; _names.push_back(s.substr(i, e - i)); i = e + 1; }
  }
}
int History::idOf(const std::string& n) {
  for (size_t i = 0; i < _names.size(); i++) if (_names[i] == n) return i;
  if (_names.size() >= 1000) return -1;
  _names.push_back(n);
  _h.appendFile("/hist/series.txt", n + "\n");
  return _names.size() - 1;
}
void History::add(uint32_t t, const std::map<std::string, float>& vals) {
  if (!t) return;  // without a clock the samples could not be placed
  std::string rec;
  uint32_t hour = t - t % 3600;
  if (_hourStart && hour != _hourStart) {
    std::string h;
    for (auto& a : _hour) put(h, _hourStart, a.first, a.second.sum / a.second.n);
    if (!h.empty()) _h.appendFile("/hist/h" + dayName(_hourStart).substr(0, 6), h);
    _hour.clear();
  }
  _hourStart = hour;
  for (auto& v : vals) {
    if (!std::isfinite(v.second)) continue;
    int id = idOf(v.first);
    if (id < 0) continue;
    put(rec, t, id, v.second);
    auto& a = _hour[id]; a.sum += v.second; a.n++;
  }
  std::string day = dayName(t);
  if (day != _lastDay) { _lastDay = day; prune(); }
  if (!rec.empty()) _h.appendFile("/hist/d" + day, rec);
}
void History::prune() {
  auto files = _h.listFiles("/hist");
  std::vector<std::string> days;
  for (auto& f : files) if (f.size() == 9 && f[0] == 'd') days.push_back(f);
  std::sort(days.begin(), days.end());
  // About 100 kB a day at 35 series; keep it simple and bound the number of day files
  size_t per = std::max<size_t>(1, _names.size()) * 288 * REC;
  size_t keep = std::min<size_t>(120, std::max<size_t>(3, budget / per));
  for (size_t i = 0; i + keep < days.size(); i++) _h.removeFile("/hist/" + days[i]);
  std::vector<std::string> months;
  for (auto& f : files) if (f.size() == 7 && f[0] == 'h') months.push_back(f);
  std::sort(months.begin(), months.end());
  for (size_t i = 0; i + 13 < months.size(); i++) _h.removeFile("/hist/" + months[i]);
}
std::vector<Point> History::query(const std::string& n, uint32_t from, uint32_t to, size_t maxPts) {
  std::vector<Point> out;
  int id = -1;
  for (size_t i = 0; i < _names.size(); i++) if (_names[i] == n) id = i;
  if (id < 0 || to <= from || !maxPts) return out;
  bool fine = to - from <= 4 * 86400;
  uint32_t step = std::max<uint32_t>(fine ? 300 : 3600, (to - from) / maxPts + 1);
  std::map<uint32_t, Agg> buckets;
  auto files = _h.listFiles("/hist");
  std::sort(files.begin(), files.end());
  std::string lo = (fine ? "d" + dayName(from) : "h" + dayName(from).substr(0, 6));
  std::string hi = (fine ? "d" + dayName(to) : "h" + dayName(to).substr(0, 6));
  for (auto& f : files) {
    if (f.size() != lo.size() || f < lo || f > hi) continue;
    std::string s;
    if (!_h.readFile("/hist/" + f, s)) continue;
    for (size_t i = 0; i + REC <= s.size(); i += REC) {
      uint32_t t; uint16_t sid; float v;
      memcpy(&t, &s[i], 4); memcpy(&sid, &s[i + 4], 2); memcpy(&v, &s[i + 6], 4);
      if (sid != id || t < from || t > to) continue;
      auto& b = buckets[(t - from) / step]; b.sum += v; b.n++;
    }
  }
  for (auto& b : buckets) out.push_back({from + b.first * step, float(b.second.sum / b.second.n)});
  return out;
}
}  // namespace ng
