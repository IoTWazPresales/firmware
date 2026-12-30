#include "board_hal.h"
#include <LittleFS.h>
#include <OneWire.h>
#include <Wire.h>
#include <dirent.h>
#include <driver/gpio.h>
#include <driver/uart.h>
#include <esp_task_wdt.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>
#include <mutex>

BoardHal hal;
static std::recursive_mutex i2cMx, fsMx;
static HardwareSerial* serials[2] = {&Serial1, &Serial2};
static uint32_t serialBaud[2]; static char serialParity[2];
static constexpr uint8_t EXPANDER = 0x74, DAC = 0x60, MUX = 0x70, ADC = 0x48, RTC = 0x68;
static const char* ROOT = "/fs";

// ---------------------------------------------------------------- outputs ---
void BoardHal::outputsOff() {
  for (int i = 0; i < BOARD.outCount; i++) {
    auto& o = BOARD.out[i];
    if (o.expander || o.dac) continue;
    digitalWrite(o.pin, o.activeLow);
    pinMode(o.pin, OUTPUT);
    digitalWrite(o.pin, o.activeLow);
  }
  if (BOARD.expander) {   // the expander keeps its state when only the processor restarts
    std::lock_guard<std::recursive_mutex> g(i2cMx);
    Wire.begin(BOARD.sda, BOARD.scl, 400000u); Wire.setTimeOut(50);
    expander = 0b10100000;               // relays, LEDs and gateway power off, mux running
    uint8_t out[] = {2, expander.load(), 0xFF}, dir[] = {6, 0b10010000, 0xFF};
    expanderOk = xfer(EXPANDER, out, 3, nullptr, 0) && xfer(EXPANDER, dir, 3, nullptr, 0);
    if (!expanderOk) { recoverBus(); expanderOk = xfer(EXPANDER, out, 3, nullptr, 0) && xfer(EXPANDER, dir, 3, nullptr, 0); }
  }
}
bool BoardHal::writeExpander() {
  std::lock_guard<std::recursive_mutex> g(i2cMx);
  uint8_t out[] = {2, expander.load()}, dir[] = {6, (uint8_t)(_dacSeen ? 0b00010000 : 0b10010000)};   // P7 switches the 0-10 V amplifiers on, once their values are set
  // The direction is written too: after a power dip the chip comes back with every pin as an input
  return expanderOk = xfer(EXPANDER, out, 2, nullptr, 0) && xfer(EXPANDER, dir, 2, nullptr, 0);
}
void BoardHal::setExpander(int bit, bool on) {
  if (on) expander |= 1 << bit; else expander &= ~(1 << bit);
  if (_house) xTaskNotifyGive(_house); else if (BOARD.expander) writeExpander();
}
// The 0-10 V outputs of board v20: a four channel converter (MCP4728) and amplifiers, 2.5 mV per step at the terminals
void BoardHal::dimmers() {
  uint32_t now = millis();
  if (!_dacSeen && _dacAt && now - _dacAt < 10000) return;       // board v19 has none; look again now and then
  uint16_t v[4] = {}; bool changed = false;
  for (int i = 0; i < BOARD.outCount; i++) if (BOARD.out[i].dac) { int k = BOARD.out[i].pin; v[k] = lroundf(_level[i] * 4000); changed |= v[k] != _dacSent[k]; }
  if (_dacSeen && !changed && now - _dacAt < 5000) return;        // written again every 5 seconds, in case the chip lost its power for a moment
  uint8_t d[12]; for (int k = 0; k < 4; k++) { d[k * 3] = 0x40 | k << 1; d[k * 3 + 1] = 0x90 | v[k] >> 8; d[k * 3 + 2] = v[k]; }   // internal reference, gain 2
  std::lock_guard<std::recursive_mutex> g(i2cMx);
  _dacAt = now ? now : 1;
  if (xfer(DAC, d, 12, nullptr, 0)) { _dacFails = 0; memcpy(_dacSent, v, sizeof v); if (!_dacSeen) { _dacSeen = true; writeExpander(); } }
  else if (_dacSeen) _dacFails++;
}
void BoardHal::housekeeping() {
  _house = xTaskGetCurrentTaskHandle();
  uint32_t seen = 0, pause = 0, pausedAt = 0; int fails = 0;
  for (;;) {
    ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(500));   // a relay switches at once, otherwise twice a second
    if (BOARD.expander) {
      if (writeExpander()) fails = 0;
      else { std::lock_guard<std::recursive_mutex> g(i2cMx); if (BOARD.mux) resetMux(); else recoverBus(); if (writeExpander()) fails = 0; else fails++; }
      _expanderFails = fails;
      if (fails > 3) { delayMs(2000); continue; }   // leave the bus to the others
    }
    if (BOARD.mux && !fails) dimmers();
    if (!BOARD.currentSense || millis() - seen < 400 || millis() - pausedAt < pause) continue;
    seen = millis(); pause = 0;
    for (int ch = 0; ch < 4; ch++) {
      float a;
      if (measureCurrent(ch, a)) { _amps[ch] = a; _ampsAt[ch] = millis(); _currentFails = 0; }
      else { if (++_currentFails > 3) { pause = 10000; pausedAt = millis(); } break; }
    }
  }
}
std::string BoardHal::fault() {
  if (BOARD.expander && _expanderFails > 3) return "The relays on this board do not answer. Relay 1 and 2 may not switch. Turn the power off and on, and have the board checked if this stays.";
  if (BOARD.currentSense && _currentFails > 3) return "The current measurement of this board does not answer. Overload protection from the app is off, only the built-in protection of the outputs works.";
  if (_dacFails > 3) return "The 0-10 V outputs of this board do not answer. Dimmed lights stay at their last brightness.";
  if (_dacWanted && !_dacSeen && millis() > 15000) return "A light uses a 0-10 V output, but this board has none. They come with board version 20.";
  return "";
}
bool BoardHal::outputCurrent(uint8_t ch, float& a) {   // the latest measurement
  if (!BOARD.currentSense || ch >= 4 || !_ampsAt[ch] || millis() - _ampsAt[ch] > 3000) return false;
  a = _amps[ch]; return true;
}
void BoardHal::setOutput(uint8_t ch, float level) {
  if (ch >= BOARD.outCount) return;
  auto& o = BOARD.out[ch];
  _level[ch] = level;
  if (o.dac) { if (level > 0) _dacWanted = true; if (_house) xTaskNotifyGive(_house); }
  else if (o.expander) setExpander(o.pin, level > 0);
#ifndef QEMU   // the emulator has no PWM timer
  else if (o.pwm) {
    static uint8_t attached = 0;
    if (!(attached >> ch & 1)) { ledcSetup(ch, 500, 12); ledcWrite(ch, 0); ledcAttachPin(o.pin, ch); attached |= 1 << ch; }
    ledcWrite(ch, level >= 1 ? 4096 : lroundf(level * 4095));
  }
#endif
  else digitalWrite(o.pin, (level > 0) != o.activeLow);
}
bool BoardHal::measureCurrent(uint8_t ch, float& a) {
  std::lock_guard<std::recursive_mutex> g(i2cMx);
  uint8_t cfg[] = {1, (uint8_t)(0xC1 | (ch << 4) | 0x02), 0xE3}, reg = 0, d[2];   // one shot, single ended, +-4.096 V, 860 per second
  if (!xfer(ADC, cfg, 3, nullptr, 0)) return false;
  delayMs(2);
  if (!xfer(ADC, &reg, 1, d, 2)) return false;
  float v = (int16_t)(d[0] << 8 | d[1]) * 4.096f / 32768;
  a = std::max(0.0f, v * 2);   // 10 mOhm x 50 = 0.5 V per ampere
  return true;
}

