#include "ng_gateway.h"
#include <algorithm>
#include <cstring>
extern "C" {
#include "loragw_aux.h"
#include "loragw_hal.h"
#include "loragw_reg.h"
}

namespace ng {
static constexpr uint32_t RADIO_A = 867500000, RADIO_B = 868500000;

bool Gateway::start(std::string& err) {
  _errors = _stuck = 0; _checkedMs = 0;
  lgw_forget();
  int32_t v = 0;
  if (lgw_connect(LGW_COM_SPI, "spi") || lgw_reg_r(SX1302_REG_COMMON_VERSION_VERSION, &v) || v == 0 || (v & 0xFF) == 0xFF) { err = "The gateway card does not answer. Is it plugged in?"; return false; }

  lgw_conf_board_s board{}; board.lorawan_public = true; board.com_type = LGW_COM_SPI; strcpy(board.com_path, "spi");
  int e = lgw_board_setconf(&board);
  for (int i = 0; i < 2; i++) {
    lgw_conf_rxrf_s rf{}; rf.enable = true; rf.freq_hz = i ? RADIO_B : RADIO_A; rf.type = LGW_RADIO_TYPE_SX1250; rf.tx_enable = i == 0;
    rf.rssi_offset = -215.4f; rf.rssi_tcomp = {0, 0, 20.41f, 2162.56f, 0};   // Semtech's values for this design
    e |= lgw_rxrf_setconf(i, &rf);
  }
  // Transmit power in dBm, output amplifier on or off, setting of the radio: Semtech's table for 868 MHz
  static const struct { int8_t dbm; uint8_t pa, idx; } GAIN[] = {{12, 0, 15}, {13, 0, 16}, {14, 0, 17}, {15, 0, 19}, {16, 0, 20}, {17, 0, 22}, {18, 1, 1}, {19, 1, 2}, {20, 1, 3}, {21, 1, 4}, {22, 1, 5}, {23, 1, 6}, {24, 1, 7}, {25, 1, 9}, {26, 1, 11}, {27, 1, 14}};
  lgw_tx_gain_lut_s lut{}; for (auto& g : GAIN) { auto& l = lut.lut[lut.size++]; l.rf_power = g.dbm; l.pa_gain = g.pa; l.pwr_idx = g.idx; l.mix_gain = 5; }
  e |= lgw_txgain_setconf(0, &lut);
  static const struct { int radio; int32_t offset; } CH[8] = {{1, -400000}, {1, -200000}, {1, 0}, {0, -400000}, {0, -200000}, {0, 0}, {0, 200000}, {0, 400000}};   // 868.1 868.3 868.5 867.1 867.3 867.5 867.7 867.9
  for (int i = 0; i < 8; i++) { lgw_conf_rxif_s c{}; c.enable = true; c.rf_chain = CH[i].radio; c.freq_hz = CH[i].offset; e |= lgw_rxif_setconf(i, &c); }
  lgw_conf_rxif_s fast{}; fast.enable = true; fast.rf_chain = 1; fast.freq_hz = -200000; fast.bandwidth = BW_250KHZ; fast.datarate = DR_LORA_SF7; fast.implicit_payload_length = 17; fast.implicit_coderate = 1;
  e |= lgw_rxif_setconf(8, &fast);
  lgw_conf_demod_s demod{}; demod.multisf_datarate = 0xFF; e |= lgw_demod_setconf(&demod);
  if (e) { err = "The gateway card refused its settings"; return false; }
  if (lgw_start() != LGW_HAL_SUCCESS) { err = "The gateway card answers but does not start"; return false; }
  return true;
}

bool Gateway::send(const LoraTx& t, uint64_t nowMs) {
  if (t.data.empty() || t.data.size() > 255) return false;
  lgw_pkt_tx_s p{};
  p.freq_hz = t.freqHz; p.tx_mode = TIMESTAMPED; p.count_us = t.tmst; p.rf_chain = 0; p.modulation = MOD_LORA;
  p.bandwidth = t.bwKhz == 250 ? BW_250KHZ : BW_125KHZ; p.datarate = t.sf; p.coderate = CR_LORA_4_5;
  p.invert_pol = true; p.no_crc = true; p.preamble = 8; p.size = t.data.size(); memcpy(p.payload, t.data.data(), t.data.size());
  int band = t.freqHz >= 869400000 && t.freqHz <= 869650000;
  p.rf_power = std::min(std::max(t.dbm, 12), band ? 27 : 14);
  uint32_t air = lgw_time_on_air(&p), now;
  if (_budgetAt) { double dt = nowMs - _budgetAt; _budget[0] = std::min(36000.0, _budget[0] + dt * 0.01); _budget[1] = std::min(360000.0, _budget[1] + dt * 0.1); }
  _budgetAt = nowMs;
  if (_budget[band] < air) return false;                                     // the law limits the time on air
  if (lgw_get_instcnt(&now)) return false;
  int32_t wait = t.tmst - now;
  if (wait < 5000 || wait > 10000000) return false;                          // too late, the sensor has stopped listening
  uint8_t st = TX_STATUS_UNKNOWN;
  if (lgw_status(0, TX_STATUS, &st) || st == TX_SCHEDULED || st == TX_EMITTING) return false;   // busy with another sensor's answer
  if (lgw_send(&p) != LGW_HAL_SUCCESS) return false;
  _budget[band] -= air;
  return true;
}

bool Gateway::poll(Wireless& w, uint64_t nowMs) {
  static lgw_pkt_rx_s pk[8];   // large, and only one task uses it
  int n = lgw_receive(8, pk);
  if (n < 0) return ++_errors < 5;
  _errors = 0;
  for (int i = 0; i < n; i++) {
    auto& p = pk[i];
    if (p.status != STAT_CRC_OK || p.modulation != MOD_LORA) { damaged++; continue; }
    received++;
    LoraRx rx; rx.data.assign(p.payload, p.payload + std::min<int>(p.size, 255));
    rx.freqHz = p.freq_hz; rx.sf = p.datarate; rx.bwKhz = p.bandwidth == BW_250KHZ ? 250 : p.bandwidth == BW_500KHZ ? 500 : 125;
    rx.rssi = p.rssis; rx.snr = p.snr; rx.tmst = p.count_us;
    LoraTx tx;
    if (w.loraReceived(rx, tx)) { if (send(tx, nowMs)) sent++; else refused++; }
  }
  // The card's own clock has to run. If it stands still the card has reset or lost power
  if (nowMs - _checkedMs > 5000) {
    uint32_t c; if (lgw_get_instcnt(&c)) return false;
    _stuck = _checkedMs && c == _lastCount ? _stuck + 1 : 0; _lastCount = c; _checkedMs = nowMs;
    if (_stuck >= 2) return false;
  }
  return true;
}
}  // namespace ng
