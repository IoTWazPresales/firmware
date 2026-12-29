#include "status_leds.h"
#include <Adafruit_NeoPixel.h>
#include <algorithm>
#include "board_hal.h"

using namespace ng;
namespace leds {
// Chain order as the lights sit on the board: X1 = RS-485 bus 2, X2 = RS-485 bus 1, X5..X9 sensor ports, X10..X13 I2C ports, system
static constexpr uint32_t OFF = 0, GOOD = 0x001800, WARN = 0x201000, BAD = 0x300000, INFO = 0x000820;
void show(Controller& c) {
  if (BOARD.leds < 0) return;
  static Adafruit_NeoPixel strip(BOARD.ledCount, BOARD.leds, NEO_GRB + NEO_KHZ800);
  static bool ready; if (!ready) { strip.begin(); ready = true; }
  int rank[12] = {};   // 0 empty, 1 good, 2 waiting or unsteady, 3 lost
  int sys = 1;
  {
    std::lock_guard<std::recursive_mutex> g(c.mx);
    uint64_t now = hal.ms();
    for (auto& s : c.sensors) {
      if (!s.enabled || !s.drv || isWireless(s.drv->bus)) continue;
      int i = s.drv->bus == Bus::I2C ? 7 + s.conn.port : s.drv->bus == Bus::Modbus ? 1 - s.conn.port : 2 + s.conn.port;
      if (i < 0 || i > 10) continue;
      bool fresh = s.lastOkMs && now - s.lastOkMs <= s.stale() * 1000ull;
      rank[i] = std::max(rank[i], fresh ? (s.failsInRow ? 2 : 1) : s.lastOkMs || s.fails > 3 ? 3 : 2);
    }
    for (auto& a : c.alerts) if (a.severity == "critical") sys = 3; else if (a.severity == "warning") sys = std::max(sys, 2);
  }
  static const uint32_t col[] = {OFF, GOOD, WARN, BAD};
  for (int i = 0; i < 11; i++) strip.setPixelColor(i, col[rank[i]]);
  static bool beat; beat = !beat;
  strip.setPixelColor(11, sys == 1 && beat ? INFO : col[sys]);   // the system light alternates while all is well, so a frozen board shows
#ifndef QEMU   // no light driver in the emulator
  strip.show();
#endif
}
}  // namespace leds