// -------------------------------------------------------------------- I2C ---
bool BoardHal::xfer(uint8_t addr, const uint8_t* w, size_t wn, uint8_t* r, size_t rn) {
  if (wn || !rn) {
    Wire.beginTransmission(addr);
    if (wn) Wire.write(w, wn);
    if (Wire.endTransmission(true)) return false;
  }
  if (rn) {
    if (Wire.requestFrom((int)addr, (int)rn) != (int)rn) return false;
    for (size_t i = 0; i < rn; i++) r[i] = Wire.read();
  }
  return true;
}
void BoardHal::recoverBus() {   // a sensor that hangs half way through a byte holds the line down: clock it free
  Wire.end();
  pinMode(BOARD.sda, INPUT_PULLUP); pinMode(BOARD.scl, OUTPUT_OPEN_DRAIN);
  for (int i = 0; i < 10; i++) { digitalWrite(BOARD.scl, LOW); delayMicroseconds(5); digitalWrite(BOARD.scl, HIGH); delayMicroseconds(5); }
  Wire.begin(BOARD.sda, BOARD.scl, BOARD.mux ? 400000u : 100000u); Wire.setTimeOut(50);
}
void BoardHal::resetMux() {
  // From v20 on the reset line has its own pin: a sensor that holds the data line down also cuts off the relay chip, which
  // resets the multiplexer on v19
  if (BOARD.muxReset >= 0) { digitalWrite(BOARD.muxReset, LOW); pinMode(BOARD.muxReset, OUTPUT); digitalWrite(BOARD.muxReset, LOW); delayMs(1); digitalWrite(BOARD.muxReset, HIGH); }
  expander &= ~(1 << 5); bool ok = writeExpander(); if (ok) delayMs(1);
  expander |= 1 << 5; if (ok) writeExpander();   // no answer: every try costs time, the caller writes it again
  recoverBus();
}
bool BoardHal::muxed(uint8_t ch, uint8_t addr, const uint8_t* w, size_t wn, uint8_t* r, size_t rn) {
  beat = millis();
  if (wn > 120 || rn > 128) return false;
  std::lock_guard<std::recursive_mutex> g(i2cMx);
  if (BOARD.mux) {
    // These chips sit in front of the multiplexer, so a sensor with the same address cannot be told apart
    if (addr == EXPANDER || addr == MUX || addr == ADC || addr == RTC || (addr == DAC && _dacSeen)) return false;
    uint8_t sel = 1 << ch;
    if (_muxDown && millis() - _muxDownAt < 5000) return false;   // no use trying every address of a scan
    _muxDown = false;
    if (!xfer(MUX, &sel, 1, nullptr, 0)) {   // a port hangs: reset the multiplexer, which cuts it off
      resetMux();
      if (!xfer(MUX, &sel, 1, nullptr, 0)) { _muxDown = true; _muxDownAt = millis(); return false; }
    }
  } else if (addr == RTC) return false;
  bool ok = xfer(addr, w, wn, r, rn);
  if (BOARD.mux) { uint8_t off = 0; if (!xfer(MUX, &off, 1, nullptr, 0)) resetMux(); }
  else if (!ok && (wn || rn)) { if (++_busErrors % 10 == 0) recoverBus(); }
  return ok;
}
bool BoardHal::i2c(uint8_t ch, uint8_t addr, const uint8_t* w, size_t wn, uint8_t* r, size_t rn) { return ch < BOARD.i2cPorts && muxed(ch, addr, w, wn, r, rn); }
bool BoardHal::cardI2c(uint8_t addr, const uint8_t* w, size_t wn, uint8_t* r, size_t rn) { return BOARD.mux && muxed(4, addr, w, wn, r, rn); }

