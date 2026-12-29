import React, { FC, useState } from 'react';
import { Button, Checkbox, FormControlLabel, IconButton, Stack, Switch, ToggleButton, ToggleButtonGroup, Typography } from '@mui/material';
import CloseIcon from '@mui/icons-material/Close';
import { Rule, State } from '../lib/types';
import { del, post } from '../lib/api';
import { useAction, useStore } from '../lib/store';
import { duration, num, ORDER, qLabel, qUnit } from '../lib/format';
import { Choice, Confirm, Dot, Empty, Grid, Num, Page, Panel, Pick, Row, Sheet, Text } from '../components/ui';

const TYPES = [
  { id: 'threshold', title: 'React to a measurement', text: 'Water when the soil is dry, vent when it is hot.' },
  { id: 'light', title: 'Light cycle', text: 'A daily day and night rhythm, for example 18 hours on.' },
  { id: 'interval', title: 'Repeat', text: 'Run 5 minutes every hour, for flood tables or air circulation.' },
  { id: 'times', title: 'Fixed times', text: 'Run at 08:00 and 18:00 on the days you choose.' },
  { id: 'dose', title: 'Dose', text: 'Add a little pH or nutrient, let it mix, then measure again.' },
];
const DAYS = ['Sun', 'Mon', 'Tue', 'Wed', 'Thu', 'Fri', 'Sat'];
const low = (q: string) => { const l = qLabel(q); return /^[A-Z][a-z]/.test(l) ? l[0].toLowerCase() + l.slice(1) : l; };
const what = (r: Partial<Rule>) => low(r.quantity || '');
const extra = (r: Rule) => r.conds.map(c => ` Only while ${low(c.quantity)} is ${c.above ? 'above' : 'below'} ${c.target ? `the crop's ${c.above ? 'lowest' : 'highest'} value` : num(c.value) + ' ' + qUnit(c.quantity)}.`).join('');
export const describe = (r: Rule, s: State): string => sentence(r, s) + extra(r);
const sentence = (r: Rule, s: State): string => {
  const out = s.outputs.find(o => o.id === r.output)?.name ?? '?', area = s.areas.find(a => a.id === r.area)?.name;
  const ref = r.sensor ? s.sensors.find(x => r.sensor.startsWith(x.id + '.'))?.name : `${what(r)}${area ? ' in ' + area : ''}`;
  const verb = r.block ? 'Never run' : 'Run', u = qUnit(r.quantity);
  if (r.type === 'light') return `${verb} ${out} from ${r.start} for ${r.useTarget ? 'the hours of the crop stage' : num(r.hours) + ' hours'}${r.fadeM ? `, with ${r.fadeM} minutes of sunrise and sunset` : ''}${r.level < 1 ? `, at ${Math.round(r.level * 100)}% brightness` : ''}.`;
  if (r.type === 'interval') return `${verb} ${out} for ${duration(r.runS)} every ${duration(r.everyS)}.`;
  if (r.type === 'times') return `${verb} ${out} for ${duration(r.runS)} at ${r.times.join(', ')}${r.days.length < 7 ? ' on ' + r.days.map(d => DAYS[d]).join(', ') : ''}.`;
  const lim = r.useTarget ? `the crop's ${r.below ? 'lowest' : 'highest'} value` : `${num(r.on)} ${u}`;
  if (r.type === 'dose') return `When ${ref} is ${r.below ? 'below' : 'above'} ${lim}, run ${out} for ${duration(r.runS)}, then wait ${duration(r.everyS)}. At most ${r.maxPerDay} doses a day.`;
  return `${verb} ${out} when ${ref} ${r.below ? 'drops below' : 'rises above'} ${lim}${r.useTarget ? '' : `, until it is ${num(r.off)} ${u}`}.`;
};

const Form: FC<{ rule?: Rule; onClose: () => void }> = ({ rule, onClose }) => {
  const { state } = useStore();
  const { run, busy } = useAction();
  const [f, setF] = useState<any>(rule ?? { type: '', name: '', area: state.areas.length === 1 ? state.areas[0].id : '', output: '', enabled: true, block: false, below: true, useTarget: true, quantity: '', sensor: '', on: null, off: null, onLoss: 'off', runS: 30, everyS: 3600, maxPerDay: 10, start: '06:00', hours: 18, fadeM: 0, dliStop: null, times: ['08:00'], days: [0, 1, 2, 3, 4, 5, 6], when: '', conds: [], level: 1 });
  const [ask, setAsk] = useState(false);
  const set = (p: any) => setF({ ...f, ...p });
  const area = state.areas.find(a => a.id === f.area), out = state.outputs.find(o => o.id === f.output);
  const senses = f.type === 'threshold' || f.type === 'dose';
  const known = Array.from(new Set([...Object.keys(area?.measures ?? {}), ...Object.keys(area?.activeTargets ?? {}), ...(f.quantity ? [f.quantity] : [])])).sort((a, b) => ORDER.indexOf(a) - ORDER.indexOf(b));
  const quantities = (known.length ? known : ['soil_moisture', 'air_temp', 'humidity', 'co2', 'ph', 'ec']).map(q => ({ value: q, label: qLabel(q) }));
  const unit = qUnit(f.quantity);
  if (!f.type) return <Sheet open title="What should it do?" onClose={onClose} actions={<Button onClick={onClose}>Cancel</Button>}>{TYPES.map(t => <Choice key={t.id} title={t.title} text={t.text} onClick={() => set({ type: t.id, below: t.id !== 'dose', ...(t.id === 'dose' ? { runS: 2, everyS: 900 } : t.id === 'times' || t.id === 'interval' ? { runS: 300 } : {}) })} />)}</Sheet>;
  const save = async () => {
    const b: any = {}; for (const k of ['name', 'area', 'output', 'type', 'enabled', 'block', 'below', 'useTarget', 'quantity', 'sensor', 'on', 'off', 'onLoss', 'runS', 'everyS', 'maxPerDay', 'start', 'hours', 'fadeM', 'dliStop', 'times', 'days', 'when', 'conds', 'level']) b[k] = f[k];
    b.window = f.window ?? ['', ''];
    if (['interval', 'times'].includes(f.type)) b.useTarget = false;
    if (await run(() => post(rule ? 'rules/' + rule.id : 'rules', b), 'Saved')) onClose();
  };
  const outs = state.outputs.filter(o => f.type !== 'dose' || o.type === 'doser' || o.id === f.output);
  return <Sheet open title={rule ? rule.name : TYPES.find(t => t.id === f.type)!.title} onClose={onClose} actions={<>{rule ? <Button color="error" sx={{ mr: 'auto' }} onClick={() => setAsk(true)}>Remove</Button> : <Button sx={{ mr: 'auto' }} onClick={() => set({ type: '' })}>Back</Button>}<Button onClick={onClose}>Cancel</Button><Button variant="contained" disabled={busy || !f.output} onClick={save}>Save</Button></>}>
    <Row><Pick label="Device" value={f.output} onChange={output => { const a = state.outputs.find(o => o.id === output)?.areas; set({ output, ...(!f.area && a?.length ? { area: a[0] } : {}) }); }} options={outs.map(o => ({ value: o.id, label: o.name }))} help={outs.length ? undefined : f.type === 'dose' ? 'Add a dosing pump on the Control Panel first.' : 'Add a device on the Control Panel first.'} /><Pick label="Grow area" value={f.area || 'none'} onChange={v => set({ area: v === 'none' ? '' : v })} options={[...state.areas.map(a => ({ value: a.id, label: a.name })), { value: 'none', label: 'None' }]} /></Row>
    {senses && <>
      <Row><Pick label="Measure" value={f.quantity} onChange={quantity => set({ quantity, sensor: '' })} options={quantities} />
        <Pick label="From" value={f.sensor || 'area'} onChange={v => set({ sensor: v === 'area' ? '' : v })} options={[{ value: 'area', label: 'All sensors in the area' }, ...state.sensors.flatMap(s => s.values.filter(v => v.quantity === f.quantity).map(v => ({ value: s.id + '.' + v.id, label: 'Only ' + s.name })))]} /></Row>
      <ToggleButtonGroup size="small" exclusive value={f.below} onChange={(_, v) => v !== null && set({ below: v })} aria-label="Direction"><ToggleButton value={true}>When it is too low</ToggleButton><ToggleButton value={false}>When it is too high</ToggleButton></ToggleButtonGroup>
      <FormControlLabel control={<Switch checked={f.useTarget} onChange={e => set({ useTarget: e.target.checked })} />} label="Follow the target of the crop stage" />
      {!f.useTarget && <Row><Num label={f.type === 'dose' ? 'Dose when' + (f.below ? ' below' : ' above') : f.below ? 'Start below' : 'Start above'} unit={unit} value={f.on} onChange={on => set({ on })} />{f.type === 'threshold' && <Num label="Stop at" unit={unit} value={f.off} onChange={off => set({ off })} help="Keep a gap, so it does not flicker" />}</Row>}
      {f.useTarget && area && f.quantity && <Typography variant="body2" color="text.secondary">{area.activeTargets[f.quantity] ? `The target is now ${area.activeTargets[f.quantity].map(v => num(v)).join(' to ')} ${unit}.` : 'This crop stage has no target for this measurement yet. Set your own numbers, or add a limit in the area settings.'}</Typography>}
    </>}
    {f.type === 'light' && <>
      <Text label="Lights on at" type="time" value={f.start} onChange={start => set({ start })} />
      <FormControlLabel control={<Switch checked={f.useTarget} onChange={e => set({ useTarget: e.target.checked })} />} label="Take the hours from the crop stage" />
      {!f.useTarget && <Num label="Hours of light" value={f.hours} onChange={hours => set({ hours })} min={0} max={24} />}
      {out?.dimmable && !f.block && <Row><Num label="Sunrise and sunset" unit="min" value={f.fadeM} onChange={fadeM => set({ fadeM: fadeM ?? 0 })} min={0} max={180} help="Fades in and out within the hours of light" /><Num label="Brightness" unit="%" value={Math.round(f.level * 100)} onChange={v => set({ level: (v ?? 100) / 100 })} min={1} max={100} /></Row>}
      <Num label="Stop early at a daily light total of" unit="mol/m²" value={f.dliStop} onChange={dliStop => set({ dliStop })} help="Optional. Needs a light sensor, saves power on sunny days." />
    </>}
    {(f.type === 'interval' || f.type === 'times' || f.type === 'dose') && <Row><Num label={f.type === 'dose' ? 'One dose' : 'Run for'} unit="s" value={f.runS} onChange={runS => set({ runS })} min={1} help={out?.maxOnS ? `${out.name} may run up to ${out.maxOnS} s` : undefined} />
      {f.type !== 'times' && <Num label={f.type === 'dose' ? 'Mixing time' : 'Every'} unit="min" value={f.everyS === null ? null : f.everyS / 60} onChange={v => set({ everyS: v === null ? null : Math.round(v * 60) })} min={1} />}{f.type === 'dose' && <Num label="Most doses a day" value={f.maxPerDay} onChange={maxPerDay => set({ maxPerDay })} min={1} />}</Row>}
    {f.type === 'times' && <><Stack direction="row" flexWrap="wrap" gap={1}>{f.times.map((t: string, i: number) => <Stack key={i} direction="row" alignItems="center"><Text label={'Time ' + (i + 1)} type="time" value={t} onChange={v => set({ times: f.times.map((x: string, j: number) => j === i ? v : x) })} />{f.times.length > 1 && <IconButton aria-label="Remove this time" onClick={() => set({ times: f.times.filter((_: any, j: number) => j !== i) })}><CloseIcon fontSize="small" /></IconButton>}</Stack>)}<Button onClick={() => set({ times: [...f.times, '12:00'] })}>Add a time</Button></Stack>
      <div>{DAYS.map((d, i) => <FormControlLabel key={d} label={d} control={<Checkbox size="small" checked={f.days.includes(i)} onChange={e => set({ days: e.target.checked ? [...f.days, i].sort() : f.days.filter((x: number) => x !== i) })} />} />)}</div></>}
    <details><summary style={{ cursor: 'pointer' }}><Typography component="span">More options</Typography></summary><Stack gap={2} sx={{ pt: 2 }}>
      <Text label="Name" value={f.name} onChange={name => set({ name })} placeholder={out?.name} />
      {f.type === 'threshold' && <Pick label="If the sensor stops answering" value={f.onLoss} onChange={onLoss => set({ onLoss })} options={[{ value: 'off', label: 'Switch off', note: 'Safest for water and heat' }, { value: 'hold', label: 'Keep going for up to 30 minutes' }, { value: 'cycle', label: 'Run on a timer', note: 'Plants still get some water' }]} />}
      {f.type === 'threshold' && f.onLoss === 'cycle' && <Row><Num label="Run for" unit="s" value={f.runS} onChange={runS => set({ runS })} /><Num label="Every" unit="min" value={f.everyS / 60} onChange={v => set({ everyS: Math.round((v ?? 0) * 60) })} /></Row>}
      <Pick label="Only during" value={f.when || 'any'} onChange={v => set({ when: v === 'any' ? '' : v })} options={[{ value: 'any', label: 'Day and night' }, { value: 'day', label: 'Lights on' }, { value: 'night', label: 'Lights off' }]} />
      <Row><Text label="Only from" type="time" value={f.window?.[0] ?? ''} onChange={v => set({ window: v || f.window?.[1] ? [v, f.window?.[1] ?? ''] : undefined })} /><Text label="until" type="time" value={f.window?.[1] ?? ''} onChange={v => set({ window: v || f.window?.[0] ? [f.window?.[0] ?? '', v] : undefined })} /></Row>
      {f.conds.map((c: any, i: number) => <Row key={i}><Pick label="And only if" value={c.quantity} onChange={quantity => set({ conds: f.conds.map((x: any, j: number) => j === i ? { ...x, quantity } : x) })} options={quantities} /><Pick label="is" value={c.above ? 'above' : 'below'} onChange={v => set({ conds: f.conds.map((x: any, j: number) => j === i ? { ...x, above: v === 'above' } : x) })} options={[{ value: 'above', label: 'above' }, { value: 'below', label: 'below' }]} /><Pick label="Compare with" value={c.target ? 'target' : 'number'} onChange={v => set({ conds: f.conds.map((x: any, j: number) => j === i ? { ...x, target: v === 'target' } : x) })} options={[{ value: 'number', label: 'a number' }, { value: 'target', label: c.above ? "the crop's lowest value" : "the crop's highest value" }]} />{!c.target && <Num label="Value" value={c.value} onChange={value => set({ conds: f.conds.map((x: any, j: number) => j === i ? { ...x, value } : x) })} />}<IconButton aria-label="Remove this condition" onClick={() => set({ conds: f.conds.filter((_: any, j: number) => j !== i) })}><CloseIcon fontSize="small" /></IconButton></Row>)}
      <Button sx={{ alignSelf: 'flex-start' }} onClick={() => set({ conds: [...f.conds, { quantity: quantities[0].value, above: true, value: 0 }] })}>Add a condition</Button>
      {out?.dimmable && !f.block && f.type !== 'light' && <Num label="Power" unit="%" value={Math.round(f.level * 100)} onChange={v => set({ level: (v ?? 100) / 100 })} min={1} max={100} />}
      {f.type !== 'dose' && <FormControlLabel control={<Switch checked={f.block} onChange={e => set({ block: e.target.checked })} />} label="Reverse: forbid the device instead of running it" />}
    </Stack></details>
    <Confirm open={ask} title={`Remove "${rule?.name}"?`} text="The device stays, but nothing will control it unless another automation does." yes="Remove" onClose={() => setAsk(false)} onYes={async () => { if (await run(() => del('rules/' + rule!.id), 'Removed')) onClose(); }} />
  </Sheet>;
};

const Rules: FC = () => {
  const { state, role } = useStore();
  const { run } = useAction();
  const [edit, setEdit] = useState<Rule | 'new' | null>(null);
  const button = role !== 'viewer' ? <Button variant="contained" onClick={() => setEdit('new')}>Add an automation</Button> : undefined;
  return <Page title="Automations" action={state.rules.length ? button : undefined}>
    {state.rules.length ? <Grid min={340}>{state.rules.map(r => <Panel key={r.id}><Stack direction="row" justifyContent="space-between" alignItems="center"><Typography sx={{ fontWeight: 600 }} color="text.primary">{r.name}</Typography>
      <Switch checked={r.enabled} disabled={role === 'viewer'} inputProps={{ 'aria-label': 'Use ' + r.name }} onChange={e => run(() => post('rules/' + r.id, { enabled: e.target.checked }))} /></Stack>
      <Typography variant="body2" sx={{ mb: 1 }}>{describe(r, state)}</Typography><Stack direction="row" justifyContent="space-between" alignItems="center"><Dot tone={r.active ? 'good' : 'idle'} label={r.status} />{role !== 'viewer' && <Button size="small" onClick={() => setEdit(r)}>Change</Button>}</Stack></Panel>)}</Grid> :
      <Empty title="No automations yet" text="An automation connects a measurement or a time to a device. If an area has a crop, its page can set up the usual ones for you." action={button} />}
    {edit && <Form rule={edit === 'new' ? undefined : edit} onClose={() => setEdit(null)} />}
  </Page>;
};
export default Rules;
