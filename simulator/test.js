// Runs the real firmware on the virtual board: node simulator/test.js (after CORE_ONLY=1 simulator/build.sh)
const path = require('path'), assert = require('assert');
const { Board } = require('./world.js');
const sim = path.join(__dirname, '../.pio/sim/'), programs = { main: require(sim + 'main.js'), relay: require(sim + 'relay.js') };
const nap = () => new Promise(r => setTimeout(r, 5));
const run = async (b, s) => { for (let i = 0; i < s * 5; i++) { b.step(200); if (i % 25 === 0 || b.booting && !(b.chip && b.chip.m)) await nap(); } };
const started = async b => { for (let i = 0; i < 300 && !(b.chip && b.chip.m); i++) await nap(); await run(b, 6); };
let token = '';
const api = async (b, method, p, body, want = 200) => {
  let r; b.request(method, '/api/v1/' + p, body === undefined ? '' : JSON.stringify(body), token).then(x => { r = x; }, e => { r = { code: 0, body: '{"error":"no answer"}' }; });
  for (let i = 0; i < 400 && !r; i++) { b.step(50); await nap(); }
  assert.strictEqual(r && r.code, want, method + ' ' + p + ' ' + (r && r.body.slice(0, 300))); return JSON.parse(r.body || '{}');
};
const tests = [];
const test = (name, f) => tests.push([name, f]);
const fresh = async (setup, options) => { const b = new Board(programs, options); if (setup) setup(b); b.phone = 'board'; b.plug24(true); await started(b); token = ''; token = (await api(b, 'POST', 'setup', { user: 'admin', password: 'simulator1', tz: 'SAST-2' })).token; return b; };
const sensor = async (b, id, driver, conn, extra = {}) => api(b, 'POST', 'sensors', { id, driver, conn, area: '', ...extra });
const value = async (b, id, k = 0) => { const s = (await api(b, 'GET', 'state')).sensors.find(s => s.id === id); return s.status === 'ok' ? s.values[k].value : s.status + ' ' + (s.error || ''); };
const close = (a, b, d, what) => assert.ok(Math.abs(a - b) <= d, (what || '') + ' is ' + a + ' instead of ' + b);

