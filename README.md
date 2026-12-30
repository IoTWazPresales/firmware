# NeuroGrow controller

Firmware for the NeuroGrow grow room controller. It reads sensors, runs pumps, fans, lights and heaters by rules and crop plans, keeps history, and shows all of it on a web page that lives on the controller. It works without internet and without a cloud account.

**Try it without hardware:** the board simulator is one web page with the whole firmware inside, running on a simulated ESP32-S3. You see the board with its connectors, chips, jumpers, fuses and relays, plug sensors and devices in, and use the app next to it. Build it with `simulator/build.sh`, more in [simulator/README.md](simulator/README.md).

## What it does

- **Areas:** any number of rooms, tents or beds, each with its own sensors, crop, stage and targets. Pumps and lights can be shared.
- **Any sensor:** 43 types are built in, more are added in the app from a form or a small file, without new firmware ([docs/DRIVERS.md](docs/DRIVERS.md)). Wired I2C and RS-485 sensors are found and set up when they are plugged in.
- **Wireless:** LoRaWAN sensors directly on the controller (SX1302 gateway card), Bluetooth sensors, Wi-Fi sensors, own relay boards, Shelly and Tasmota relays.
- **Automations:** by value with separate on and off points, by time, by light cycle, as dose with a wait and a daily limit. Manual switching ends by itself.
- **Lighting:** brightness and up to eight colours per light, on the 24 V outputs (LED strips) or on 0-10 V dimmers (board v20). Colour mixes follow the crop stage, lights fade in and out like sunrise and sunset, and dim before the room gets too hot.
- **Safety:** outputs are off at power-on and when a sensor is lost. Longest run time, shortest pause, current limit, interlocks and a hot-room cut-out work in every mode.
- **Crops:** 20 templates (cannabis types, vegetables, fruit, herbs, grain) with targets per growth stage. Copy and change them freely. They are starting points, not laws.
- **Also:** alerts to a phone through a webhook, history and charts, backup and restore, users with three roles, activity log, updates over the air that undo themselves when the new version does not start.

## Boards

| Build | Board |
|---|---|
| `neurogrow_v19` | NeuroGrow main board v19 and v20, ESP32-S3 with 16 MB flash. It finds out by itself whether the 0-10 V dimmers of v20 are there |
| `firebeetle2` | DFRobot FireBeetle 2 ESP32-E, for testing on a workbench |
| `relay_olimex_c6` | wireless relay board with 4 relays and 4 inputs, on the Olimex ESP32-C6-EVB |
| `relay_firebeetle2`, `relay_olimex_evb` | the same on other boards |

How to put it on a board: [FLASHING_GUIDE.md](FLASHING_GUIDE.md). Pins are in `src/board.h`.

## Where things are

| Folder | Contents |
|---|---|
| `lib/ngcore` | the control program: rules, safety, drivers, history, LoRaWAN server, API. Knows nothing about hardware |
| `src` | the hardware: pins, buses, storage, Wi-Fi, web server, radios |
| `lib/nggateway`, `lib/sx1302` | LoRaWAN gateway card (Semtech's library with a small port) |
| `relay_board` | program for wireless relay boards |
| `fissioninterface` | the web app, packed into `web/index.html.gz` with `python scripts/build_web.py` |
| `simulator` | the board simulator |
| `lib/ngsim` | stand-in hardware for the tests |
| `docs` | sensor files, HTTP API |

## Tests

```
pio test -e native                                        # control program and gateway software
pio run -e qemu && QEMU=<qemu-system-xtensa> python test/qemu/run.py   # the ESP32-S3 firmware in Espressif's emulator
CORE_ONLY=1 simulator/build.sh && node simulator/test.js     # the firmware on the simulated board
```

The web app started from [esp8266-react](https://github.com/rjwats/esp8266-react), see LICENSE.txt.
