#pragma once
// Which pin does what on each supported board. Everything else is board-independent.
#include <cstdint>

struct BoardPins {
  const char* id; const char* name;
  int sda, scl;
  bool mux;                         // TCA9548A: I2C ports are its channels
  int i2cPorts;
  struct { int tx, rx, de; } rs485[2]; int rs485Count;
  struct { int pin; bool analog, pull; } port[8]; int portCount;   // pull: has an internal pull-up, can drive the line
  struct { int pin; bool expander, activeLow, pwm; const char* label; } out[8]; int outCount;
  bool expander, currentSense, rtc;
  bool inputModes;                  // sensor ports have a jumper for 0-10 V and 4-20 mA
  int leds, ledCount;
  struct { int cs, mosi, sck, miso, reset, powerExp; } lora;       // cs < 0: no gateway card
  int button;
};

#if defined(BOARD_NEUROGROW_V19)
static constexpr BoardPins BOARD = {
  "neurogrow-v19", "NeuroGrow main board v19", 8, 9, true, 4,
  {{39, 40, 41}, {42, 21, 47}}, 2,
  {{1, true, true}, {2, true, true}, {4, true, true}, {5, true, true}, {6, true, true}}, 5,
  {{15, false, false, true, "Output 1"}, {16, false, false, true, "Output 2"}, {17, false, false, true, "Output 3"}, {18, false, false, true, "Output 4"},
   {0, true, false, false, "Relay 1"}, {1, true, false, false, "Relay 2"}}, 6,
  true, true, true, true, 7, 12, {10, 11, 12, 13, 14, 6}, 0};
// TCA9539 (0x74, cleared with every processor reset) port 0: P0 relay 1, P1 relay 2, P2 gateway LED, P3 status LED, P4 clock interrupt (in), P5 mux reset (low), P6 gateway power
#elif defined(BOARD_FIREBEETLE2)
static constexpr BoardPins BOARD = {
  "firebeetle2-esp32e", "DFRobot FireBeetle 2 ESP32-E", 21, 22, false, 1,
  {{23, 19, 18}, {-1, -1, -1}}, 1,
  {{36, true, false}, {39, true, false}, {34, true, false}, {35, true, false}, {4, false, true}, {15, false, true}}, 6,
  {{25, false, true, false, "Relay D2"}, {26, false, true, false, "Relay D3"}, {14, false, true, false, "Relay D6"}, {13, false, true, false, "Relay D7"}}, 4,
  false, false, true, false, -1, 0, {-1, -1, -1, -1, -1, -1}, 27};
#else
#error "Choose a board: BOARD_NEUROGROW_V19 or BOARD_FIREBEETLE2"
#endif
#ifndef FW_VERSION
#define FW_VERSION "dev"
#endif
