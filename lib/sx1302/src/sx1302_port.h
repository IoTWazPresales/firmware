#pragma once
// What the Semtech library needs from the board. Fill this in before lgw_start().
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct {
  // One SPI transfer with chip select held low: sends tx, stores what comes back in rx (may be NULL). 0 = done
  int (*spi)(const uint8_t* tx, uint8_t* rx, size_t n);
  void (*wait_us)(uint32_t us);
  float (*temperature)(void);   // of the card in Celsius, used to correct the signal strength
} sx1302_port_t;
extern sx1302_port_t sx1302_port;
#ifdef __cplusplus
}
#endif