// ------------------------------------------------------------------ RS-485 ---
size_t BoardHal::modbus(uint8_t bus, uint32_t baud, char parity, const uint8_t* tx, size_t n, uint8_t* rx, size_t max) {
  beat = millis();
  if (bus >= BOARD.rs485Count) return 0;
#ifdef QEMU   // the emulator never finishes sending on these
  return 0;
#endif
  auto& p = BOARD.rs485[bus]; auto& s = *serials[bus]; uart_port_t u = (uart_port_t)(bus + 1);
  if (serialBaud[bus] != baud || serialParity[bus] != parity) {
    s.end(); s.begin(baud, parity == 'E' ? SERIAL_8E1 : parity == 'O' ? SERIAL_8O1 : SERIAL_8N1, p.rx, p.tx);
    uart_set_pin(u, p.tx, p.rx, p.de, UART_PIN_NO_CHANGE);
    uart_set_mode(u, UART_MODE_RS485_HALF_DUPLEX);
    serialBaud[bus] = baud; serialParity[bus] = parity;
  }
  delayMs(5);                              // the pause that starts a frame
  while (s.available()) s.read();
  s.write(tx, n); if (uart_wait_tx_done(u, pdMS_TO_TICKS(400)) != ESP_OK) { uart_flush_input(u); return 0; }   // s.flush() would wait without a limit
  size_t got = 0; uint32_t start = millis(), last = start, gap = std::max<uint32_t>(6, 40000 / baud + 3);
  while (got < max) {
    if (s.available()) { rx[got++] = s.read(); last = millis(); continue; }
    if (got ? millis() - last > gap : millis() - start > 250) break;
    vTaskDelay(1);
  }
  return got;
}

