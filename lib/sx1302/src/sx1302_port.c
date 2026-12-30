// Replaces the Linux parts of Semtech's library: SPI, I2C, waiting. Parts of the reference design that
// the LR1302 card does not have (SX1261 listen-before-talk radio, full duplex DAC, USB) report an error.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sx1302_port.h"
#include "loragw_ad5338r.h"
#include "loragw_aux.h"
#include "loragw_com.h"
#include "loragw_hal.h"
#include "loragw_debug.h"
#include "loragw_i2c.h"
#include "loragw_lbt.h"
#include "loragw_stts751.h"
#include "loragw_sx1261.h"
#include "sx1250_com.h"
#include "sx125x_com.h"

#define CHUNK 1024
sx1302_port_t sx1302_port;
static uint8_t tx[CHUNK + 8], rx[CHUNK + 8];   // only the gateway task uses the card
static int go(size_t n) { return sx1302_port.spi && sx1302_port.spi(tx, rx, n) == 0 ? LGW_COM_SUCCESS : LGW_COM_ERROR; }
static void head(uint8_t target, uint16_t a, uint8_t write) { tx[0] = target; tx[1] = write | ((a >> 8) & 0x7F); tx[2] = a & 0xFF; }

int lgw_com_open(lgw_com_type_t t, const char* p) { (void)t; (void)p; return sx1302_port.spi ? LGW_COM_SUCCESS : LGW_COM_ERROR; }
int lgw_com_close(void) { return LGW_COM_SUCCESS; }
int lgw_com_w(uint8_t m, uint16_t a, uint8_t d) { head(m, a, 0x80); tx[3] = d; return go(4); }
int lgw_com_r(uint8_t m, uint16_t a, uint8_t* d) { head(m, a, 0); tx[3] = tx[4] = 0; int e = go(5); *d = rx[4]; return e; }
int lgw_com_rmw(uint8_t m, uint16_t a, uint8_t offs, uint8_t leng, uint8_t d) {
  uint8_t v, mask = ((1 << leng) - 1) << offs;
  if (lgw_com_r(m, a, &v)) return LGW_COM_ERROR;
  return lgw_com_w(m, a, (v & ~mask) | ((d << offs) & mask));
}
// Like the original, a long burst repeats the start address for every part. The callers never ask for more than one part.
int lgw_com_wb(uint8_t m, uint16_t a, const uint8_t* d, uint16_t n) {
  if (!n || n > CHUNK) return LGW_COM_ERROR;
  head(m, a, 0x80); memcpy(tx + 3, d, n); return go(n + 3);
}
int lgw_com_rb(uint8_t m, uint16_t a, uint8_t* d, uint16_t n) {
  if (!n || n > CHUNK) return LGW_COM_ERROR;
  head(m, a, 0); memset(tx + 3, 0, n + 1);
  if (go(n + 4)) return LGW_COM_ERROR;
  memcpy(d, rx + 4, n); return LGW_COM_SUCCESS;
}
int lgw_com_set_write_mode(lgw_com_write_mode_t w) { (void)w; return LGW_COM_SUCCESS; }
int lgw_com_flush(void) { return LGW_COM_SUCCESS; }
uint16_t lgw_com_chunk_size(void) { return CHUNK; }
int lgw_com_get_temperature(float* t) { *t = sx1302_port.temperature ? sx1302_port.temperature() : 25; return LGW_COM_SUCCESS; }
void* lgw_com_target(void) { return &sx1302_port; }
lgw_com_type_t lgw_com_type(void) { return LGW_COM_SPI; }

int sx1250_com_w(lgw_com_type_t t, void* c, uint8_t m, sx1250_op_code_t op, uint8_t* d, uint16_t n) {
  (void)t; (void)c; if (n > CHUNK) return LGW_COM_ERROR;
  wait_ms(1); tx[0] = m; tx[1] = op; memcpy(tx + 2, d, n); return go(n + 2);
}
int sx1250_com_r(lgw_com_type_t t, void* c, uint8_t m, sx1250_op_code_t op, uint8_t* d, uint16_t n) {
  int e = sx1250_com_w(t, c, m, op, d, n); if (!e) memcpy(d, rx + 2, n); return e;
}
int sx125x_com_r(lgw_com_type_t t, void* c, uint8_t m, uint8_t a, uint8_t* d) { (void)t; (void)c; (void)m; (void)a; (void)d; return LGW_COM_ERROR; }
int sx125x_com_w(lgw_com_type_t t, void* c, uint8_t m, uint8_t a, uint8_t d) { (void)t; (void)c; (void)m; (void)a; (void)d; return LGW_COM_ERROR; }

void wait_us(unsigned long us) { if (us) sx1302_port.wait_us(us); }
void wait_ms(unsigned long ms) { if (ms) sx1302_port.wait_us(ms * 1000); }

int i2c_linuxdev_open(const char* p, uint8_t a, int* fd) { (void)p; (void)a; *fd = 1; return LGW_I2C_SUCCESS; }
int i2c_linuxdev_close(int fd) { (void)fd; return LGW_I2C_SUCCESS; }
int stts751_configure(int fd, uint8_t a) { (void)fd; (void)a; return LGW_I2C_SUCCESS; }
int stts751_get_temperature(int fd, uint8_t a, float* t) { (void)fd; (void)a; return lgw_com_get_temperature(t); }
int ad5338r_configure(int fd, uint8_t a) { (void)fd; (void)a; return LGW_I2C_ERROR; }
int ad5338r_write(int fd, uint8_t a, uint8_t b[static AD5338R_CMD_SIZE]) { (void)fd; (void)a; (void)b; return LGW_I2C_ERROR; }

int lgw_lbt_start(const struct lgw_conf_sx1261_s* s, const struct lgw_pkt_tx_s* p) { (void)s; (void)p; return -1; }
int lgw_lbt_stop(void) { return -1; }
int lgw_lbt_tx_status(uint8_t c, bool* ok) { (void)c; *ok = false; return -1; }
int sx1261_connect(lgw_com_type_t t, const char* p) { (void)t; (void)p; return -1; }
int sx1261_disconnect(void) { return 0; }
int sx1261_load_pram(void) { return -1; }
int sx1261_calibrate(uint32_t f) { (void)f; return -1; }
int sx1261_setup(void) { return -1; }
int sx1261_set_rx_params(uint32_t f, uint8_t b) { (void)f; (void)b; return -1; }
int sx1261_spectral_scan_start(uint16_t n) { (void)n; return -1; }
int sx1261_spectral_scan_status(lgw_spectral_scan_status_t* s) { (void)s; return -1; }
int sx1261_spectral_scan_get_results(int8_t o, int16_t* l, uint16_t* r) { (void)o; (void)l; (void)r; return -1; }
int sx1261_spectral_scan_abort(void) { return -1; }

void dbg_init_random(void) {}
void dbg_log_buffer_to_file(FILE* f, uint8_t* b, uint16_t n) { (void)f; (void)b; (void)n; }
void dbg_log_payload_diff_to_file(FILE* f, uint8_t* a, uint8_t* b, uint16_t n) { (void)f; (void)a; (void)b; (void)n; }
void dbg_generate_random_payload(uint32_t c, uint8_t* b, uint8_t n) { (void)c; (void)b; (void)n; }
int dbg_check_payload(struct lgw_conf_debug_s* c, FILE* f, uint8_t* p, uint8_t n, uint8_t i, uint8_t sf) { (void)c; (void)f; (void)p; (void)n; (void)i; (void)sf; return 0; }
