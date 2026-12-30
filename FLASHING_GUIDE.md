# Putting the firmware on a board

## 1. Get the file

Every build makes `factory.bin`, one file with everything in it. Take it from the latest **Build** run under Actions on GitHub, or build it yourself with [PlatformIO](https://platformio.org): `pio run -e neurogrow_v19` puts it in `.pio/build/neurogrow_v19/`.

## 2. Write it

With PlatformIO: `pio run -e neurogrow_v19 -t erase -t upload`.

Without it: open https://espressif.github.io/esptool-js/ in Chrome or Edge, connect, erase the flash, then write `factory.bin` at address `0x0`.

**Erase the first time.** A board that ran the old firmware has another flash layout and still holds the old Wi-Fi password. If the computer does not see a new NeuroGrow board, hold BOOT while plugging in USB.

## 3. First start

1. The controller opens the Wi-Fi network **NeuroGrow-XXXX**, password **setup12345678**. Join it with a phone. The setup page opens by itself, or go to http://192.168.4.1
2. Choose the admin password and time zone.
3. Under **WiFi Connection**, choose your Wi-Fi. From then on it is at http://neurogrow.local

Later updates: **System, Upload Firmware**, with the file `firmware.bin` (not `factory.bin`). If the new version does not start properly, the controller goes back to the old one.

Forgot the password: hold the button for ten seconds. It forgets accounts and Wi-Fi and keeps your grow.

## First test on the bench

Do this before connecting pumps, heaters or mains voltage.

1. Power the board with nothing connected. No output may switch on.
2. **Control Panel, Add Relay Control:** add one device per connector, switch each on and off by hand, and measure or listen.
3. Pull the power while an output is on. After the restart it must be off until a rule or you switch it on.
4. Plug in one I2C and one RS-485 sensor and choose **Devices, Add Sensor**. It should be found by itself.
5. Under **Automations**, connect one sensor and one device, then unplug the sensor. The output must go off and an alert must appear.
6. Board v20, lights: add the relay that switches the lamp as Grow Lights and give it a dimmer in its settings. Measure 0 to 10 V between pin 1 (or 2) and pin 3 of X26 and X27 while you change the brightness, before you connect the lamp.
7. Gateway card: **System** should say it listens on eight channels.

## Jumpers at the sensor ports of the NeuroGrow board

| Sensor | Jumper |
|---|---|
| up to 3.1 V, switches, pulses, DS18B20 | 1-2 |
| 0-10 V, also 0-5 V | 3-4 |
| 4-20 mA | two jumpers: 1-2 and 5-6 |

The app tells you the jumper numbers when you add a sensor. Choose the same under **Input**. The controller cannot see how a jumper is set.

Each port also has a jumper for the supply of the sensor (3.3, 5, 12 or 24 V). **Fit only one, and check the voltage on the label of the sensor first:** the wrong one destroys it. Board v20 has one more jumper per port, JP19 to JP23, a pull-up for DS18B20, DHT22, switches and pulse outputs. Fit it only together with 1-2.

On board v19, DS18B20 and DHT22 do not work at X5 to X9, because the filter there is too slow for them. Board v20 fixes that.

## Lights

- LED strips for 24 V: one colour per output X20 to X23. Up to 5 A per output, less if you set a limit.
- Lamps with a 0-10 V input (v20): pins 1 and 2 of X26 and X27 are the four dimmers, pin 3 is ground. The lamp is switched by a relay or contactor, because 0 V only means the lowest brightness.
- The relays on the board are for low voltage. Switch mains through a contactor or a wireless relay, and have mains wiring done by an electrician.

## FireBeetle 2 ESP32-E pins

| Function | Pins |
|---|---|
| Relays 1 to 4 (on when low) | D2, D3, D6, D7 (GPIO 25, 26, 14, 13) |
| Analog ports 1 to 4 | A0, A1, A2, A3 (GPIO 36, 39, 34, 35) |
| Digital and DS18B20 ports 5 and 6 | GPIO 4, 15 |
| I2C | SDA 21, SCL 22 |
| RS-485 converter | TX 23, RX 19, direction 18 |

## Wireless relay board

The board to buy is the **Olimex ESP32-C6-EVB**: four relays and four inputs. Build `relay_olimex_c6` and write its `factory.bin` at address `0x0` like above, over the USB-C socket. If the computer does not see the board, hold BUT1 while plugging it in. Other boards: `relay_olimex_evb`, `relay_firebeetle2`.

**Pair it:** its light blinks fast while it waits. Choose **System, Wireless, Pair a relay board** in the app. To pair it again, start the board first, then hold BUT1 for three seconds. Pair at home and not next to strangers: the key travels once through the air, unprotected, at that moment. If the controller falls silent, the relays switch off within a minute.

**Test before connecting loads:** switch each relay from the Control Panel and listen for the click. Then switch the controller off and wait: every relay must go off within a minute.

**Power:** USB-C, or 8 to 50 V DC at its power input, so the 24 V supply of the main board works too. The relays only switch: they do not give out power. Have mains wiring done by an electrician, in a closed box.

**Inputs:** they react to a voltage of 5 to 30 V, not to a bare switch. Wire + of the supply through the float or leak switch to + of the input, and - of the supply to - of the input. Mind the + and - marks. In the app choose **Devices, Add Sensor, Wireless, Wi-Fi** and close the switch once: the input then appears in the list.

## If something goes wrong

Open the serial monitor at 115200 baud: `pio device monitor`.

| Message | Meaning |
|---|---|
| `Storage failed` | settings cannot be kept. Erase the flash and write `factory.bin` again |
| `The gateway card does not answer` | card not seated or no power. It is tried again every few minutes |
| starts again and again | send the text from the monitor, it says where the program stopped |
