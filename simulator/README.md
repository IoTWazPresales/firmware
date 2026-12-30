# Board simulator

One HTML file with the whole firmware from `src` inside, compiled for the browser. Everything around the processor is simulated: the pins, the I2C, RS-485 and SPI buses, every chip on the board, power, fuses, jumpers, the LoRaWAN card, Wi-Fi, Bluetooth and a wireless relay board (which runs its real program too). It follows the v20 schematic, drawn on the v19 layout.

```
npm ci --prefix fissioninterface
bash simulator/build.sh          # makes simulator/dist/index.html, needs Emscripten
node simulator/test.js           # tests, add a word to run only those with that word
```

Click a connector to plug something in, set its jumpers and break it on purpose (cut cable, short circuit, dead sensor). The app beside it is the real one and talks to the simulated board. "Start again with" chooses an empty board, a wired one, or one that is set up (user `admin`, password `simulator1`).

| File | Contents |
|---|---|
| `chip/` | stands in for the ESP32 libraries, with its own clock |
| `world.js` | the electronics and what can be plugged in. New sensors go into `THINGS` |
| `ui.js`, `ui.css` | the drawing and the panels |
| `board_layout.json` | positions of the parts, from the KiCad file with `tools/board_from_kicad.py` |

What it does not show: how well the radio works, heat, noise, exact timing, and whether a real board is soldered well.
