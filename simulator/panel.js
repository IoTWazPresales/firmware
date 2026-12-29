// Connects the web app to the simulated controller and draws the control strip.
(function () {
  var root = document.getElementById('root'), M, call, set, step, room, speed = 1, over = {}, scene = 'example', pass = 'simulator1';
  function raw(m, p, b, t) { var s = call(m, p, b || '', t || ''), i = s.indexOf('\n'); return { code: +s.slice(0, i), body: s.slice(i + 1) }; }
  window.neurogrowTransport = function (m, p, b, t) { return new Promise(function (ok) { setTimeout(function () { ok(raw(m, p, b, t)); if (m !== 'GET' && speed) step(1); }, 0); }); };
  function start(kind) {
    scene = kind; over = {};
    M.ccall('sim_start', null, ['number'], [Math.floor(Date.now() / 1000) - (kind === 'example' ? 2 * 86400 : 0)]);
    if (kind !== 'example') { localSet(''); return; }
    var tok = JSON.parse(raw('POST', 'setup', JSON.stringify({ user: 'admin', password: pass, name: 'My grow', tz: 'SAST-2' })).body).token;
    var post = function (p, b) { var r = raw('POST', p, JSON.stringify(b), tok); if (r.code !== 200) console.error(p, r.body); return JSON.parse(r.body); };
    step(40);
    post('areas', { id: 'tent', name: 'Flower tent' }); post('areas', { id: 'bench', name: 'Lettuce bench' });
    post('areas/tent/crop', { crop: 'cannabis_photo', stage: 'flower_early', day: 6 }); post('areas/bench/crop', { crop: 'lettuce', day: 3 });
    JSON.parse(raw('GET', 'sensors', '', tok).body).forEach(function (s) { post('sensors/' + s.id, { area: 'tent' }); });
    post('sensors', { name: 'Tent soil', driver: 'soil_analog', conn: { port: 0 }, area: 'tent' }); post('sensors', { name: 'Bench soil', driver: 'soil_analog', conn: { port: 1 }, area: 'bench' });
    post('sensors', { name: 'Floor leak switch', driver: 'leak', conn: { port: 3 }, area: 'tent' }); post('sensors', { name: 'Tank float', driver: 'float_low', conn: { port: 4 }, area: 'tent' });
    [['light', 'Grow light', 'light', 0, ['tent']], ['fan', 'Extractor fan', 'fan', 1, ['tent']], ['pump1', 'Tent pump', 'pump', 2, ['tent'], 2.5, 0.3], ['pump2', 'Bench pump', 'pump', 3, ['bench'], 2.5, 0.3], ['heater', 'Heater', 'heater', 4, ['tent']], ['acid', 'pH down', 'doser', 5, ['tent']]].forEach(function (o) { post('outputs', { id: o[0], name: o[1], type: o[2], ch: o[3], areas: o[4], maxAmps: o[5] || null, minAmps: o[6] || null }); });
    var T = { useTarget: true };
    [{ name: 'Light cycle', area: 'tent', output: 'light', type: 'light', start: '06:00' }, { name: 'Cool with fresh air', area: 'tent', output: 'fan', type: 'threshold', quantity: 'air_temp', below: false }, { name: 'Vent humid air', area: 'tent', output: 'fan', type: 'threshold', quantity: 'humidity', below: false, conds: [{ quantity: 'air_temp', above: true, target: true }] },
      { name: 'Water when dry', area: 'tent', output: 'pump1', type: 'threshold', quantity: 'soil_moisture', below: true }, { name: 'Water when dry', area: 'bench', output: 'pump2', type: 'threshold', quantity: 'soil_moisture', below: true }, { name: 'Keep warm', area: 'tent', output: 'heater', type: 'threshold', quantity: 'air_temp', below: true },
      { name: 'Lower pH', area: 'tent', output: 'acid', type: 'dose', quantity: 'ph', below: false, runS: 2, everyS: 900, maxPerDay: 12 }].forEach(function (r) { post('rules', Object.assign({}, T, r)); });
    localSet(tok);
    return 2 * 86400 - 40;
  }
  function localSet(t) { window.neurogrowToken(t); }

  var FAULTS = [['sht31', 'Unplug the climate sensor'], ['soil1', 'Unplug the tent soil sensor'], ['leak', 'Water on the floor'], ['tank', 'Empty the tank'], ['pump', 'Block the pumps'], ['short', 'Short circuit on output 3'], ['relay', 'Wireless relay board out of range'], ['storage', 'Fill up the storage']];
  function el(tag, props, kids) { var e = document.createElement(tag); Object.keys(props || {}).forEach(function (k) { if (k in e) e[k] = props[k]; else e.setAttribute(k, props[k]); }); (kids || []).forEach(function (c) { e.append(c); }); return e; }
  function panel() {
    var info = el('span', { className: 'sim-info' });
    var more = el('div', { className: 'sim-more', hidden: true });
    var speeds = [[0, 'Pause'], [1, 'Real time'], [60, '1 min/s'], [600, '10 min/s']].map(function (s) { var b = el('button', { type: 'button', textContent: s[1], onclick: function () { speed = s[0]; paint(); } }); b._v = s[0]; return b; });
    function paint() { speeds.forEach(function (b) { b.setAttribute('aria-pressed', b._v === speed); }); }
    var toggle = el('button', { type: 'button', textContent: 'Test faults', 'aria-expanded': 'false', onclick: function () { more.hidden = !more.hidden; toggle.setAttribute('aria-expanded', String(!more.hidden)); } });
    more.append(el('p', { textContent: 'Try a fault and watch what the controller does. Everything here is pretend.' }));
    FAULTS.forEach(function (f) { var c = el('input', { type: 'checkbox', onchange: function () { set(f[0], c.checked ? 1 : 0); } }); more.append(el('label', {}, [c, ' ' + f[1]])); });
    more.append(el('div', { className: 'sim-row' }, [
      el('button', { type: 'button', textContent: 'Heat wave (41 °C)', onclick: function () { set('hot', 1); } }), el('button', { type: 'button', textContent: 'Cut the power', onclick: function () { set('power', 1); } }),
      el('button', { type: 'button', textContent: 'Hold the relay board button', onclick: function () { set('relaybutton', 1); } }), el('button', { type: 'button', textContent: 'Skip 6 hours', onclick: function () { run(6 * 3600); } }),
      el('button', { type: 'button', textContent: 'Start with an empty board', onclick: function () { restart('empty'); } }), el('button', { type: 'button', textContent: 'Start the example again', onclick: function () { restart('example'); } })]));
    more.append(el('p', { textContent: 'To add the pretend LoRaWAN soil sensor: DevEUI A84041000181C0DE, AppKey 2B7E151628AED2A6ABF7158809CF4F3C, type LSE01. A Bluetooth thermometer is in range too.' }));
    var bar = el('div', { className: 'sim' }, [more, el('div', { className: 'sim-row' }, [el('strong', { textContent: 'Simulator' }), info].concat(speeds, [toggle]))]);
    document.body.append(bar); paint();
    setInterval(function () { var r = JSON.parse(room()); info.textContent = new Date(r.time * 1000).toLocaleString([], { weekday: 'short', hour: '2-digit', minute: '2-digit' }); document.body.style.paddingBottom = bar.offsetHeight + 'px'; }, 500);
  }
  function restart(kind) { var n = start(kind) || 0; run(n, function () { window.neurogrowRemount(); }); }
  // Long jumps run in slices, so the page stays alive
  function run(n, done) { var cover = document.getElementById('sim-wait'); cover.hidden = false; var total = n; (function go() { var t = performance.now(); while (n > 0 && performance.now() - t < 40) { var k = Math.min(n, 200); step(k); n -= k; } cover.lastElementChild.style.width = (total ? 100 * (1 - n / total) : 100) + '%'; if (n > 0) setTimeout(go, 0); else { cover.hidden = true; if (done) done(); } })(); }

  NeuroGrowSim().then(function (m) {
    M = m; call = m.cwrap('sim_call', 'string', ['string', 'string', 'string', 'string']); set = m.cwrap('sim_set', null, ['string', 'number']); step = m.cwrap('sim_step', null, ['number']); room = m.cwrap('sim_room', 'string', []);
    window.neurogrowSim = { start: start, step: step, set: set, raw: raw, room: function () { return JSON.parse(room()); } };
    var n = start('example');
    run(n, function () { panel(); window.neurogrowMount(); var last = performance.now(), owed = 0; setInterval(function () { var now = performance.now(); owed = Math.min(owed + (now - last) / 1000 * speed, 1200); last = now; var k = Math.floor(owed); if (k > 0) { owed -= k; step(k); } }, 200); });
  });
})();
