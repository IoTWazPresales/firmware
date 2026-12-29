import { FC, useState } from 'react';
import { Button, FormControlLabel, Stack, Switch, Typography } from '@mui/material';
import { Sensor } from '../lib/types';
import { del, post } from '../lib/api';
import { useAction, useStore } from '../lib/store';
import { connText, isSwitch, num, withUnit } from '../lib/format';
import { Confirm, Note, Num, Panel, Pick, Row, Sheet, Text } from './ui';

export const sensorTone: Record<string, string> = { ok: 'good', unsteady: 'warn', lost: 'bad', error: 'bad', waiting: 'idle', disabled: 'idle' };
export const STATUS: Record<string, string> = { ok: 'Working', unsteady: 'Misses some readings', lost: 'Stopped answering', error: 'Does not answer', waiting: 'Waiting for the first reading', disabled: 'Switched off' };

export const SensorSettings: FC<{ s: Sensor; onClose: () => void }> = ({ s, onClose }) => {
  const { state } = useStore();
  const { run, busy } = useAction();
  const [name, setName] = useState(s.name);
  const [area, setArea] = useState(s.area);
  const [every, setEvery] = useState<number | null>(s.intervalS);
  const [on, setOn] = useState(s.enabled);
  const [ask, setAsk] = useState(false);
  const calible = s.values.filter(v => !isSwitch(v.quantity));
  const [cv, setCv] = useState(calible[0]?.id ?? '');
  const [pts, setPts] = useState<Record<string, [number, number][]>>(s.cal);
  const [truth, setTruth] = useState<number | null>(null);
  const now = calible.find(v => v.id === cv);
  // Undo the present correction, so new points are always about the raw measurement
  const raw = (v: number) => { const c = [...(s.cal[cv] ?? [])].sort((a, b) => a[1] - b[1]); if (!c.length) return v; if (c.length === 1) return v - (c[0][1] - c[0][0]); let i = 0; while (i < c.length - 2 && v > c[i + 1][1]) i++; return c[i][0] + (v - c[i][1]) * (c[i + 1][0] - c[i][0]) / ((c[i + 1][1] - c[i][1]) || 1); };
  const save = async () => { if (await run(() => post('sensors/' + s.id, { name: name.trim(), area, intervalS: every ?? 10, enabled: on, cal: pts }), 'Saved')) onClose(); };
  const list = pts[cv] ?? [];
  return <Sheet open title={s.name} onClose={onClose} actions={<><Button color="error" sx={{ mr: 'auto' }} onClick={() => setAsk(true)}>Remove</Button><Button onClick={onClose}>Cancel</Button><Button variant="contained" disabled={busy} onClick={save}>Save</Button></>}>
    <Typography variant="body2" color="text.secondary">{s.driverName}, {connText(s.bus, s.conn)}</Typography>
    {s.error && s.status !== 'ok' && <Note severity="warning">{s.error}</Note>}
    <Text label="Name" value={name} onChange={setName} />
    <Pick label="Grow area" value={area || 'none'} onChange={v => setArea(v === 'none' ? '' : v)} options={[...state.areas.map(a => ({ value: a.id, label: a.name })), { value: 'none', label: 'No area' }]} />
    {!['lorawan', 'ble', 'push'].includes(s.bus) && <Num label="Measure every" unit="s" value={every} onChange={setEvery} min={2} />}
    <FormControlLabel control={<Switch checked={on} onChange={e => setOn(e.target.checked)} />} label="In use" />
    {calible.length > 0 && <Panel><Stack gap={2}><div><Typography sx={{ fontWeight: 600 }} color="text.primary">Calibration</Typography><Typography variant="body2" color="text.secondary">Put the sensor in something you know, such as a pH 7.0 buffer or dry soil. Wait until the reading is steady, then enter the true value. One point shifts the reading, two or more also correct the slope.</Typography></div>
      {calible.length > 1 && <Pick label="Reading" value={cv} onChange={setCv} options={calible.map(v => ({ value: v.id, label: v.label }))} />}
      <Typography>It reads <b>{now ? withUnit(now.quantity, now.value) : '–'}</b> now.</Typography>
      <Row><Num label="True value" unit={now?.unit} value={truth} onChange={setTruth} /><Button disabled={truth === null || now?.value === null || now?.value === undefined} onClick={() => { const m = Math.round(raw(now!.value!) * 10000) / 10000; setPts({ ...pts, [cv]: [...list.filter(p => Math.abs(p[0] - m) > 1e-3), [m, truth!]].slice(-6) as any }); setTruth(null); }}>Add this point</Button></Row>
      {list.map((p, i) => <Stack key={i} direction="row" justifyContent="space-between" alignItems="center"><Typography variant="body2">Reads {num(p[0])}, really {num(p[1])}</Typography><Button size="small" onClick={() => { const n = { ...pts, [cv]: list.filter((_, j) => j !== i) }; if (!n[cv].length) delete n[cv]; setPts(n); }}>Remove</Button></Stack>)}
    </Stack></Panel>}
    <Confirm open={ask} title={`Remove ${s.name}?`} text="Its history stays on the controller. A sensor that is still plugged in may be found again by the next search." yes="Remove" onClose={() => setAsk(false)} onYes={async () => { if (await run(() => del('sensors/' + s.id), 'Removed')) onClose(); }} />
  </Sheet>;
};
