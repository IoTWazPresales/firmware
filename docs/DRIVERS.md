# Adding any sensor without new firmware

A sensor type is a small JSON file. It says how to talk to the sensor and how to turn the reply into numbers. The controller checks the file when you save it, and you can try it on the real sensor before saving: **Sensors, Add a sensor, Pick the type myself, Mine is not here**. The wizard fills in the file for you. This page is for writing one by hand or having an AI assistant write one: give it this page and the datasheet.

```json
{ "id": "my_co2", "name": "My CO2 sensor", "maker": "Acme", "bus": "modbus", "addresses": [1], "baud": 9600,
  "read": [ { "fn": 4, "reg": 0, "count": 2 } ],
  "values": [
    { "id": "co2", "label": "CO2", "quantity": "co2", "unit": "ppm", "at": 0, "min": 200, "max": 10000 },
    { "id": "temperature", "label": "Air temperature", "quantity": "air_temp", "unit": "°C", "at": 2, "type": "s16be", "expr": "x/10", "min": -40, "max": 80 } ] }
```

## The file

| Field | Meaning |
|---|---|
| `id` | 1 to 32 letters, digits, `-` or `_` |
| `name`, `maker` | shown in the app |
| `bus` | `i2c`, `modbus` (RS-485), `analog`, `digital`, `pulse`, `onewire` (DS18B20), `dht`, `lorawan`, `ble` (Bluetooth), `push` (Wi-Fi) |
| `addresses` | I2C or Modbus addresses as decimal numbers. Needed for I2C |
| `baud`, `parity` | Modbus only. 9600 and `"N"` when left out |
| `input` | analog only: `"0-10v"` or `"4-20ma"` for sensors that need that jumper setting on the NeuroGrow board. Left out for signals up to 3.1 V |
| `init`, `read` | steps, see below. `init` runs once after power-on |
| `detect` | `{ "steps": [...], "equals": "hex" }`: how to recognise the sensor for certain. With it, the sensor is set up automatically when it is plugged in |
| `values` | up to 40 measurements |

## Steps

I2C, bytes are written as hex:

- `{ "write": "24 00" }` sends bytes
- `{ "read": 6 }` reads bytes. `"from": "F7"` first sends a register number. `"crc": "sensirion"` checks and removes the check byte after every two bytes
- `{ "delay": 20 }` waits milliseconds, at most 5000
- `{ "waitBit": { "reg": "71", "mask": 128, "want": 0, "timeout": 500 } }` waits until the bits of a register have a value

Modbus: `{ "reg": 6, "count": 2, "fn": 3 }`. `fn` is 3 (holding registers, the default) or 4 (input registers). Register numbers start at 0: a datasheet's 40001 is register 0.

The replies of all reads are put behind each other, and `at` counts bytes from the start of that. A Modbus register is two bytes. Analog, digital, pulse, 1-Wire and DHT sensors need no steps.

## Values

| Field | Meaning |
|---|---|
| `id` | letters, digits and `_`. Later formulas can use it as a name |
| `label`, `unit` | shown in the app |
| `quantity` | what it measures, so that areas, crops and automations know what to do with it |
| `at`, `type` | where the number starts, and how it is written |
| `expr` | formula, with `x` as the raw number. `x` alone when left out |
| `min`, `max` | anything outside is rejected as a fault. Always fill these in: they keep a broken sensor from switching a pump |
| `required` | `true`: when this value is rejected, the whole reading is |
| `hidden` | `true`: only used in other formulas |

**Types:** `u8 s8 u16be u16le s16be s16le u24be u24le u32be u32le s32be s32le f32be f32le f32bs ascii`. `s` is signed, `be` has the high byte first (most sensors), `f32` is a decimal number, `f32bs` one with its two registers swapped, `ascii` a number sent as text. `u16be` when left out.

**What `x` is on simple ports:** analog: millivolts at the connector, or milliamperes with `"input": "4-20ma"`. No current is reported as a broken wire. Digital: 0 or 1. Pulse: pulses per second, or with `"at": 1` the pulses since the last reading. DHT: `at` 0 is temperature, 1 is humidity.

**Quantities** the crop templates and rules use: `air_temp humidity co2 par lux soil_moisture soil_temp soil_ec soil_ph ph ec tds water_temp level tank_empty leak flow pressure nitrogen phosphorus potassium battery`. Another name works too, it is shown as it is.

**Formulas:** `+ - * / ^ ( )`, comparisons, `&& ||`, `a ? b : c`, and `abs sqrt exp ln log10 round floor pow min max clamp(x,low,high) map(x,from1,from2,to1,to2) band(x,bits) shr(x,places)`.

Sensors with calibration numbers inside (BME280 and similar) list them once with `coefRead` (steps) and `coef` (like `values`). The formulas can then use them by name.

## Wireless sensors

**All wireless types:** `"stale": 600` calls the sensor lost after that many seconds of silence.

**LoRaWAN:** `"bus": "lorawan"`, `"fport": 2` for messages on one port only (0 is any). The bytes of the message are read like a reply:

```json
{ "id": "my_lora_soil", "name": "My LoRaWAN soil sensor", "bus": "lorawan", "fport": 2,
  "values": [ { "id": "moisture", "label": "Soil moisture", "quantity": "soil_moisture", "unit": "%", "at": 4, "expr": "x/100", "min": 0, "max": 100 } ] }
```

Two common self-describing formats: `"format": "lpp"` (Cayenne) and `"format": "tlv"` (Milesight and others). There each value has a `tag`, the channel and type bytes in hex, instead of `at`:

```json
{ "id": "my_tlv", "name": "My Milesight style sensor", "bus": "lorawan", "format": "tlv",
  "values": [ { "id": "temperature", "label": "Air temperature", "quantity": "air_temp", "unit": "°C", "tag": "03 67", "type": "s16le", "expr": "x/10", "min": -40, "max": 85 } ] }
```

**Bluetooth:** sensors that broadcast their values. `ble` needs one of `company` (manufacturer number), `service` (16 bit number in hex) or `name` (start of the name). `at` counts from the first byte after that number:

```json
{ "id": "my_ble", "name": "My Bluetooth sensor", "bus": "ble", "ble": { "service": "181a" },
  "values": [ { "id": "temperature", "label": "Air temperature", "quantity": "air_temp", "unit": "°C", "at": 6, "type": "s16be", "expr": "x/10", "min": -40, "max": 85 } ] }
```

**Wi-Fi:** a device sends JSON to the controller, see [API.md](API.md#sensors-that-send-their-own-values). `path` picks the number, for example `"path": "data.temp"`. Without it the value's `id` is used:

```json
{ "id": "my_push", "name": "My ESPHome node", "bus": "push",
  "values": [ { "id": "temperature", "label": "Air temperature", "quantity": "air_temp", "unit": "°C", "path": "data.temp", "min": -40, "max": 85 } ] }
```

## Not possible

Sensors that need a secret or encrypted exchange, and sensors on a bus the board does not have (CAN, SPI). For most of these an RS-485 version or a converter exists. The FireBeetle has no 0-10 V and 4-20 mA inputs, there the analog ports take 0 to 3.1 V.
