// Everything on the board outside the processor, and everything you can plug into it. The processor runs
// the real firmware (simulator/chip); this file answers it the way the chips, jumpers and wires would.
// Circuit: neurogrow/NeuroGrow_v20.sch. Runs in the browser and, for the tests, in Node.
(function (root) {
'use strict';
const PORTS = [   // sensor connector, processor pin, pull-up jumper, signal jumper, power jumper, resettable fuse
  { x: 'X5', pin: 1, pull: 'JP19', mode: 'JP9', power: 'JP10', fuse: 'F8' }, { x: 'X6', pin: 2, pull: 'JP20', mode: 'JP11', power: 'JP12', fuse: 'F9' }, { x: 'X7', pin: 4, pull: 'JP21', mode: 'JP13', power: 'JP14', fuse: 'F10' },
  { x: 'X8', pin: 5, pull: 'JP22', mode: 'JP15', power: 'JP16', fuse: 'F11' }, { x: 'X9', pin: 6, pull: 'JP23', mode: 'JP17', power: 'JP18', fuse: 'F12' }];
const I2C = [{ x: 'X10', ch: 0 }, { x: 'X11', ch: 1 }, { x: 'X12', ch: 2 }, { x: 'X13', ch: 3 }];
const RS485 = [{ x: 'X2', tx: 39, term: 'JP1', led: 1 }, { x: 'X1', tx: 42, term: 'JP2', led: 0 }];
const OUTS = [{ x: 'X20', pin: 15, supply: 'JP3', fuse: 'F2', led: 'LED3' }, { x: 'X21', pin: 16, supply: 'JP4', fuse: 'F3', led: 'LED4' }, { x: 'X22', pin: 17, supply: 'JP5', fuse: 'F4', led: 'LED5' }, { x: 'X23', pin: 18, supply: 'JP6', fuse: 'F5', led: 'LED6' }];
const RELAYS = [{ x: 'X24', bit: 0, supply: 'JP7', fuse: 'F6', led: 'LED7' }, { x: 'X25', bit: 1, supply: 'JP8', fuse: 'F7', led: 'LED8' }];
const DIMS = [{ x: 'X26', dims: [0, 1] }, { x: 'X27', dims: [2, 3] }];   // 0-10 V dimming outputs, new on v20
const PIN_USE = { 0: 'BOOT button', 1: 'X5 signal', 2: 'X6 signal', 3: 'Relay chip interrupt', 4: 'X7 signal', 5: 'X8 signal', 6: 'X9 signal', 7: 'Status lights', 8: 'I2C data', 9: 'I2C clock', 10: 'Gateway card select', 11: 'Gateway card data out', 12: 'Gateway card clock', 13: 'Gateway card data in', 14: 'Gateway card reset', 15: 'Output 1 (X20)', 16: 'Output 2 (X21)', 17: 'Output 3 (X22)', 18: 'Output 4 (X23)', 21: 'X1 receive', 39: 'X2 send', 40: 'X2 receive', 41: 'X2 direction', 42: 'X1 send', 47: 'X1 direction', 48: 'I2C switch reset' };

// What can be plugged in. v: [name, unit, lowest, highest, start]. Supply: volts it needs, and volts that destroy it.
const THINGS = {
  port: {
    soil: { name: 'Capacitive soil moisture sensor', driver: 'soil_analog', needs: 3.2, burns: 6, v: [['Soil moisture', '%', 0, 100, 48]], supply: '5V', mode: 'direct' },
    ds18b20: { name: 'DS18B20 temperature probe', driver: 'ds18b20', needs: 3, burns: 6, v: [['Temperature', '°C', -10, 60, 21]], supply: '3.3V', mode: 'direct', wantsPull: true },
    dht22: { name: 'DHT22 temperature and humidity', driver: 'dht22', needs: 3.2, burns: 6.5, v: [['Temperature', '°C', -10, 60, 24], ['Humidity', '%', 0, 100, 60]], supply: '3.3V', mode: 'direct', pull: 10 },
    leak: { name: 'Water leak switch', driver: 'leak', contact: v => v[0] > 0, v: [['Water on the floor', 'yes/no', 0, 1, 0]], mode: 'direct' },
    float: { name: 'Tank float switch', driver: 'float_low', contact: v => v[0] > 0, v: [['Tank has water', 'yes/no', 0, 1, 1]], mode: 'direct' },
    flow: { name: 'Water flow meter (YF-S201)', driver: 'flow', needs: 4.5, burns: 26, v: [['Flow', 'L/min', 0, 30, 0]], supply: '5V', mode: 'direct', pull: 10 },
    v10: { name: 'Sensor with 0-10 V signal', driver: 'any_0_10v', needs: 11, burns: 30, v: [['Signal', 'V', 0, 10, 5]], supply: '24V', mode: '0-10V' },
    ma20: { name: 'Sensor with 4-20 mA signal', driver: 'any_4_20ma', needs: 9, burns: 32, v: [['Signal', 'mA', 0, 22, 12]], supply: '24V', mode: '4-20mA' },
    volt: { name: 'Any 0-3.3 V signal', driver: 'analog_linear', v: [['Signal', 'V', 0, 3.3, 1.5]], mode: 'direct' },
  },
  i2c: {
    sht31: { name: 'SHT31 air temperature and humidity', driver: 'sht3x', addr: [0x44, 0x45], v: [['Temperature', '°C', -10, 60, 24], ['Humidity', '%', 0, 100, 58]] },
    scd41: { name: 'SCD41 CO2, temperature and humidity', driver: 'scd4x', addr: [0x62], v: [['CO2', 'ppm', 350, 5000, 800], ['Temperature', '°C', -10, 60, 24.5], ['Humidity', '%', 0, 100, 57]] },
    bh1750: { name: 'BH1750 light level', driver: 'bh1750', addr: [0x23, 0x5C], v: [['Light', 'lux', 0, 54000, 12000]] },
    ezo_ph: { name: 'Atlas pH circuit', driver: 'ezo_ph', addr: [0x63], v: [['pH', '', 0.5, 14, 6.1]] },
    ezo_ec: { name: 'Atlas conductivity circuit', driver: 'ezo_ec', addr: [0x64], v: [['EC', 'mS/cm', 0, 10, 1.8]] },
  },
  rs485: {
    soil7in1: { name: '7-in-1 soil probe', driver: 'soil7in1', addr: 1, baud: 9600, v: [['Soil moisture', '%', 0, 100, 45], ['Temperature', '°C', -10, 60, 21], ['EC', 'µS/cm', 0, 5000, 1350], ['pH', '', 3, 9, 6.4], ['Nitrogen', 'mg/kg', 0, 1000, 82], ['Phosphorus', 'mg/kg', 0, 1000, 36], ['Potassium', 'mg/kg', 0, 1000, 145]] },
    par_485: { name: 'PAR light sensor', driver: 'par_485', addr: 1, baud: 4800, v: [['Light', 'µmol/m²/s', 0, 2500, 450]] },
    xymd02: { name: 'XY-MD02 air temperature and humidity', driver: 'xymd02', addr: 1, baud: 9600, v: [['Temperature', '°C', -10, 60, 24], ['Humidity', '%', 0, 100, 60]] },
    co2_485: { name: 'CO2, temperature and humidity transmitter', driver: 'co2_485', addr: 1, baud: 4800, v: [['CO2', 'ppm', 350, 5000, 800], ['Temperature', '°C', -10, 60, 24], ['Humidity', '%', 0, 100, 60]] },
  },
  load: {
    led: { name: 'LED grow light strip', volts: 24, amps: 3.2, dims: true }, fan: { name: 'Fan', volts: 12, amps: 0.9, dims: true }, pump: { name: 'Water pump', volts: 12, amps: 1.4 },
    valve: { name: 'Solenoid valve', volts: 24, amps: 0.35 }, doser: { name: 'Dosing pump', volts: 12, amps: 0.4 }, lamp: { name: 'Test lamp', volts: 24, amps: 0.2, dims: true },
  },
  dim: { lamp: { name: 'Lamp driver with a 0-10 V dimming input' } },
};
const RAILS = { '24V': 24, '12V': 12, '5V': 5, '3.3V': 3.3 };
const FAULTS = { port: { ok: 'Works', cut: 'Cable cut', short: 'Supply shorted to ground' }, i2c: { ok: 'Works', cut: 'Cable cut', hang: 'Holds the data line down' }, rs485: { ok: 'Works', cut: 'Cable cut', swap: 'A and B swapped' }, dim: { ok: 'Works', cut: 'Dimming wire cut' }, load: { ok: 'Works', cut: 'Cable cut', stuck: 'Blocked or running dry', short: 'Short circuit' } };

const crcS = (a, b) => { let c = 0xFF; for (const x of [a, b]) { c ^= x; for (let i = 0; i < 8; i++) c = c & 128 ? (c << 1 ^ 0x31) & 255 : c << 1 & 255; } return c; };
const word = v => { v = Math.max(0, Math.min(65535, Math.round(v))); return [v >> 8, v & 255, crcS(v >> 8, v & 255)]; };
const crc16 = d => { let c = 0xFFFF; for (const x of d) { c ^= x; for (let i = 0; i < 8; i++) c = c & 1 ? c >> 1 ^ 0xA001 : c >> 1; } return c; };
const crc8 = d => { let c = 0; for (let b of d) for (let i = 0; i < 8; i++) { const m = (c ^ b) & 1; c >>= 1; if (m) c ^= 0x8C; b >>= 1; } return c; };
const hex = d => Array.from(d, x => x.toString(16).padStart(2, '0').toUpperCase()).join(' ');
const bcd = v => Math.floor(v / 10) << 4 | v % 10, unbcd = v => (v >> 4) * 10 + (v & 15);
const near = (v, a) => v + (Math.random() * 2 - 1) * a;

// One processor from power-on to the next reset. After a reset a fresh copy starts, only the flash storage stays.
class Chip {
  constructor(program, hands, flash) { this.program = program; this.hands = hands; this.flash = flash; this.m = null; this.dead = false; this.reset = 0; }
  async start(reason) {
    const m = await this.program({ world: this.hands, print: () => {}, printErr: s => this.hands.print(s + '\n') });
    if (this.dead) return;
    try { m.FS.mkdir('/fs'); } catch { /* there */ }
    for (const [p, d] of this.flash) { const dir = p.slice(0, p.lastIndexOf('/')); try { m.FS.mkdir(dir); } catch { /* there */ } m.FS.writeFile(p, d); }
    m._chip_start(reason); this.m = m;
  }
  run(us) {
    if (!this.m || this.dead) return;
    try { if (this.m._chip_run(us)) this.stop(); }
    catch (e) { this.hands.print('Guru Meditation Error: ' + (e && e.message || e) + '\n'); this.stop(); this.hands.chipReset(4); }
  }
  save() {
    if (!this.m) return; this.flash.clear(); const fs = this.m.FS;
    const walk = d => { for (const n of fs.readdir(d)) { if (n === '.' || n === '..') continue; const p = d + '/' + n; if (fs.isDir(fs.stat(p).mode)) walk(p); else this.flash.set(p, fs.readFile(p)); } };
    walk('/fs');
  }
  stop() { if (!this.dead) { this.save(); this.dead = true; } }
  bytes(d, f) { const p = this.m._malloc(d.length); this.m.HEAPU8.set(d, p); const r = f(p, d.length); this.m._free(p); return r; }
}

class Board {
  constructor(programs, options = {}) {
    this.programs = programs; this.epoch0 = options.epoch || Math.floor(Date.now() / 1000);
    this.us = 0;                                   // time since the simulation began, the board may be off
    this.usb = false; this.v24 = false; this.battery = true; this.card = true; this.held = {};
    this.jumpers = {}; for (const p of PORTS) { this.jumpers[p.mode] = 'direct'; this.jumpers[p.power] = 'none'; this.jumpers[p.pull] = false; } for (const o of [...OUTS, ...RELAYS]) this.jumpers[o.supply] = 'none'; this.jumpers.JP1 = this.jumpers.JP2 = true;
    this.fuses = {}; for (const f of ['F1', ...OUTS.map(o => o.fuse), ...RELAYS.map(o => o.fuse), ...PORTS.map(o => o.fuse)]) this.fuses[f] = { ok: true, hot: 0 };
    this.plugs = {}; for (const c of [...PORTS, ...I2C, ...RS485, ...OUTS, ...RELAYS, ...DIMS]) this.plugs[c.x] = [];
    this.filterNf = options.filterNf === undefined ? 0.33 : options.filterNf;
    this.dac = [0, 0, 0, 0]; this.leds = new Array(12).fill(0); this.events = []; this.bus = []; this.uart = ''; this.flash = new Map(); this.rtc = { ok: false, at: 0, base: 0 };
    this.wifi = { on: true, internet: true, ssid: 'HomeWiFi', pass: 'growgrow', channel: 6 }; this.phone = 'home'; this.net = { ap: false, up: false, ssid: '', ip: '192.168.4.1', staIp: '', ch: 1 };
    this.relayBoard = { inputs: [false, false, false, false], power: false, flash: new Map(), pins: {}, button: false, ch: 1, mac: '24DC C3A1 B2C4'.replace(/ /g, ''), mute: false, log: '' };
    this.shelly = { on: false, relay: false, offAt: 0, ip: '192.168.1.60' }; this.ble = { on: false, temperature: 23.4, humidity: 55 };
    this.lse = { on: false, m: null, next: 0, moisture: 41, temperature: 20, ec: 480, rxAt: 0 };
    this.mac = '7CDFA1E3B2C4'; this.waiting = new Map(); this.ids = 0; this.booting = 0; this.boots = 0; this.lines = {};
    this.chipOff();
  }
  // ---------------------------------------------------------------- power ---
  get v5() { return this.usb || this.v24 && this.fuses.F1.ok; }
  rail(name) { return name === '3.3V' ? (this.v5 ? 3.3 : 0) : name === '5V' ? (this.v5 ? 5 : 0) : name in RAILS ? (this.v24 && this.fuses.F1.ok ? RAILS[name] : 0) : 0; }
  say(text, kind = 'info') { const l = this.events[this.events.length - 1]; if (l && l.text === text) { l.times = (l.times || 1) + 1; l.us = this.us; return; } this.events.push({ us: this.us, text, kind }); if (this.events.length > 200) this.events.shift(); if (this.onEvent) this.onEvent(text, kind); }
  trace(where, text, ok = true) { this.bus.push({ us: this.us + this.ahead(), where, text, ok }); if (this.bus.length > 400) this.bus.splice(0, 100); }
  ahead() { return this.chip && this.chip.m && this.runFrom !== undefined ? this.chip.m._chip_us() - this.runFrom : 0; }
  plugUsb(on) { this.usb = on; this.say(on ? 'USB cable plugged in: 5 V and 3.3 V are on' : 'USB cable out'); this.powerChanged(); }
  plug24(on) { this.v24 = on; this.say(on ? '24 V supply on: 24 V, 12 V, 5 V and 3.3 V are on' : '24 V supply off'); this.powerChanged(); }
  powerChanged() {
    if (this.v5 && !this.powered) { this.powered = true; this.expanderReset(); this.ads = { ptr: 0, reg: [0, 0x8583, 0x8000, 0x7FFF] }; this.leds.fill(0); this.dac = [0, 0, 0, 0]; if (!this.battery) this.rtc.ok = false; this.boot(1); }
    if (!this.v5 && this.powered) { this.powered = false; this.kill(); this.leds.fill(0); if (!this.battery) this.rtc.ok = false; }
  }
  chipOff() { this.pins = {}; this.pwms = {}; this.muxSel = 0; this.expanderReset(); this.i2cState = {}; this.wires = {}; this.dhts = {}; this.net = { ...this.net, ap: false, up: false }; }
  kill() { if (this.chip) { this.chip.stop(); this.chip = null; } this.chipOff(); this.booting = 0; for (const w of this.waiting.values()) w.reject(new Error('no answer')); this.waiting.clear(); }
  async boot(reason) {
    this.kill(); if (!this.v5) return;
    if (this.held.reset) { this.nextReason = reason; return; }
    if (this.held.boot && reason === 1) { this.say('The processor started with BOOT held down: it waits for new firmware over USB. Press RESET to start normally', 'warn'); this.uart += 'waiting for download\n'; return; }
    const mine = this.booting = ++this.ids; this.boots++;
    const why = { 1: 'power-on or RESET', 3: 'the firmware asked for it', 4: 'the program crashed', 6: 'the watchdog' }[reason] || reason; this.say('Processor starts (' + why + ')', reason === 4 || reason === 6 ? 'bad' : 'info');
    this.uart += 'ESP-ROM:esp32s3-20210327\nrst:0x' + reason.toString(16) + ',boot:0x8 (SPI_FAST_FLASH_BOOT)\n';
    const chip = new Chip(this.programs.main, this.hands(), this.flash); this.chip = chip; await chip.start(reason);
    if (this.booting !== mine) chip.dead = true;
  }
  press(button, down) {   // RESET and BOOT
    this.held[button] = down; if (button !== 'reset' || !this.v5) return;
    if (down) { this.kill(); this.say('RESET pressed: every output and relay lets go'); } else this.boot(1);
  }
  // ---------------------------------------------------------- the processor's hands ---
  hands() {
    const b = this;
    return {
      pinMode: (p, m) => { (b.pins[p] = b.pins[p] || { level: 0, at: 0 }).mode = m; },
      pinWrite: (p, l, us) => { if (p === 48 && !l) b.muxSel = 0; const s = b.pins[p] = b.pins[p] || { mode: 0, level: 0, at: 0 }; if (s.level !== l) { if (l && s.mode === 0x13) b.released(p, us, us - s.at); s.level = l; s.at = us; } },
      pinRead: (p, us) => b.readPin(p, us), pwm: (p, d) => { b.pwms[p] = d; }, adc: p => b.adc(p), pulses: (p, us) => b.pulses(p, us),
      i2c: (a, w, n) => b.i2c(a, w, n), uart: (tx, d, baud, mode) => b.rs485(tx, d, baud, mode),
      oneWire: (p, op, v) => b.oneWire(p, op, v), oneWireRom: (p, i) => { const d = b.probe(p); return d && i === 0 ? d.rom : null; },
      leds: c => { b.leds = Array.from(c); }, cardReady: () => b.cardOn() && !(b.pins[14] && b.pins[14].level), loraDown: (d, at) => b.loraDown(d, at),
      air: (to, d) => b.airFromMain(to, d), print: s => { b.uart += s; if (b.uart.length > 60000) b.uart = b.uart.slice(-40000); if (b.onUart) b.onUart(s); },
      chipReset: r => { b.resetWanted = r; }, httpReply: (id, status, type, body) => { const w = b.waiting.get(id); b.waiting.delete(id); if (w) w.resolve({ code: parseInt(status), type, bytes: body, body: new TextDecoder().decode(body) }); },
      ask: (what, arg) => b.ask(what, arg),
    };
  }
  ask(what, arg) {
    switch (what) {
      case 'mac': return this.mac;
      case 'net': this.net = JSON.parse(arg); return '';
      case 'channel': return '';
      case 'rssi': return this.wifi.on && arg === this.wifi.ssid ? String(Math.round(near(-54, 3))) : '0';
      case 'stations': return this.phone === 'board' && this.net.ap ? '1' : '0';
      case 'scan': return JSON.stringify([...(this.wifi.on ? [{ ssid: this.wifi.ssid, bssid: '50:C7:BF:10:20:30', rssi: Math.round(near(-54, 3)), channel: this.wifi.channel, sec: 3 }] : []), { ssid: 'Neighbour 2.4', bssid: '98:DA:C4:77:10:02', rssi: -81, channel: 11, sec: 3 }]);
      case 'join': { const q = JSON.parse(arg); if (!this.wifi.on || q.ssid !== this.wifi.ssid) return '{"state":1}'; if (q.pass !== this.wifi.pass) return '{"state":4}'; return JSON.stringify({ state: 3, bssid: '50:C7:BF:10:20:30', channel: this.wifi.channel }); }
      case 'internet time': return this.wifi.internet ? String(Math.floor(this.epoch0 + this.us / 1e6)) : '0';
      case 'bluetooth': { if (!this.ble.on) return '[]'; const t = Math.round(this.ble.temperature * 10) & 0xFFFF, m = 'A4C138112233'; return JSON.stringify([{ mac: m, name: 'ATC_112233', rssi: Math.round(near(-66, 4)), service: '181A', data: m + [t >> 8, t & 255, Math.round(this.ble.humidity), 87, 0x0B, 0xB8, 1].map(x => x.toString(16).padStart(2, '0')).join('') }]); }
      case 'heard': return to => to, this.relayHears(arg) ? '1' : '0';
      case 'http': return String(this.outside(JSON.parse(arg)));
    }
    return '';
  }
  outside({ url, body }) {   // the board calls something else on the network
    const u = new URL(url); if (!this.net.up) return -1;
    if (u.hostname === this.shelly.ip) {
      if (!this.shelly.on) return -1;
      const on = /turn=on|on=true/.test(url), t = +(/(?:timer|toggle_after)=(\d+)/.exec(url) || [0, 0])[1];
      if (on !== this.shelly.relay) this.say('Shelly plug switches ' + (on ? 'on' : 'off')); this.shelly.relay = on; this.shelly.offAt = on && t ? this.us + t * 1e6 : 0; return 200;
    }
    if (!this.wifi.internet) return -1;
    this.say('Message sent to ' + u.hostname + (body ? ': ' + body.slice(0, 160) : '')); return 200;
  }
  // -------------------------------------------------------------- sensor ports ---
  thing(d) { return THINGS[d.kind][d.type]; }
  portOf(pin) { return PORTS.find(p => p.pin === pin); }
  portSupply(p) { return this.fuses[p.fuse].ok ? this.rail(this.jumpers[p.power]) : 0; }
  alive(p, d) { const t = this.thing(d), v = this.portSupply(p); return d.fault !== 'cut' && d.fault !== 'short' && !d.burnt && (!t.needs || v >= t.needs); }
  adc(pin) {   // millivolts at the processor pin
    const p = this.portOf(pin); if (!p) return 0;
    const d = this.plugs[p.x][0], mode = this.jumpers[p.mode]; let v, r = 0.5;                       // volts at the terminal, output resistance in kilo-ohm
    if (d && this.alive(p, d)) {
      const x = d.v[0];
      if (d.type === 'soil') { v = 2.6 - 0.014 * near(x, 0.4); r = 10; } else if (d.type === 'volt') v = x; else if (d.type === 'v10') v = Math.min(x, this.portSupply(p) - 1);
      else if (d.type === 'ma20') v = mode === '4-20mA' ? near(x, 0.01) * 0.15 : mode === '0-10V' ? Math.min(this.portSupply(p) - 2, x * 43) : this.portSupply(p) - 2;
      else if (this.thing(d).contact) v = this.thing(d).contact(d.v) ? 0 : undefined; else if (d.pull) v = 3.3;
    }
    const up = this.jumpers[p.pull] && this.v5;                        // 4.7k to 3.3 V on the terminal
    if (up) { if (v === undefined) v = mode === '4-20mA' ? 0.1 : 3.3 * (mode === '0-10V' ? 43 / 47.7 : 1); else if (d.type === 'ma20' && mode === '4-20mA') v = (v / 0.15 + 3.3 / 4.7) / (1 / 0.15 + 1 / 4.7); else v = (v / r + 3.3 / 4.7) / (1 / r + 1 / 4.7); }
    if (v === undefined) return mode === 'direct' || mode === 'none' ? Math.max(0, near(140, 90)) : 0;       // nothing there: the open input drifts, a jumpered one is pulled down
    if (mode === '4-20mA' && d.type !== 'ma20') v *= 0.15 / (0.15 + r);
    if (mode === '0-10V') v *= 10 / 43;
    if (v > 3.35) this.warnOnce(p, 'clamp', p.x + ': more than 3.3 V on the signal. The protection holds it, but the reading is useless. Check jumper ' + p.mode);
    return Math.min(near(v, 0.003) * 1000, 3150);
  }
  warnOnce(p, k, text) { const key = p.x + k; if (this.lines[key]) return; this.lines[key] = 1; this.say(text, 'warn'); }
  pullUp(p, d) { let g = 1 / 45; if (this.jumpers[p.pull]) g += 1 / 4.7; if (d && d.pull) g += 1 / d.pull; return 1 / g; }        // kilo-ohm, with the processor's own 45k
  rise(p, d) { return (this.pullUp(p, d) + 1) * this.filterNf * 1.386; }                       // microseconds until the pin sees a 1
  readPin(pin, us) {
    if (pin === 0) return this.held.boot ? 0 : 1;
    const s = this.pins[pin] || {}, p = this.portOf(pin); if (!p) return s.level || 0;
    if ((s.mode === 3 || s.mode === 0x13) && !s.level) return 0;
    const d = this.plugs[p.x][0], w = this.dhts[pin];
    if (w && us < w.end) { const t = us - w.start; if (t < 0) return us - w.free >= w.rise ? 1 : 0; for (const [a, b] of w.high) if (t >= a && t < b) return t - a >= w.rise ? 1 : 0; return 0; }
    if (this.jumpers[p.mode] === '0-10V' || this.jumpers[p.mode] === '4-20mA') return 0;                   // those resistors pull the line down
    if (d && this.alive(p, d)) { const t = this.thing(d); if (t.contact) return t.contact(d.v) ? 0 : 1; if (d.type === 'soil' || d.type === 'volt') return this.adc(pin) > 1650 ? 1 : 0; }
    return s.mode === 5 || s.mode === 0x13 || d && d.pull || this.jumpers[p.pull] ? 1 : 0;
  }
  released(pin, us, low) {   // the processor let the line go after holding it low: a DHT22 answers
    const p = this.portOf(pin), d = p && this.plugs[p.x][0]; if (!d || d.type !== 'dht22' || low < 800 || !this.alive(p, d) || this.jumpers[p.mode] !== 'direct') return;
    const h = Math.round(near(d.v[1], 0.2) * 10), t = Math.round(near(d.v[0], 0.05) * 10), a = [h >> 8, h & 255, (Math.abs(t) >> 8) | (t < 0 ? 128 : 0), Math.abs(t) & 255]; a.push((a[0] + a[1] + a[2] + a[3]) & 255);
    let x = 80; const high = [[80, 160]]; x = 160; for (const b of a) for (let i = 7; i >= 0; i--) { const n = b >> i & 1 ? 70 : 26; high.push([x + 50, x + 50 + n]); x += 50 + n; }
    this.dhts[pin] = { free: us, start: us + 30, end: us + 30 + x + 50, high, rise: this.rise(p, d) }; this.slowWarning(p, d, 20);
  }
  slowWarning(p, d, limit) { if (this.rise(p, d) > limit) this.warnOnce(p, 'slow', p.x + ': the signal needs ' + Math.round(this.rise(p, d)) + ' µs to rise (input filter ' + this.filterNf + ' nF' + ', pull-up ' + this.pullUp(p, d).toFixed(0) + 'k), too slow for this sensor. Fit the pull-up jumper ' + p.pull); }
  probe(pin) { const p = this.portOf(pin), d = p && this.plugs[p.x][0]; if (!d || d.type !== 'ds18b20' || !this.alive(p, d) || this.jumpers[p.mode] !== 'direct') return null; this.slowWarning(p, d, 10); return this.rise(p, d) > 10 ? null : d; }
  oneWire(pin, op, v) {
    const d = this.probe(pin); if (!d) return op === 2 ? 255 : 0;
    const s = this.wires[pin] = this.wires[pin] || {}; const now = this.us + this.ahead();
    if (op === 0) { s.q = []; s.out = []; return 1; }
    if (op === 1) {
      s.q.push(v); const q = s.q, i = q[0] === 0x55 ? 9 : q[0] === 0xCC ? 1 : 99; if (q.length !== i + 1) return 0;
      if (q[0] === 0x55 && !d.rom.every((x, k) => x === q[k + 1])) return 0;
      if (v === 0x44) { d.at = now; d.t = Math.round(near(d.v[0], 0.05) * 16); }
      if (v === 0xBE) { const t = d.at !== undefined && now - d.at > 740000 ? d.t & 0xFFFF : 0x550; s.out = [t & 255, t >> 8, 0x4B, 0x46, 0x7F, 0xFF, 0x0C, 0x10]; s.out.push(crc8(s.out)); }
      return 0;
    }
    return s.out && s.out.length ? s.out.shift() : 255;
  }
  pulses(pin, us) {
    const p = this.portOf(pin), d = p && this.plugs[p.x][0]; if (!d || d.type !== 'flow') return 0;
    const dt = us - (d.seen === undefined || d.seen > us ? us : d.seen); d.seen = us; if (!this.alive(p, d) || this.jumpers[p.mode] !== 'direct') return 0;
    d.count = (d.count || 0) + d.v[0] * 7.5 * dt / 1e6; const n = Math.floor(d.count); d.count -= n; return n;
  }
  // ----------------------------------------------------------------------- I2C ---
  expanderReset() { this.exp = { ptr: 0, reg: [0, 0, 0xFF, 0xFF, 0, 0, 0xFF, 0xFF] }; }
  expOut(bit) { return !(this.exp.reg[6] >> bit & 1) && !!(this.exp.reg[2] >> bit & 1); }
  cardOn() { return this.card && this.v5 && this.expOut(6); }
  i2c(addr, w, rn) {
    const r = this.i2cMain(addr, w, rn), where = addr === 0x74 ? 'Relay chip' : addr === 0x70 ? 'I2C switch' : addr === 0x48 ? 'Current meter' : addr === 0x68 ? 'Clock' : addr === 0x60 ? 'Dimmers' : this.muxPort();
    if (r || !this.scanning(addr, w, rn)) this.trace(where, '0x' + addr.toString(16) + (w.length ? ' write ' + hex(w) : '') + (rn ? ' read ' + (r ? hex(r) : '') : '') + (r ? '' : ' no answer'), !!r);
    return r;
  }
  scanning(a, w, rn) { return !w.length && !rn; }
  muxPort() { const i = [0, 1, 2, 3, 4].filter(i => this.muxSel >> i & 1); return i.length ? i[0] === 4 ? 'Gateway card' : I2C[i[0]].x : 'I2C'; }
  i2cMain(addr, w, rn) {
    const mux = !(this.pins[48] && this.pins[48].mode === 3 && !this.pins[48].level);      // IO48 low holds the switch in reset
    if (!mux) this.muxSel = 0;
    for (const p of I2C) if (this.muxSel >> p.ch & 1 && this.plugs[p.x].some(d => d.fault === 'hang')) return null;
    if (addr === 0x74) {
      const e = this.exp; if (w.length) { e.ptr = w[0] & 7; for (let i = 1; i < w.length; i++) { this.exp.reg[e.ptr] = w[i]; e.ptr ^= 1; } this.relaysMoved(); }
      if (!rn) return []; e.reg[0] = e.reg[2] & ~e.reg[6] | e.reg[6] & 0x90; return Array.from({ length: rn }, () => { const v = e.reg[e.ptr]; e.ptr ^= 1; return v; });
    }
    if (addr === 0x70) { if (!mux) return null; if (w.length) this.muxSel = w[0]; return rn ? [this.muxSel] : []; }
    if (addr === 0x48) {
      const a = this.ads; if (w.length) { a.ptr = w[0] & 3; if (w.length > 2) { a.reg[a.ptr] = w[1] << 8 | w[2]; if (a.ptr === 1 && w[1] & 0x80) { const ch = (w[1] >> 4 & 7) - 4; a.reg[0] = ch >= 0 ? Math.round(Math.min(32767, Math.max(0, near(this.amps(ch) * 0.5, 0.002)) / 4.096 * 32768)) : 0; } } }
      return rn ? [a.reg[a.ptr] >> 8, a.reg[a.ptr] & 255].slice(0, rn) : [];
    }
    if (addr === 0x68) return this.clock(w, rn);
    if (addr === 0x60) {      // MCP4728: channel, reference and gain, value
      for (let i = 0; i + 2 < w.length; i += 3) if ((w[i] & 0xF8) === 0x40) this.dac[w[i] >> 1 & 3] = ((w[i + 1] & 15) << 8 | w[i + 2]) * (w[i + 1] & 0x80 ? w[i + 1] & 0x10 ? 1 : 0.5 : 0.8);
      return rn ? new Array(rn).fill(0xC0) : [];
    }
    if (this.muxSel >> 4 & 1 && addr === 0x39 && this.cardOn()) { if (w.length) this.sts = w[0]; const t = Math.round(near(41, 0.3) * 256); return rn ? [this.sts === 0 ? t >> 8 : this.sts === 2 ? t & 0xC0 : 0] : []; }
    const all = I2C.filter(p => this.muxSel >> p.ch & 1).flatMap(p => this.plugs[p.x]).filter(d => d.addr === addr && d.fault !== 'cut');
    if (!all.length || !this.v5) return null;
    const a = all.map(d => this.i2cThing(d, w, rn)); if (a.length > 1 && a.every(Boolean)) return a[0].map((x, i) => a.reduce((y, z) => y & z[i], 255)); return a[0];   // same address twice: the zeros win
  }
  clock(w, rn) {
    const c = this.clk = this.clk || { ptr: 0, st: 0x88 }, now = () => Math.floor(c.base + (this.us + this.ahead() - c.at) / 1e6);
    if (w.length) {
      c.ptr = w[0]; const r = w.slice(1);
      if (c.ptr === 0 && r.length >= 7) { c.base = Date.UTC(2000 + unbcd(r[6]), unbcd(r[5] & 31) - 1, unbcd(r[4]), unbcd(r[2] & 63), unbcd(r[1]), unbcd(r[0])) / 1000; c.at = this.us + this.ahead(); this.rtc.ok = true; }
      if (c.ptr === 0x0F && r.length) c.st = r[0];
    }
    if (!rn) return []; if (c.base === undefined) { c.base = 946684800; c.at = 0; }
    const t = new Date(now() * 1000), reg = new Array(19).fill(0); [bcd(t.getUTCSeconds()), bcd(t.getUTCMinutes()), bcd(t.getUTCHours()), t.getUTCDay() + 1, bcd(t.getUTCDate()), bcd(t.getUTCMonth() + 1), bcd(t.getUTCFullYear() - 2000)].forEach((v, i) => { reg[i] = v; });
    reg[15] = this.rtc.ok ? c.st & 0x7F : c.st | 0x80; reg[17] = 24; return Array.from({ length: rn }, (_, i) => reg[(c.ptr + i) % 19]);
  }
  i2cThing(d, w, rn) {
    const cmd = w.length > 1 ? w[0] << 8 | w[1] : w[0], v = d.v; let o = d.out || [];
    if (w.length) {
      o = [];
      if (d.type === 'sht31') { if (cmd === 0x2400) o = [...word((near(v[0], 0.05) + 45) / 175 * 65535), ...word(near(v[1], 0.3) / 100 * 65535)]; else if (cmd === 0xF32D) o = word(0x8010); else if (w.length < 2) return null; }
      if (d.type === 'scd41') { if (cmd === 0xEC05) o = [...word(near(v[0], 8)), ...word((near(v[1], 0.05) + 45) / 175 * 65535), ...word(near(v[2], 0.3) / 100 * 65535)]; if (cmd === 0x3682) o = [...word(0xF896), ...word(0x9F07), ...word(0x3BBE)]; }
      if (d.type === 'bh1750') { const x = Math.min(65535, Math.round(near(v[0], v[0] * 0.004) * 1.2)); if (cmd === 0x20) d.last = [x >> 8, x & 255]; o = d.last || [0, 0]; }
      if (d.type === 'ezo_ph' || d.type === 'ezo_ec') { const s = w[0] === 0x52 ? d.type === 'ezo_ph' ? near(v[0], 0.01).toFixed(2) : near(v[0] * 1000, 4).toFixed(0) : w[0] === 0x49 ? (d.type === 'ezo_ph' ? '?I,pH,2.12' : '?I,EC,2.15') : ''; o = [1, ...Array.from(s, c => c.charCodeAt(0))]; while (o.length < 20) o.push(0); }
      d.out = o;
    }
    if (rn > o.length) return null; return o.slice(0, rn);
  }
  // -------------------------------------------------------------------- RS-485 ---
  rs485(tx, d, baud, mode) {
    const p = RS485.find(p => p.tx === tx); if (!p) return null; let a = null;
    if (this.rail('12V')) { const all = this.plugs[p.x].filter(t => t.addr === d[0] && t.baud === baud && t.fault === 'ok' && mode === 0x800001c).map(t => this.modbusThing(t, d)).filter(Boolean); a = all.length > 1 ? all[0].map((x, i) => x & (all[1][i] || 0)) : all[0]; }
    else if (this.plugs[p.x].length) this.warnOnce(p, 'no12', p.x + ' has no 12 V for its sensors: the 24 V supply is off');
    this.trace(p.x, baud + ' baud, sent ' + hex(d) + (a ? ', got ' + hex(a) : ', no answer'), !!a); return a;
  }
  modbusThing(t, d) {
    if (d.length !== 8 || crc16(d.slice(0, 6)) !== (d[6] | d[7] << 8)) return null;
    const reg = d[2] << 8 | d[3], n = d[4] << 8 | d[5], v = t.v, fn = t.type === 'xymd02' ? 4 : 3;
    const map = { soil7in1: { 6: v[3] * 100, 18: v[0] * 10, 19: v[1] * 10, 21: near(v[2], 10), 30: v[4], 31: v[5], 32: v[6] }, par_485: { 0: near(v[0], 3) }, xymd02: { 1: near(v[0], 0.05) * 10, 2: near(v[1], 0.2) * 10 }, co2_485: { 0: near(v[2], 0.2) * 10, 1: near(v[1], 0.05) * 10, 2: near(v[0], 6) } }[t.type];
    let o = [t.addr, d[1]];
    if (d[1] !== fn) o = [t.addr, d[1] | 128, 1]; else { o.push(n * 2); for (let i = 0; i < n; i++) { if (!(reg + i in map)) { o = [t.addr, d[1] | 128, 2]; break; } const x = Math.round(map[reg + i]) & 0xFFFF; o.push(x >> 8, x & 255); } }
    const c = crc16(o); return [...o, c & 255, c >> 8];
  }
  // --------------------------------------------------------- outputs and relays ---
  duty(ch) { const p = this.pins[OUTS[ch].pin]; return !this.v5 || !this.chip ? 0 : OUTS[ch].pin in this.pwms ? this.pwms[OUTS[ch].pin] : p && p.mode === 3 && p.level ? 1 : 0; }
  loadAmps(d, volts) { if (!d || d.burnt || d.fault === 'cut' || !volts) return 0; if (d.fault === 'short') return 12; const f = d.fault === 'stuck' ? 0.02 : 1; return d.amps * Math.min(1.4, volts / d.volts) * f; }
  amps(ch) { const o = OUTS[ch]; return this.duty(ch) * this.loadAmps(this.plugs[o.x][0], this.fuses[o.fuse].ok ? this.rail(this.jumpers[o.supply]) : 0); }
  relayOn(i) { return this.v5 && this.expOut(RELAYS[i].bit); }
  relaysMoved() { for (let i = 0; i < 2; i++) { const on = this.relayOn(i); if (on !== !!this['r' + i]) { this['r' + i] = on; this.clicks = (this.clicks || 0) + 1; } } }
  relayLoad(i) {   // the load on a relay: is it running, and how much does it draw
    const r = RELAYS[i], d = this.plugs[r.x][0]; if (!d) return { on: false, amps: 0, volts: 0 };
    const closed = this.relayOn(i) !== (d.contact === 'NC'), own = this.jumpers[r.supply] === 'none', volts = this.fuses[r.fuse].ok ? own ? (d.own ? d.volts : 0) : this.rail(this.jumpers[r.supply]) : 0;
    const amps = closed ? this.loadAmps(d, volts) : 0; return { on: amps > 0, amps, volts: closed ? volts : 0, own };
  }
  loadState(x) { const o = OUTS.findIndex(o => o.x === x); if (o >= 0) { const v = this.fuses[OUTS[o].fuse].ok ? this.rail(this.jumpers[OUTS[o].supply]) : 0; return { on: this.amps(o) > 0.0001, amps: this.amps(o), volts: v, duty: this.duty(o) }; } return this.relayLoad(RELAYS.findIndex(r => r.x === x)); }
  electricity(s) {   // heat, fuses and damage, a few times a second
    const heat = (name, amps, limit, what) => { const f = this.fuses[name]; if (!f.ok) return; f.hot = Math.max(0, f.hot + (amps > limit ? (amps / limit) ** 2 * s : -s)); if (f.hot > 12) { f.ok = false; f.hot = 0; this.say('Fuse ' + name + ' has blown: ' + what, 'bad'); if (name === 'F1') this.powerChanged(); } };
    let total = 0;
    OUTS.forEach((o, i) => { const a = this.amps(i); total += a * this.rail(this.jumpers[o.supply]) / 24; heat(o.fuse, a, 5, 'too much current on ' + o.x); this.overvolt(o, a > 0.001 && this.rail(this.jumpers[o.supply])); });
    RELAYS.forEach((r, i) => { const l = this.relayLoad(i); if (!l.own) total += l.amps * l.volts / 24; heat(r.fuse, l.amps, 10, 'too much current on ' + r.x); this.overvolt(r, l.volts); });
    heat('F1', total, 15, 'the board drew ' + total.toFixed(0) + ' A from the 24 V supply'); this.total = total;
    for (const p of PORTS) {
      const d = this.plugs[p.x][0], f = this.fuses[p.fuse], v = this.rail(this.jumpers[p.power]);
      if (d && d.fault === 'short' && v) { if (f.ok) { f.ok = false; this.say(p.x + ': the resettable fuse ' + p.fuse + ' cut the shorted sensor supply', 'warn'); } }
      else if (!f.ok) { f.ok = true; this.say(p.x + ': the resettable fuse ' + p.fuse + ' has recovered'); }
      const t = d && this.thing(d); if (d && f.ok && t.burns && v > t.burns && !d.burnt && d.fault !== 'cut') { d.burnt = true; this.say(p.x + ': ' + v + ' V destroyed the ' + t.name + '. It is made for ' + (t.supply || '') + '. Check jumper ' + p.power, 'bad'); }
    }
  }
  overvolt(o, volts) { const d = this.plugs[o.x][0]; if (!d || d.burnt || !volts || volts <= d.volts * 1.5) return; d.over = (d.over || 0) + 1; if (d.over > 8) { d.burnt = true; this.say(o.x + ': ' + volts + ' V destroyed the ' + this.thing(d).name + ' made for ' + d.volts + ' V. Check jumper ' + o.supply, 'bad'); } }
  dimVolts(ch) { return this.v24 && this.v5 && this.fuses.F1.ok && this.expOut(7) ? Math.min(10.2, this.dac[ch] * 0.0025) : 0; }
  dimLamp(d) { const fed = d.feed === 'always' || this.relayOn(d.feed === 'X24' ? 0 : 1), v = d.fault === 'cut' ? 10 : this.dimVolts(d.ch); return { on: fed, volts: v, light: fed ? Math.max(0.1, v / 10) : 0 }; }   // an open dimming input means full light
  // --------------------------------------------------------------- plugging in ---
  kindOf(x) { return PORTS.some(p => p.x === x) ? 'port' : I2C.some(p => p.x === x) ? 'i2c' : RS485.some(p => p.x === x) ? 'rs485' : DIMS.some(p => p.x === x) ? 'dim' : 'load'; }
  attach(x, type, extra = {}) {
    const kind = this.kindOf(x), t = THINGS[kind][type]; if (!t) throw new Error('Nothing called ' + type);
    const d = { kind, type, fault: 'ok', v: (t.v || []).map(v => v[4]) };
    if (kind === 'port') { d.pull = t.pull; if (type === 'ds18b20') { d.rom = [0x28, 0xFF, 0x64, 0x1E, Math.floor(Math.random() * 256), Math.floor(Math.random() * 256), 0x03]; d.rom.push(crc8(d.rom)); } }
    if (kind === 'i2c') d.addr = t.addr[0]; if (kind === 'rs485') { d.addr = t.addr; d.baud = t.baud; } if (kind === 'load') { d.volts = t.volts; d.amps = t.amps; d.contact = 'NO'; }
    if (kind === 'dim') { const all = DIMS.find(p => p.x === x).dims; d.ch = all.find(c => !this.plugs[x].some(o => o.ch === c)); if (d.ch === undefined) throw new Error('Both dimmers of ' + x + ' are in use'); d.colour = ['white', 'red', 'blue', 'farred'][d.ch]; d.feed = 'X25'; }
    Object.assign(d, extra); if (kind === 'i2c' || kind === 'rs485' || kind === 'dim') this.plugs[x].push(d); else this.plugs[x] = [d];
    for (const k of Object.keys(this.lines)) if (k.startsWith(x)) delete this.lines[k];
    this.say(t.name + ' connected to ' + x); return d;
  }
  detach(x, i = 0) { const [d] = this.plugs[x].splice(i, 1); if (d) this.say(this.thing(d).name + ' removed from ' + x); }
  setJumper(j, v) { this.jumpers[j] = v; const p = [...PORTS, ...OUTS, ...RELAYS].find(p => p.mode === j || p.power === j || p.pull === j || p.supply === j); if (p) for (const k of Object.keys(this.lines)) if (k.startsWith(p.x)) delete this.lines[k]; }
  replaceFuse(f) { this.fuses[f] = { ok: true, hot: 0 }; this.say('Fuse ' + f + ' replaced'); if (f === 'F1') this.powerChanged(); }
  // ------------------------------------------------------------ wireless things ---
  relayHands() {
    const r = this.relayBoard, b = this;
    return { pinMode: () => {}, pinWrite: (p, l) => { r.pins[p] = l; }, pinRead: p => p === 9 ? r.button ? 0 : 1 : [1, 2, 3, 15].includes(p) ? r.inputs[[1, 2, 3, 15].indexOf(p)] ? 0 : 1 : r.pins[p] || 0, pwm() {}, adc: () => 0, pulses: () => 0, i2c: () => null, uart: () => null, oneWire: () => 0, oneWireRom: () => null, leds() {}, cardReady: () => false, loraDown() {},
      air: (to, d) => { if (b.mainHears(to)) b.chip.bytes(d, (p, n) => b.chip.m.ccall('chip_air', null, ['string', 'number', 'number', 'number'], [r.mac, p, n, Math.round(near(-58, 3))])); },
      print: s => { r.log = (r.log + s).slice(-4000); }, chipReset: x => { r.again = x; }, httpReply() {}, ask: (w, a) => { if (w === 'mac') return r.mac; if (w === 'channel') r.ch = +a; if (w === 'heard') return b.mainHears(a) ? '1' : '0'; return w === 'rssi' ? '0' : '[]'; } };
  }
  mainHears(to) { return this.chip && this.chip.m && !this.chip.dead && !this.relayBoard.mute && this.relayBoard.ch === (this.net.ch || 1) && (to === this.mac || to === 'FFFFFFFFFFFF'); }
  relayHears(to) { const r = this.relayBoard; return !!(r.chip && r.chip.m && !r.chip.dead) && !r.mute && r.ch === (this.net.ch || 1) && (to === r.mac || to === 'FFFFFFFFFFFF'); }
  airFromMain(to, d) { const r = this.relayBoard; if (this.relayHears(to)) r.chip.bytes(d, (p, n) => r.chip.m.ccall('chip_air', null, ['string', 'number', 'number', 'number'], [this.mac, p, n, -60])); }
  relayPower(on) { const r = this.relayBoard; r.power = on; if (r.chip) r.chip.stop(); r.chip = null; r.pins = {}; if (on) this.relayStart(1); this.say('Wireless relay board ' + (on ? 'switched on' : 'switched off')); }
  relayStart(why) { const r = this.relayBoard; r.pins = {}; r.chip = new Chip(this.programs.relay, this.relayHands(), r.flash); return r.chip.start(why); }
  relayStates() { return [10, 11, 22, 23].map(p => this.relayBoard.power && this.relayBoard.pins[p] === 1); }
  async loraSensor(on) { this.lse.on = on; if (on && !this.lse.m) { this.lse.m = await this.programs.relay({ world: {} }); this.lse.m._lse_forget(Math.floor(Math.random() * 30000)); } this.lse.next = this.us + 2e6; }
  loraSend() {
    const l = this.lse, m = l.m, n = m._lse_send(near(l.moisture, 0.3), l.temperature, near(l.ec, 6)), p = m._lse_buffer(), d = m.HEAPU8.slice(p, p + n); l.next = this.us + (m._lse_joined() ? 600e6 : 30e6); l.rxAt = this.chip && this.chip.m ? this.chip.m._chip_us() : 0;
    const got = this.chip && this.chip.m && !this.chip.dead && this.chip.bytes(d, (q, k) => this.chip.m._chip_lora(q, k)); l.sent = { us: this.us, heard: !!got, bytes: n }; this.trace('LoRaWAN', (m._lse_joined() ? 'sensor report, ' : 'sensor asks to join, ') + n + ' bytes' + (got ? '' : ', nobody listens'), !!got);
  }
  loraDown(d, at) { const l = this.lse; this.trace('LoRaWAN', 'answer sent, ' + d.length + ' bytes'); if (!l.on || !l.m) return; const wait = at - l.rxAt; if (Math.abs(wait - 5e6) > 60000 && Math.abs(wait - 1e6) > 60000) { this.say('LoRaWAN answer at the wrong moment (' + Math.round(wait / 1000) + ' ms), the sensor did not listen', 'warn'); return; } const p = l.m._malloc(d.length); l.m.HEAPU8.set(d, p); if (l.m._lse_receive(p, d.length)) { l.next = this.us + 8e6; this.say('The LoRaWAN soil sensor has joined'); } l.m._free(p); }
  // -------------------------------------------------------------------- running ---
  step(ms) {   // everything moves on by this much
    let left = ms * 1000;
    while (left > 0) {
      const us = Math.min(left, 20000); left -= us;
      if (this.chip && this.chip.m) { this.runFrom = this.chip.m._chip_us(); this.chip.run(us); }
      this.runFrom = undefined; this.us += us;
      if (this.relayBoard.chip) this.relayBoard.chip.run(us);
      if (this.relayBoard.again) { const why = this.relayBoard.again; this.relayBoard.again = 0; this.relayStart(why); }
      if (this.resetWanted) { const r = this.resetWanted; this.resetWanted = 0; this.boot(r); }
      if ((this.tick = (this.tick || 0) + us) >= 200000) { this.electricity(this.tick / 1e6); this.tick = 0; }
      if (this.shelly.offAt && this.us > this.shelly.offAt) { this.shelly.relay = false; this.shelly.offAt = 0; this.say('Shelly plug switched itself off: it heard nothing from the board'); }
      if (this.lse.on && this.lse.m && this.us > this.lse.next) this.loraSend();
      if (this.phone === 'board' && !this.net.ap && this.chip && this.chip.m && !this.booting0) { this.apGone = (this.apGone || 0) + us; if (this.apGone > 20e6) { this.phone = 'home'; this.apGone = 0; this.say('The setup network is gone: your phone went back to ' + this.wifi.ssid); } } else this.apGone = 0;
    }
  }
  reachable() { return !!(this.chip && this.chip.m && !this.chip.dead) && (this.phone === 'board' ? this.net.ap : this.wifi.on && this.net.up); }
  request(method, uri, body = '', token = '') {   // what the phone's browser does
    return new Promise((resolve, reject) => {
      if (!this.reachable()) { setTimeout(() => reject(new Error('no answer')), 300); return; }
      const id = ++this.ids; this.waiting.set(id, { resolve, reject });
      if (!this.chip.m.ccall('chip_http', 'number', ['number', 'string', 'string', 'string', 'string'], [id, method, uri, token, body])) { this.waiting.delete(id); reject(new Error('no answer')); }
    });
  }
  key(line) { if (this.chip && this.chip.m) this.chip.m.ccall('chip_key', null, ['string'], [line + '\n']); }
  tasks() { return this.chip && this.chip.m ? this.chip.m.ccall('chip_tasks', 'string', [], []).trim().split('\n').map(l => l.split(',')) : []; }
  // A board with something on most connectors, as on a workbench
  example() {
    const J = (j, v) => { this.jumpers[j] = v; };
    J('JP10', '5V'); this.attach('X5', 'soil'); J('JP12', '5V'); this.attach('X6', 'soil', { v: [55] }); J('JP14', '24V'); J('JP13', '4-20mA'); this.attach('X7', 'ma20'); this.attach('X8', 'leak'); this.attach('X9', 'float');
    this.attach('X10', 'sht31'); this.attach('X11', 'scd41'); this.attach('X12', 'ezo_ph'); this.attach('X2', 'soil7in1'); this.attach('X1', 'par_485');
    J('JP3', '24V'); this.attach('X20', 'led'); J('JP4', '12V'); this.attach('X21', 'fan'); J('JP5', '12V'); this.attach('X22', 'pump'); J('JP6', '12V'); this.attach('X23', 'pump');
    J('JP7', '24V'); this.attach('X24', 'valve'); this.attach('X25', 'lamp', { own: true }); this.attach('X26', 'lamp'); this.attach('X26', 'lamp'); this.attach('X27', 'lamp');
    this.events = [];
  }
}
root.NeuroGrowBoard = { Board, PORTS, I2C, RS485, OUTS, RELAYS, DIMS, THINGS, FAULTS, PIN_USE, RAILS, hex };
if (typeof module !== 'undefined') module.exports = root.NeuroGrowBoard;
})(typeof window !== 'undefined' ? window : globalThis);
