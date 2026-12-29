import React, { FC, useMemo, useState } from 'react';
import { Button, IconButton, MenuItem, Stack, Tab, Tabs, TextField, Typography } from '@mui/material';
import CloseIcon from '@mui/icons-material/Close';
import { Conn, Driver, DriverField } from '../lib/types';
import { del, post } from '../lib/api';
import { useAction, useStore } from '../lib/store';
import { BUS, ORDER, qLabel, QUANTITIES, slug } from '../lib/format';
import { Confirm, Note, Num, Panel, Pick, Row, Sheet, Text } from './ui';
import { TryBox } from './TryBox';
import { INPUTS } from './ConnFields';

const TYPES = [['u8', '1 byte'], ['s8', '1 byte, can be negative'], ['u16be', '2 bytes'], ['s16be', '2 bytes, can be negative'], ['u16le', '2 bytes, low byte first'], ['s16le', '2 bytes, negative, low byte first'], ['u24be', '3 bytes'], ['u32be', '4 bytes'], ['s32be', '4 bytes, can be negative'], ['u32le', '4 bytes, low byte first'], ['f32be', 'Decimal (float)'], ['f32bs', 'Decimal, words swapped'], ['f32le', 'Decimal, low byte first'], ['ascii', 'Text number']].map(([value, label]) => ({ value, label }));
// I2C steps as short lines people can copy from a datasheet
const toLines = (steps?: any[]) => (steps ?? []).map(s => s.delay !== undefined ? `wait ${s.delay}` : s.read !== undefined ? `${s.from ? `from ${s.from} ` : ''}read ${s.read}${s.crc === 'sensirion' ? ' crc' : ''}` : s.waitBit ? JSON.stringify(s) : `write ${s.write}`).join('\n');
const fromLines = (t: string): any[] => t.split('\n').map(l => l.trim()).filter(Boolean).map((l, i) => {
  if (l[0] === '{') return JSON.parse(l);
  let m;
  if ((m = l.match(/^(?:wait|delay)\s+(\d+)/i))) return { delay: +m[1] };
  if ((m = l.match(/^(?:from\s+([0-9a-f\s]+?)\s+)?read\s+(\d+)(\s+crc)?$/i))) return { ...(m[1] ? { from: m[1].trim() } : {}), read: +m[2], ...(m[3] ? { crc: 'sensirion' } : {}) };
  if ((m = l.match(/^write\s+([0-9a-f\s]+)$/i))) return { write: m[1].trim() };
  throw new Error(`Line ${i + 1} is not clear: "${l}". Use write, wait, read or from ... read.`);
});

