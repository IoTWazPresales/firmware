# HTTP API

Everything the app does goes through this API, so other programs can do it too. The address is `http://neurogrow.local/api/v1/` or the controller's IP address. Requests and replies are JSON. Errors have a status of 400 or higher and `{ "error": "text for a person" }`.

## Signing in

`POST login` with `{ "user": "...", "password": "..." }` returns a `token`. Send it as `Authorization: Bearer <token>`. Five wrong tries lock an address out for a minute. A viewer can only look, an operator can also change the grow, an admin everything.

The connection is not encrypted, as is usual for devices without a public name. Keep the controller on your own network and do not open it to the internet. For access from outside, use a VPN.

## Routes

| Route | What it does |
|---|---|
| `GET hello` | name of the controller, whether an account exists. No sign-in needed |
| `POST setup` | first account: `user`, `password`, `name`, `tz` |
| `GET state` | everything for the overview: areas, sensors with values, outputs, rules, alerts, board, wireless |
| `GET areas`, `POST areas`, `POST areas/<id>`, `DELETE areas/<id>` | the same for `sensors`, `outputs`, `rules`, `drivers`, `crops` |
| `POST areas/<id>/crop` | `{ "crop", "stage", "day" }` |
| `POST outputs/<id>/mode` | `{ "mode": "on" \| "off" \| "auto", "seconds": 3600, "level": 1 }`. Goes back to automatic by itself |
| `POST outputs/<id>/reset` | after a safety lock |
| `POST sensors/<id>/calibrate` | `{ "value": "ph", "points": [[measured, true], ...] }` or `{ "value", "actual" }` |
| `GET history?series=soil.moisture&from=&to=&points=300` | without `series`: the list of names |
| `GET events` | activity log |
| `POST alerts/<key>/ack` | mute an alert |
| `POST scan`, `GET scan` | look for sensors on the wired connectors |
| `POST try` | `{ "driver": {...} or "id", "conn": {...} }`: read a sensor once without adding it |
| `POST wireless/pair` | let a relay board pair for two minutes |
| `wireless/nodes[/<id>]`, `wireless/devices[/<eui>]` | relay boards and Wi-Fi relays, LoRaWAN sensors |
| `GET settings`, `POST settings`, `users`, `GET backup`, `POST backup`, `POST time`, `POST resume`, `POST restart`, `POST factory-reset` | admin only |
| `GET wifi`, `POST wifi`, `GET wifi/scan` | network of the controller |
| `POST firmware` | a `firmware.bin` as the body. Files for another board are refused |

## Sensors that send their own values

`POST push/<device>?key=<key>` with any JSON, for example from ESPHome, Tasmota rules, Home Assistant or a script. The key is under System. The device then shows up when you add a sensor.

```
curl -d '{"temperature": 24.1, "humidity": 61}' "http://neurogrow.local/api/v1/push/tent-node?key=KEY"
```

## Over the USB cable

The same API works on the serial port at 115200 baud, one request per line: `<method> <path> <token or -> [json]`, for example `GET hello`. The emulator test uses this.
