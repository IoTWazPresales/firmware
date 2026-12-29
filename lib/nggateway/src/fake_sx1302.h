#pragma once
// A stand-in for the gateway card, for tests on a computer and in the emulator: remembers what is written to it,
// answers like its two small processors do, delivers packets and records what is sent. It proves the
// software around the card, not the radio itself.
#include <cstring>
#include <vector>
extern "C" {
#include "loragw_hal.h"
#include "loragw_reg.h"
uint16_t sx1302_lora_payload_crc(const uint8_t* data, uint8_t size);
extern const struct lgw_reg_s loregs[];
}

struct FakeSx1302 {
  std::vector<uint8_t> mem = std::vector<uint8_t>(0x8000), fifo;
  uint8_t mode[2] = {2, 2}, agc = 0, arb = 0; bool present = true, frozen = false;
  uint32_t us = 1000;                                   // the card's clock
  struct Sent { uint32_t at; double mhz; std::vector<uint8_t> data; }; std::vector<Sent> sent;
  static uint16_t at(int reg) { return loregs[reg].addr; }

  void wrote(uint16_t a, uint8_t v) {
    if (a == at(SX1302_REG_AGC_MCU_CTRL_MCU_CLEAR)) {   // bit fields share a register: the program starts once both are 0
      bool run = !(v >> loregs[SX1302_REG_AGC_MCU_CTRL_MCU_CLEAR].offs & 1) && !(v >> loregs[SX1302_REG_AGC_MCU_CTRL_HOST_PROG].offs & 1);
      if (run) { agc = 1; for (int i = 0; i < 4; i++) mem[at(SX1302_REG_AGC_MCU_MCU_MAIL_BOX_WR_DATA_BYTE0_MCU_MAIL_BOX_WR_DATA - i)] = 0; mem[at(SX1302_REG_AGC_MCU_MCU_MAIL_BOX_RD_DATA_BYTE0_MCU_MAIL_BOX_RD_DATA)] = 10; }
    }
    if (a == at(SX1302_REG_ARB_MCU_CTRL_MCU_CLEAR)) {
      bool run = !(v >> loregs[SX1302_REG_ARB_MCU_CTRL_MCU_CLEAR].offs & 1) && !(v >> loregs[SX1302_REG_ARB_MCU_CTRL_HOST_PROG].offs & 1);
      if (run) { arb = 1; mem[at(SX1302_REG_ARB_MCU_ARB_DEBUG_STS_0_ARB_DEBUG_STS_0)] = 2; }
    }
    if (a == at(SX1302_REG_ARB_MCU_ARB_DEBUG_CFG_1_ARB_DEBUG_CFG_1) && v == 1) arb = 0;
    if (a == at(SX1302_REG_AGC_MCU_MCU_MAIL_BOX_WR_DATA_BYTE3_MCU_MAIL_BOX_WR_DATA)) {
      for (int i = 0; i < 3; i++) mem[at(SX1302_REG_AGC_MCU_MCU_MAIL_BOX_RD_DATA_BYTE0_MCU_MAIL_BOX_RD_DATA - i)] = mem[at(SX1302_REG_AGC_MCU_MCU_MAIL_BOX_WR_DATA_BYTE0_MCU_MAIL_BOX_WR_DATA - i)];
      agc = agc >= 0x0B ? 0x0F : agc == 9 && mem[a] == 9 ? 0x0A : agc + 1;
    }
    int trig = SX1302_REG_TX_TOP_TX_TRIG_TX_TRIG_DELAYED(0);
    if (a == at(trig) && v >> loregs[trig].offs & 1) {
      auto b = [&](int r) { return (uint32_t)mem[at(r)]; };
      Sent s; s.at = (b(SX1302_REG_TX_TOP_TIMER_TRIG_BYTE0_TIMER_DELAYED_TRIG(0)) | b(SX1302_REG_TX_TOP_TIMER_TRIG_BYTE1_TIMER_DELAYED_TRIG(0)) << 8 | b(SX1302_REG_TX_TOP_TIMER_TRIG_BYTE2_TIMER_DELAYED_TRIG(0)) << 16 | b(SX1302_REG_TX_TOP_TIMER_TRIG_BYTE3_TIMER_DELAYED_TRIG(0)) << 24) / 32;
      s.mhz = (b(SX1302_REG_TX_TOP_TX_RFFE_IF_FREQ_RF_H_FREQ_RF(0)) << 16 | b(SX1302_REG_TX_TOP_TX_RFFE_IF_FREQ_RF_M_FREQ_RF(0)) << 8 | b(SX1302_REG_TX_TOP_TX_RFFE_IF_FREQ_RF_L_FREQ_RF(0))) * 32.0 / (1 << 18);
      int n = b(SX1302_REG_TX_TOP_TXRX_CFG0_3_PAYLOAD_LENGTH(0)); s.data.assign(&mem[0x5300], &mem[0x5300] + n); sent.push_back(s);
    }
  }
  uint8_t value(uint16_t a) {
    if (a == at(SX1302_REG_COMMON_VERSION_VERSION)) return 0x12;
    if (a == at(SX1302_REG_AGC_MCU_CTRL_PARITY_ERROR)) return mem[a] & ~(1 << loregs[SX1302_REG_AGC_MCU_CTRL_PARITY_ERROR].offs);
    if (a == at(SX1302_REG_AGC_MCU_MCU_AGC_STATUS_MCU_AGC_STATUS)) return agc;
    if (a == at(SX1302_REG_ARB_MCU_MCU_ARB_STATUS_MCU_ARB_STATUS)) return arb;
    if (a == at(SX1302_REG_TX_TOP_TX_FSM_STATUS_TX_STATUS(0)) || a == at(SX1302_REG_TX_TOP_TX_FSM_STATUS_TX_STATUS(1))) return 0x80;
    int n = a - at(SX1302_REG_RX_TOP_RX_BUFFER_NB_BYTES_MSB_RX_BUFFER_NB_BYTES); if (n == 0 || n == 1) return fifo.size() >> (n ? 0 : 8);
    int t = a - at(SX1302_REG_TIMESTAMP_TIMESTAMP_PPS_MSB2_TIMESTAMP_PPS); if (t >= 4 && t < 8) return (us * 32) >> (8 * (7 - t));   // counts at 32 MHz
    return mem[a];
  }
  int spi(const uint8_t* tx, uint8_t* rx, size_t n) {
    if (!present) { memset(rx, 0xFF, n); return 0; }
    if (!frozen) us += 20;
    if (tx[0]) {                                        // one of the radios
      uint8_t& m = mode[tx[0] - 1];
      if (tx[1] == 0x80) m = tx[2] ? 3 : 2;             // standby on its own or the quartz clock
      memset(rx, 0, n); if (tx[1] == 0xC0) rx[2] = m << 4;
      return 0;
    }
    uint16_t a = (tx[1] & 0x7F) << 8 | tx[2];
    if (tx[1] & 0x80) for (size_t i = 3; i < n; i++, a++) { mem[a & 0x7FFF] = tx[i]; wrote(a & 0x7FFF, tx[i]); }
    else if (a == 0x4000) { size_t k = n - 4; for (size_t i = 0; i < k; i++) rx[4 + i] = i < fifo.size() ? fifo[i] : 0; fifo.erase(fifo.begin(), fifo.begin() + std::min(k, fifo.size())); }
    else for (size_t i = 4; i < n; i++, a++) rx[i] = value(a & 0x7FFF);
    return 0;
  }
  void deliver(const std::vector<uint8_t>& p, int channel, int sf, bool bad = false) {
    std::vector<uint8_t> f = {0xA5, 0xC0, (uint8_t)p.size(), (uint8_t)channel, (uint8_t)(1 | 1 << 1 | sf << 4), 0, 0, 0, 0};
    f.insert(f.end(), p.begin(), p.end());
    uint32_t t = us * 32; uint16_t c = sx1302_lora_payload_crc(p.data(), p.size());
    uint8_t tail[13] = {(uint8_t)(bad ? 1 : 0), 20, 120, 110, 0, 0, (uint8_t)t, (uint8_t)(t >> 8), (uint8_t)(t >> 16), (uint8_t)(t >> 24), (uint8_t)c, (uint8_t)(c >> 8), 0};
    f.insert(f.end(), tail, tail + 13); uint8_t s = 0; for (uint8_t b : f) s += b; f.push_back(s);
    fifo.insert(fifo.end(), f.begin(), f.end());
  }
};