export const DriverEditor: FC<{ start?: Partial<Driver> & { _conn?: Conn; _payload?: string }; onClose: () => void }> = ({ start, onClose }) => {
  const { drivers, reloadLibrary } = useStore();
  const { run, busy } = useAction();
  const old = !!start?.id;
  const { _conn, _payload, ...first } = (start ?? {}) as any;
  const [d, setD] = useState<any>(() => ({ id: '', name: '', bus: 'modbus', values: [], ...JSON.parse(JSON.stringify(first)) }));
  const [tab, setTab] = useState(0);
  const [json, setJson] = useState('');
  const [error, setError] = useState('');
  const [conn, setConn] = useState<Conn>(_conn ?? { port: 0 });
  const [lines, setLines] = useState({ init: toLines(first.init), read: toLines(first.read) });
  const [addr, setAddr] = useState((first.addresses ?? []).map((a: number) => a.toString(16)).join(' '));
  const [ask, setAsk] = useState(false);
  const set = (p: any) => setD({ ...d, ...p });
  const val = (i: number, p: Partial<DriverField>) => set({ values: d.values.map((v: any, j: number) => j === i ? { ...v, ...p } : v) });
  const wire = ['i2c', 'modbus'].includes(d.bus), simple = ['analog', 'digital', 'pulse', 'onewire', 'dht'].includes(d.bus);
  const format = d.format ?? (d.bus === 'push' ? 'json' : 'fixed');
  const build = (): Driver => {
    const o = JSON.parse(JSON.stringify(d));
    delete o.builtin;
    if (o.bus === 'i2c') { o.addresses = addr.split(/[\s,]+/).filter(Boolean).map((a: string) => parseInt(a.replace(/^0x/i, ''), 16)); o.init = fromLines(lines.init); o.read = fromLines(lines.read); if (!o.init.length) delete o.init; }
    if (o.bus === 'modbus' && !o.read?.length) o.read = [{ reg: 0, count: 1, fn: 3 }];
    if (!o.name) o.name = 'My sensor';
    if (!old) { let id = slug(o.name), n = 2; while (drivers.some(x => x.id === id)) id = slug(o.name).slice(0, 26) + '_' + n++; o.id = id; }
    const seen = new Set<string>();
    o.values.forEach((v: any) => { let id = (v.id || slug(v.label || v.quantity || 'value')).replace(/-/g, '_'), n = 2; const b = id; while (seen.has(id)) id = b + n++; seen.add(id); v.id = id; if (!v.expr) delete v.expr; ['min', 'max'].forEach(k => v[k] === null && delete v[k]); });
    return o;
  };
  const built = useMemo(() => { try { return { d: build(), e: '' }; } catch (e: any) { return { d: null, e: e.message as string }; }
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [d, lines, addr]);
  const toTab = (t: number) => {
    setError('');
    if (t === 1) setJson(JSON.stringify(built.d ?? d, null, 2));
    else { try { const j = JSON.parse(json); setD(j); setLines({ init: toLines(j.init), read: toLines(j.read) }); setAddr((j.addresses ?? []).map((a: number) => a.toString(16)).join(' ')); } catch (e: any) { return setError('This is not valid JSON: ' + e.message); } }
    setTab(t);
  };
  const save = async () => {
    let body: any = built.d;
    if (tab === 1) { try { body = JSON.parse(json); delete body.builtin; } catch (e: any) { return setError('This is not valid JSON: ' + e.message); } }
    else if (built.e) return setError(built.e);
    if (await run(async () => { await post('drivers', body); await reloadLibrary(); }, 'Sensor type saved. You can add the sensor now.')) onClose();
  };
  const download = () => { const a = document.createElement('a'); a.href = URL.createObjectURL(new Blob([JSON.stringify(built.d, null, 2)], { type: 'application/json' })); a.download = (built.d?.id || 'sensor') + '.json'; a.click(); };
  const r0 = d.read?.[0] ?? { reg: 0, count: 1, fn: 3 };
  return <Sheet open wide title={old ? d.name : 'Describe your sensor'} onClose={onClose} actions={<>{old && <Button color="error" onClick={() => setAsk(true)}>Remove</Button>}{built.d && <Button sx={{ mr: 'auto' }} onClick={download}>Download</Button>}<Button onClick={onClose}>Cancel</Button><Button variant="contained" onClick={save} disabled={busy || (tab === 0 && !d.values.length)}>Save type</Button></>}>
    <Tabs value={tab} onChange={(_, t) => toTab(t)}><Tab label="Step by step" /><Tab label="Paste or edit the file" /></Tabs>
    {error && <Note severity="error">{error}</Note>}
    {tab === 1 ? <><Typography variant="body2" color="text.secondary">Paste a sensor file somebody shared, or one an AI assistant wrote from the datasheet. The format is explained in docs/DRIVERS.md.</Typography><Text label="Sensor file" value={json} onChange={setJson} multiline mono />
      <Button component="label" sx={{ alignSelf: 'flex-start' }}>Open a file<input hidden type="file" accept=".json,application/json" onChange={async e => { const f = e.target.files?.[0]; if (f) setJson(await f.text()); }} /></Button></> : <>
      <Row><Text label="Name" value={d.name} onChange={name => set({ name })} placeholder="Maker and model" /><Pick label="How it connects" value={d.bus} onChange={bus => { set({ bus, input: undefined, format: bus === 'push' ? 'json' : undefined, read: undefined }); setLines({ init: '', read: '' }); }} options={Object.entries(BUS).map(([value, label]) => ({ value, label }))} /></Row>
      {d.bus === 'modbus' && <><Typography variant="body2" color="text.secondary">Take these from the register table in the manual.</Typography><Row><Num label="First register" value={r0.reg} onChange={v => set({ read: [{ ...r0, reg: v ?? 0 }] })} min={0} max={65535} /><Num label="How many registers" value={r0.count ?? 1} onChange={v => set({ read: [{ ...r0, count: v ?? 1 }] })} min={1} max={100} /><Pick label="Kind" value={String(r0.fn ?? 3)} onChange={v => set({ read: [{ ...r0, fn: +v }] })} options={[{ value: '3', label: 'Holding (03)' }, { value: '4', label: 'Input (04)' }]} /><Pick label="Speed" value={String(d.baud ?? 9600)} onChange={v => set({ baud: +v })} options={[2400, 4800, 9600, 19200, 38400, 115200].map(b => ({ value: String(b), label: String(b) }))} /></Row></>}
      {d.bus === 'i2c' && <><Text label="Addresses (hex)" value={addr} onChange={setAddr} mono help="For example 44 45" /><Row><Text label="Once at start" value={lines.init} onChange={init => setLines({ ...lines, init })} multiline mono help="Optional" /><Text label="For every reading" value={lines.read} onChange={read => setLines({ ...lines, read })} multiline mono help="One step per line: write 24 00, wait 20, read 6 crc, from F7 read 8" /></Row></>}
      {d.bus === 'ble' && <Row><Text label="Name starts with" value={d.ble?.name ?? ''} onChange={name => set({ ble: { ...d.ble, name: name || undefined } })} /><Num label="Company number" value={d.ble?.company ?? null} onChange={v => set({ ble: { ...d.ble, company: v ?? undefined } })} /><Text label="Service (hex)" value={d.ble?.service ?? ''} onChange={service => set({ ble: { ...d.ble, service: service || undefined } })} /></Row>}
      {(d.bus === 'lorawan' || d.bus === 'ble') && <Row><Pick label="Message layout" value={format} onChange={f => set({ format: f })} options={[{ value: 'fixed', label: 'Fixed positions', note: 'Every value is always at the same byte' }, { value: 'tlv', label: 'Tagged values', note: 'Milesight and others: each value has a code in front' }, { value: 'lpp', label: 'Cayenne LPP' }]} />{d.bus === 'lorawan' && <Num label="Port" value={d.fport ?? 0} onChange={v => set({ fport: v ?? 0 })} help="0 means any" />}</Row>}
      <Typography sx={{ fontWeight: 600 }} color="text.primary">What it measures</Typography>
      {simple && d.bus === 'analog' && <><Pick label="Signal" value={d.input || 'direct'} onChange={v => set({ input: v === 'direct' ? undefined : v })} options={INPUTS} /><Typography variant="body2" color="text.secondary">{d.input === '4-20ma' ? 'x is the current in mA. For a sensor that measures 0 to 5 metres, use map(x,4,20,0,5).' : d.input === '0-10v' ? 'x is the voltage in mV. For a sensor that measures 0 to 200 at 0 to 10 V, use map(x,0,10000,0,200).' : 'x is the voltage in mV. For a sensor that gives 0.5 V at 0 and 3 V at 100, use map(x,500,3000,0,100).'}</Typography></>}
      {d.values.map((v: any, i: number) => <Panel key={i}><Stack gap={2}>
        <Row><TextField select size="small" fullWidth label="Quantity" value={QUANTITIES[v.quantity] ? v.quantity : 'custom'} onChange={e => { const q = e.target.value; val(i, { quantity: q, unit: QUANTITIES[q].unit, ...(!v.label || v.label === qLabel(v.quantity) ? { label: QUANTITIES[q].label } : {}) }); }}>{ORDER.filter(q => q !== 'dli' && q !== 'vpd').map(q => <MenuItem key={q} value={q}>{QUANTITIES[q].label}</MenuItem>)}</TextField><Text label="Name" value={v.label ?? ''} onChange={label => val(i, { label })} /><Text label="Unit" value={v.unit ?? ''} onChange={unit => val(i, { unit })} />
          <IconButton aria-label="Remove this value" onClick={() => set({ values: d.values.filter((_: any, j: number) => j !== i) })}><CloseIcon /></IconButton></Row>
        <Row>{format === 'json' ? <Text label="Field name" value={v.path ?? ''} onChange={path => val(i, { path })} mono help="Use dots for nested fields, e.g. env.temp" /> : format === 'lpp' ? <Text label="Channel and type (hex)" value={v.tag ?? ''} onChange={tag => val(i, { tag })} mono help="Channel 1 temperature is 01 67, channel 2 humidity is 02 68" /> : <>
          {format === 'tlv' && <Text label="Code (hex)" value={v.tag ?? ''} onChange={tag => val(i, { tag })} mono help="For example 01 75" />}
          {(wire || format !== 'fixed' || !simple) && <Num label="Starts at byte" value={v.at ?? 0} onChange={at => val(i, { at: at ?? 0 })} min={0} help={d.bus === 'modbus' ? `Register ${(r0.reg ?? 0) + Math.floor((v.at ?? 0) / 2)}` : 'Counting from 0'} />}
          {!simple && <Pick label="Number type" value={v.type ?? 'u16be'} onChange={type => val(i, { type })} options={TYPES} />}</>}
          <Text label="Formula" value={v.expr ?? ''} onChange={expr => val(i, { expr })} mono placeholder="x" help="x is the raw number, e.g. x/10" /></Row>
        <Row><Num label="Reject below" value={v.min ?? null} onChange={min => val(i, { min: min as any })} /><Num label="Reject above" value={v.max ?? null} onChange={max => val(i, { max: max as any })} help="Catches broken cables" /></Row>
      </Stack></Panel>)}
      <Button sx={{ alignSelf: 'flex-start' }} onClick={() => set({ values: [...d.values, { id: '', quantity: 'air_temp', label: 'Air temperature', unit: '°C', at: d.values.length * 2 }] })}>Add a value</Button>
      <Typography sx={{ fontWeight: 600 }} color="text.primary">Try it</Typography>
      {built.e ? <Note severity="warning">{built.e}</Note> : d.values.length ? <TryBox driver={built.d!} info={{ ...built.d!, format }} conn={conn} onConn={setConn} payload={_payload} /> : <Typography variant="body2" color="text.secondary">Add a value first.</Typography>}
    </>}
    <Confirm open={ask} title={`Remove ${d.name}?`} text="Sensors that use this type must be removed first." yes="Remove" onClose={() => setAsk(false)} onYes={async () => { if (await run(async () => { await del('drivers/' + d.id); await reloadLibrary(); }, 'Removed')) onClose(); }} />
  </Sheet>;
};