// ------------------------------------------------------------ sensor ports ---
static volatile uint32_t pulseCount[8]; static volatile uint32_t pulseAt[8];
static void IRAM_ATTR onPulse(void* a) { int i = (intptr_t)a; uint32_t t = micros(); if (t - pulseAt[i] > 300) { pulseCount[i]++; pulseAt[i] = t; } }
void BoardHal::use(uint8_t port, Use u) {
  if (_use[port] == u) return;
  int pin = BOARD.port[port].pin;
  if (_use[port] == Pulse) detachInterrupt(pin);
  pinMode(pin, u == Digital || u == Pulse ? (BOARD.port[port].pull ? INPUT_PULLUP : INPUT) : INPUT);
#ifndef QEMU
  if (u == Wire1) gpio_set_drive_capability((gpio_num_t)pin, GPIO_DRIVE_CAP_3);   // 1k in series: pull the wire down as hard as possible
#endif
  if (u == Pulse) attachInterruptArg(pin, onPulse, (void*)(intptr_t)port, FALLING);
  _use[port] = u;
}
bool BoardHal::analogMv(uint8_t port, float& mv) {
  if (port >= BOARD.portCount || !BOARD.port[port].analog) return false;
  use(port, Analog);
#ifdef QEMU   // no analog converter in the emulator
  mv = 1500; return true;
#endif
  uint32_t v[15]; for (auto& x : v) x = analogReadMilliVolts(BOARD.port[port].pin);
  std::sort(v, v + 15);
  mv = (v[5] + v[6] + v[7] + v[8] + v[9]) / 5.0f;   // the middle ones, so spikes do not count
  return true;
}
bool BoardHal::digital(uint8_t port, bool& l) {
  if (port >= BOARD.portCount) return false;
  if (_use[port] != Digital) { use(port, Digital); delayMs(2); }
  int high = 0; for (int i = 0; i < 5; i++) { high += digitalRead(BOARD.port[port].pin); delayMicroseconds(500); }
  l = high >= 3; return true;
}
bool BoardHal::pulses(uint8_t port, uint32_t& t) { if (port >= BOARD.portCount) return false; use(port, Pulse); t = pulseCount[port]; return true; }