test('starts, joins the home Wi-Fi and gets the time', async () => {
  const b = await fresh(); assert.ok(b.net.ap); assert.match(b.net.ssid, /^NeuroGrow/);
  await api(b, 'GET', 'wifi/scan?start=1'); await run(b, 12); const nets = await api(b, 'GET', 'wifi/scan'); assert.ok(nets.networks.some(n => n.ssid === 'HomeWiFi'), JSON.stringify(nets));
  await api(b, 'POST', 'wifi', { ssid: 'HomeWiFi', password: 'growgrow' }); await run(b, 20); assert.ok(b.net.up, 'joined'); b.phone = 'home';
  const s = await api(b, 'GET', 'state'); close(s.time, b.epoch0 + b.us / 1e6, 5, 'clock'); assert.ok(b.rtc.ok, 'battery clock set');
  b.plug24(false); await run(b, 3600); b.wifi.internet = false; b.plug24(true); await started(b); await run(b, 15);
  token = (await api(b, 'POST', 'login', { user: 'admin', password: 'simulator1' })).token; close((await api(b, 'GET', 'state')).time, b.epoch0 + b.us / 1e6, 5, 'clock from the battery');
  b.wifi.on = false; await run(b, 10); await api(b, 'GET', 'hello', undefined, 0); return b;
});
test('finds and reads what is plugged in', async () => {
  const b = await fresh(b => b.example()); b.detach('X6'); b.attach('X6', 'ds18b20'); b.setJumper('JP12', '3.3V'); b.setJumper('JP20', true);
  await api(b, 'POST', 'scan'); await run(b, 90); const f = (await api(b, 'GET', 'scan')).found; const by = d => f.find(x => x.drivers.includes(d)), have = (await api(b, 'GET', 'state')).sensors.map(s => s.driver); let n = 0;   // sure finds are added by themselves
  for (const d of ['sht3x', 'scd4x', 'ezo_ph', 'ds18b20', 'soil7in1']) assert.ok(have.includes(d) || by(d), d + ' not found in ' + JSON.stringify(f));
  for (const d of ['sht3x', 'scd4x', 'ezo_ph', 'ds18b20']) if (!have.includes(d)) await sensor(b, 's' + n++, d, by(d).conn);
  if (!have.includes('soil7in1')) await sensor(b, 'npk', 'soil7in1', { port: 0, addr: 1 }); await sensor(b, 'par', 'par_485', { port: 1, addr: 1 });
  await sensor(b, 'hand', 'ds18b20', { port: 1 }); await sensor(b, 'soil', 'soil_analog', { port: 0 }); await sensor(b, 'tank', 'any_4_20ma', { port: 2 }); await sensor(b, 'leak', 'leak', { port: 3 }); await sensor(b, 'empty', 'float_low', { port: 4 });
  await run(b, 60); const s = await api(b, 'GET', 'state'), v = (d, k = 0) => { const x = s.sensors.find(x => x.driver === d); assert.strictEqual(x.status, 'ok', d + ': ' + x.error); return x.values[k].value; };
  close(v('sht3x'), 24, 0.3); close(v('sht3x', 1), 58, 1); close(v('scd4x'), 800, 15); close(v('ezo_ph'), 6.1, 0.03); close(v('ds18b20'), 21, 0.2); close(await value(b, 'hand'), 21, 0.2); close(v('soil7in1'), 6.4, 0.05); close(v('par_485'), 450, 5);
  close(v('soil_analog'), 48, 2); close(v('any_4_20ma'), 50, 1); assert.equal(v('leak'), 0); assert.equal(v('float_low'), 0);
  assert.equal(b.leds[0], 0x1800, 'X1 light'); assert.equal(b.leds[3], 0x1800, 'X6 light'); assert.equal(b.leds[10], 0, 'X13 light');
  b.plugs.X10[0].fault = 'hang'; b.plugs.X8[0].v[0] = 1; await run(b, 90); assert.match(String(await value(b, s.sensors.find(x => x.driver === 'sht3x').id)), /lost|fail|error|stale/); close(await value(b, s.sensors.find(x => x.driver === 'scd4x').id), 800, 20, 'the next connector still works'); assert.equal(await value(b, 'leak'), 1);
  return b;
});
test('DHT22 and flow meter', async () => {
  const b = await fresh(b => { b.attach('X5', 'dht22'); b.setJumper('JP10', '3.3V'); b.attach('X6', 'flow', { v: [6] }); b.setJumper('JP12', '5V'); b.attach('X7', 'v10'); b.setJumper('JP14', '24V'); b.setJumper('JP13', '0-10V'); });
  await sensor(b, 'air', 'dht22', { port: 0 }); await sensor(b, 'flow', 'flow', { port: 1 }); await sensor(b, 'ten', 'any_0_10v', { port: 2 }); await run(b, 40);
  close(await value(b, 'air'), 24, 0.3); close(await value(b, 'air', 1), 60, 1); close(await value(b, 'flow'), 6, 0.3); close(await value(b, 'ten'), 50, 1); return b;
});
test('the first input filter was too slow for one-wire sensors', async () => {
  const b = await fresh(b => { b.attach('X5', 'dht22'); b.setJumper('JP10', '3.3V'); b.attach('X6', 'ds18b20'); b.setJumper('JP12', '3.3V'); b.setJumper('JP20', true); }, { filterNf: 10 });
  await sensor(b, 'air', 'dht22', { port: 0 }); await run(b, 40); assert.equal(typeof await value(b, 'air'), 'string'); assert.equal(b.probe(2), null); assert.ok(b.events.some(e => /too slow/.test(e.text))); return b;
});
test('outputs, relays, fuses and resets', async () => {
  const b = await fresh(b => b.example()); const mode = (id, m, level = 1) => api(b, 'POST', 'outputs/' + id + '/mode', { mode: m, seconds: 600, level });
  for (const [id, ch, type] of [['light', 0, 'light'], ['fan', 1, 'fan'], ['pump', 2, 'pump'], ['valve', 4, 'valve'], ['lamp', 5, 'light']]) await api(b, 'POST', 'outputs', { id, name: id, ch, type, dimmable: type === 'fan' });
  await mode('light', 'on'); await mode('valve', 'on'); await mode('fan', 'on', 0.5); await run(b, 5);
  close(b.amps(0), 3.2, 0.1); close(b.duty(1), 0.5, 0.02); assert.ok(b.relayOn(0) && b.loadState('X24').on, 'relay 1'); assert.ok(!b.relayOn(1));
  const o = (await api(b, 'GET', 'state')).outputs.find(o => o.id === 'light'); close(o.amps, 3.2, 0.2, 'measured current');
  b.press('reset', true); b.step(200); assert.ok(!b.relayOn(0) && !b.duty(0) && !b.loadState('X24').on, 'all off in reset'); b.press('reset', false); await started(b);
  token = (await api(b, 'POST', 'login', { user: 'admin', password: 'simulator1' })).token; assert.match(b.uart, /Ready/);
  await mode('pump', 'on'); await run(b, 2); b.plugs.X22[0].fault = 'short'; await run(b, 5); const p = (await api(b, 'GET', 'state')).outputs.find(o => o.id === 'pump'); assert.ok(!b.duty(2) && b.fuses.F4.ok, 'short circuit switched off before the fuse blows: ' + JSON.stringify(p) + b.events.map(e => e.text).slice(-3)); assert.ok(p.fault || p.locked || p.error || p.reason, JSON.stringify(p));
  b.setJumper('JP4', '24V'); await mode('fan', 'on'); await run(b, 8); assert.ok(b.plugs.X21[0].burnt, '24 V on a 12 V fan'); return b;
});
test('0-10 V dimming outputs', async () => {
  const b = await fresh(b => b.example()); await run(b, 15);
  await api(b, 'POST', 'outputs', { id: 'grow', name: 'Grow light', type: 'light', ch: 5, mix: 'veg', lamps: [{ colour: 'white', ch: 6 }, { colour: 'red', ch: 7 }, { colour: 'farred', ch: 8 }] });
  await api(b, 'POST', 'outputs/grow/mode', { mode: 'on', seconds: 600, level: 0.5 }); await run(b, 5);
  close(b.dimVolts(0), 5, 0.02); close(b.dimVolts(1), 3, 0.02); close(b.dimVolts(2), 0.5, 0.02); assert.ok(b.relayOn(1) && b.dimLamp(b.plugs.X26[0]).on);
  b.press('reset', true); assert.equal(b.dimVolts(0), 0, 'reset lets the dimmers go to 0 V'); assert.ok(!b.dimLamp(b.plugs.X26[0]).on); b.press('reset', false); return b;
});
test('button, watchdog and USB power', async () => {
  const b = await fresh(b => b.example()); b.plugUsb(true); b.plug24(false); await run(b, 5); assert.ok(b.chip.m && b.rail('12V') === 0 && b.boots === 1, 'keeps running on USB');
  b.held.boot = true; await run(b, 12); b.held.boot = false; await started(b); assert.equal(b.boots, 2); token = ''; assert.equal((await api(b, 'GET', 'hello')).needsSetup, true);
  b.uart = ''; b.key('GET hello -'); await run(b, 2); assert.match(b.uart, /"needsSetup":true/); return b;
});
test('wireless relay board, LoRaWAN, Bluetooth and Shelly', async () => {
  const b = await fresh(); await b.relayPower(true); await api(b, 'POST', 'wireless/pair', {}); await run(b, 60); let w = await api(b, 'GET', 'state'); assert.ok(w.nodes.length === 1, JSON.stringify(w));
  await api(b, 'POST', 'outputs', { id: 'far', name: 'Far', type: 'pump', node: w.nodes[0].id, ch: 1 }); await api(b, 'POST', 'outputs/far/mode', { mode: 'on', seconds: 3600 }); await run(b, 5); assert.deepEqual(b.relayStates(), [false, true, false, false]);
  b.relayBoard.inputs[1] = true; await run(b, 2); await api(b, 'POST', 'sensors', { id: 'leak', driver: 'relay_leak', conn: { dev: 'relay1-in2' } }); await run(b, 6);
  const leak = async () => (await api(b, 'GET', 'state')).sensors.find(s => s.id === 'leak').values[0].value; assert.equal(await leak(), 1); b.relayBoard.inputs[1] = false; await run(b, 1); assert.equal(await leak(), 0, 'the switch at the relay board opened');
  b.relayBoard.mute = true; await run(b, 240); assert.ok(!b.relayStates()[1], 'switches off without contact'); b.relayBoard.mute = false;
  await api(b, 'POST', 'wireless/devices', { devEui: 'A84041000181C0DE', appKey: '2B7E151628AED2A6ABF7158809CF4F3C', name: 'Far soil', driver: 'dragino_lse01' }); await b.loraSensor(true); await run(b, 60);
  assert.ok(b.lse.m._lse_joined(), 'joined: ' + b.events.map(e => e.text)); b.lse.next = 0; await run(b, 5);
  b.ble.on = true; await run(b, 10); const f = (await api(b, 'GET', 'scan')).found; assert.ok(f.some(x => x.drivers.includes('ble_atc')), 'Bluetooth ' + JSON.stringify(f)); return b;
});
(async () => {
  const only = process.argv[2]; let bad = 0;
  for (const [name, f] of tests) { if (only && !name.includes(only)) continue; const t = Date.now(); try { await f(); console.log('ok   ' + name + ' (' + (Date.now() - t) / 1000 + ' s)'); } catch (e) { bad++; console.log('FAIL ' + name + '\n     ' + (e.stack || e).split('\n').slice(0, 4).join('\n     ')); } }
  process.exit(bad ? 1 : 0);
})();
