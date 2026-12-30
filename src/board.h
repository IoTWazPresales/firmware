#pragma once
// Which pin does what on each supported board. Everything else is board-independent.
#include <cstdint>

struct BoardPins {
  const char* id; const char* name;
  int sda, scl;
  bool mux;                         // TCA9548A: I2C ports are its channels
  int i2cPorts; const char* i2cPlug[4];
  struct { int tx, rx, de; const char* plug; } rs485[2]; int rs485Count;
  struct { int pin; bool analog, pull; const char* plug; } port[8]; int portCount;   // pull: has an internal pull-up, can drive the line
  struct { int pin; bool expander, activeLow, pwm; const char* label; const char* plug; bool dac; } out[10]; int outCount;   // dac: a 0-10 V dimming output, board v20 only
  bool expander, currentSense, rtc;
  bool inputModes;                  // sensor ports have a jumper for 0-10 V and 4-20 mA
  int leds, ledCount;
  struct { int cs, mosi, sck, miso, reset, powerExp; } lora;       // cs < 0: no gateway card
  int button;
  int muxReset;                     // v20: resets the I2C multiplexer directly
};

#if defined(BOARD_NEUROGROW_V19)
static constexpr BoardPins BOARD = {
  "neurogrow-v19", "NeuroGrow main board v19", 8, 9, true, 4, {"X10", "X11", "X12", "X13"},
  {{39, 40, 41, "X2"}, {42, 21, 47, "X1"}}, 2,
  {{1, true, true, "X5"}, {2, true, true, "X6"}, {4, true, true, "X7"}, {5, true, true, "X8"}, {6, true, true, "X9"}}, 5,
  {{15, false, false, true, "Output 1", "X20"}, {16, false, false, true, "Output 2", "X21"}, {17, false, false, true, "Output 3", "X22"}, {18, false, false, true, "Output 4", "X23"},
   {0, true, false, false, "Relay 1", "X24"}, {1, true, false, false, "Relay 2", "X25"},
   {0, false, false, false, "Dimmer 1", "X26 pin 1", true}, {1, false, false, false, "Dimmer 2", "X26 pin 2", true}, {2, false, false, false, "Dimmer 3", "X27 pin 1", true}, {3, false, false, false, "Dimmer 4", "X27 pin 2", true}}, 10,
  true, true, true, true, 7, 12, {10, 11, 12, 13, 14, 6}, 0, 48};
// TCA9539 (0x74, cleared with every processor reset) port 0: P0 relay 1, P1 relay 2, P2 gateway LED, P3 status LED, P4 clock interrupt (in), P5 mux reset (low), P6 gateway power
#elif defined(BOARD_FIREBEETLE2)
static constexpr BoardPins BOARD = {
  "firebeetle2-esp32e", "DFRobot FireBeetle 2 ESP32-E", 21, 22, false, 1, {"SDA/SCL"},
  {{23, 19, 18, "MOSI/MISO/SCK"}, {-1, -1, -1, ""}}, 1,
  {{36, true, false, "A0"}, {39, true, false, "A1"}, {34, true, false, "A2"}, {35, true, false, "A3"}, {4, false, true, "D12"}, {15, false, true, "A4"}}, 6,
  {{25, false, true, false, "Relay D2", "D2"}, {26, false, true, false, "Relay D3", "D3"}, {14, false, true, false, "Relay D6", "D6"}, {13, false, true, false, "Relay D7", "D7"}}, 4,
  false, false, true, false, -1, 0, {-1, -1, -1, -1, -1, -1}, 27, -1};
#else
#error "Choose a board: BOARD_NEUROGROW_V19 or BOARD_FIREBEETLE2"
#endif
#ifndef FW_VERSION
#define FW_VERSION "dev"
#endif