static uint64_t romOf(const uint8_t* a) { uint64_t v = 0; for (int i = 7; i >= 0; i--) v = v << 8 | a[i]; return v; }
std::vector<uint64_t> BoardHal::oneWireScan(uint8_t port) {
  std::vector<uint64_t> o;
  if (port >= BOARD.portCount || !BOARD.port[port].pull || _use[port] == Pulse) return o;
  use(port, Wire1);
  OneWire w(BOARD.port[port].pin); uint8_t a[8];
  while (o.size() < 16 && w.search(a)) if (OneWire::crc8(a, 7) == a[7] && a[0]) o.push_back(romOf(a));
  return o;
}
bool BoardHal::ds18b20(uint8_t port, uint64_t rom, float& c) {
  if (port >= BOARD.portCount || !BOARD.port[port].pull) return false;
  use(port, Wire1);
  OneWire w(BOARD.port[port].pin); uint8_t a[8], d[9];
  for (int i = 0; i < 8; i++) a[i] = rom >> (8 * i);
  auto address = [&] { if (rom) w.select(a); else w.skip(); };   // without a number: the only probe on this wire
  if (!w.reset()) return false;
  address(); w.write(0x44, 1); delayMs(760);
  if (!w.reset()) return false;
  address(); w.write(0xBE); for (auto& x : d) x = w.read();
  if (OneWire::crc8(d, 8) != d[8] || (!d[4] && !d[5] && !d[7])) return false;
  c = (int16_t)(d[1] << 8 | d[0]) / 16.0f;
  return c != 85.0f;   // what the chip says when it has not measured yet
}
bool BoardHal::dht(uint8_t port, int type, float& c, float& rh) {
  if (port >= BOARD.portCount || !BOARD.port[port].pull) return false;
  use(port, Wire1);
  int pin = BOARD.port[port].pin; uint8_t d[5] = {};
  pinMode(pin, OUTPUT_OPEN_DRAIN); digitalWrite(pin, LOW); delayMs(type == 11 ? 19 : 2); 
  static portMUX_TYPE m = portMUX_INITIALIZER_UNLOCKED;
  bool ok = true;
  portENTER_CRITICAL(&m);
  digitalWrite(pin, HIGH);
  auto wait = [&](int level) { uint32_t t = micros(); while (digitalRead(pin) == level) if (micros() - t > 120) { ok = false; break; } return micros() - t; };
  delayMicroseconds(5); wait(1); wait(0); wait(1);
  for (int i = 0; i < 40 && ok; i++) { uint32_t lo = wait(0), hi = wait(1); d[i / 8] = d[i / 8] << 1 | (hi > lo); }
  portEXIT_CRITICAL(&m);
  pinMode(pin, INPUT_PULLUP);
  if (!ok || (uint8_t)(d[0] + d[1] + d[2] + d[3]) != d[4]) return false;
  if (type == 11) { rh = d[0]; c = d[2] + (d[3] & 0x7F) * 0.1f; if (d[3] & 0x80) c = -c; }
  else { rh = (d[0] << 8 | d[1]) * 0.1f; c = ((d[2] & 0x7F) << 8 | d[3]) * 0.1f; if (d[2] & 0x80) c = -c; }
  return true;
}

