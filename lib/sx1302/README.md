Semtech's `libloragw` 2.1.0 (https://github.com/Lora-net/sx1302_hal, BSD licence in LICENSE.TXT) for a microcontroller.

- `sx1302_port.c` replaces the Linux SPI, I2C, USB and waiting code. The SX1261, SX125x and full duplex parts of the reference design are not supported: the LR1302 card has two SX1250 radios.
- `loragw_aux.c`: the waiting functions moved to the port.
- `loragw_sx1302.c`: waiting for the card's two small processors has a time limit, the check of the loaded program uses static memory instead of 8 kB of stack.
- `loragw_sx1302_rx.c`: a card that is missing or resets reads as 0xFFFF bytes received, which wrote past the buffer. Packet lengths are checked too, and the debug dump no longer stops the program.

Every change is marked "NeuroGrow" in the source.