// ------------------------------------------------------------------- clock ---
static uint8_t bcd(int v) { return v / 10 << 4 | v % 10; }
static int unbcd(uint8_t v) { return (v >> 4) * 10 + (v & 15); }
static uint32_t days(int y, int m, int d) { y -= m <= 2; int e = y / 400; unsigned yo = y - e * 400, doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1; return e * 146097 + yo * 365 + yo / 4 - yo / 100 + doy - 719468; }
uint32_t BoardHal::epoch() { time_t t = time(nullptr); return t > 1700000000 ? t : 0; }
void BoardHal::setEpoch(uint32_t e) { timeval tv{(time_t)e, 0}; settimeofday(&tv, nullptr); clockWasSet(); }
void BoardHal::clockWasSet() {
  if (!BOARD.rtc) return;
  time_t t = time(nullptr); struct tm u; gmtime_r(&t, &u);
  uint8_t d[] = {0, bcd(u.tm_sec), bcd(u.tm_min), bcd(u.tm_hour), (uint8_t)(u.tm_wday + 1), bcd(u.tm_mday), bcd(u.tm_mon + 1), bcd(u.tm_year - 100)}, ok[] = {0x0F, 0};
  std::lock_guard<std::recursive_mutex> g(i2cMx);
  if (xfer(RTC, d, 8, nullptr, 0)) xfer(RTC, ok, 2, nullptr, 0);
}
static void readClock(BoardHal& h, bool ok, const uint8_t* d) {
  if (!ok || d[15] & 0x80) { Serial.println("Battery clock not set"); return; }   // bit 7: it stopped at some point
  uint32_t e = days(2000 + unbcd(d[6]), unbcd(d[5] & 0x1F), unbcd(d[4])) * 86400 + unbcd(d[2] & 0x3F) * 3600 + unbcd(d[1]) * 60 + unbcd(d[0]);
  if (e > 1700000000) { timeval tv{(time_t)e, 0}; settimeofday(&tv, nullptr); Serial.println("Clock read from the battery clock"); }
}

// ----------------------------------------------------------------- storage ---
static std::string full(const std::string& p) { return ROOT + p; }
bool BoardHal::readFile(const std::string& path, std::string& out) {
  std::lock_guard<std::recursive_mutex> g(fsMx);
  FILE* f = fopen(full(path).c_str(), "r"); if (!f) return false;
  struct stat st; out.clear(); if (fstat(fileno(f), &st) || (size_t)st.st_size + 4096 > heap_caps_get_largest_free_block(MALLOC_CAP_8BIT)) { fclose(f); return false; }
  out.resize(st.st_size);
  size_t n = fread(&out[0], 1, out.size(), f); fclose(f);
  return n == out.size();
}
static bool put(const std::string& p, const char* mode, const std::string& d) {
  FILE* f = fopen(p.c_str(), mode); if (!f) return false;
  bool ok = fwrite(d.data(), 1, d.size(), f) == d.size();
  return !fclose(f) && ok;
}
bool BoardHal::writeFile(const std::string& path, const std::string& data) {
  std::lock_guard<std::recursive_mutex> g(fsMx);
  std::string p = full(path), t = p + ".new";     // write beside it, then swap: a power cut leaves the old or the new file, never half
  if (!put(t, "w", data)) { unlink(t.c_str()); return false; }
  return !rename(t.c_str(), p.c_str());
}
bool BoardHal::appendFile(const std::string& path, const std::string& data) { std::lock_guard<std::recursive_mutex> g(fsMx); return put(full(path), "a", data); }
bool BoardHal::removeFile(const std::string& path) { std::lock_guard<std::recursive_mutex> g(fsMx); return !unlink(full(path).c_str()); }
std::vector<std::string> BoardHal::listFiles(const std::string& dir) {
  std::lock_guard<std::recursive_mutex> g(fsMx);
  std::vector<std::string> o; DIR* d = opendir(full(dir).c_str()); if (!d) return o;
  while (auto e = readdir(d)) { std::string n = e->d_name; if (e->d_type != DT_DIR && !(n.size() > 4 && n.compare(n.size() - 4, 4, ".new") == 0)) o.push_back(n); }
  closedir(d); return o;
}

bool BoardHal::begin() {
  {
    std::lock_guard<std::recursive_mutex> g(i2cMx);
    if (!BOARD.expander) { Wire.begin(BOARD.sda, BOARD.scl, 100000u); Wire.setTimeOut(50); }
    if (BOARD.rtc) { uint8_t reg = 0, d[16]; readClock(*this, xfer(RTC, &reg, 1, d, 16), d); }
  }
  analogSetAttenuation(ADC_11db);
  bool ok = LittleFS.begin(true, ROOT, 10, "spiffs");
  if (ok) for (auto d : {"/cfg", "/hist", "/log"}) mkdir(full(d).c_str(), 0777);
  return ok;
}
