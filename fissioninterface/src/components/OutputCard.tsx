import { FC, useState } from 'react';
import { Button, Slider, Stack, ToggleButton, ToggleButtonGroup, Typography } from '@mui/material';
import { Output } from '../lib/types';
import { post } from '../lib/api';
import { useAction, useStore } from '../lib/store';
import { duration } from '../lib/format';
import { LampLevels } from './LightFields';
import { Dot, Note, Panel, Pick, Sheet } from './ui';

export const outputState = (o: Output) => (o.trip ? 'Locked off' : !o.reachable ? 'No contact' : o.on ? (o.dimmable && o.level < 1 ? `Active, ${Math.round(o.level * 100)}%` : 'Active') : 'Inactive');
export const outputNote = (o: Output) => `${o.reason}${o.mode !== 'auto' && o.manualLeftS !== undefined ? ` (back to automatic in ${duration(o.manualLeftS)})` : ''}${o.amps !== null && o.on ? ` · ${o.amps.toFixed(2)} A` : ''}${o.onTodayS > 0 ? ` · ${duration(o.onTodayS)} today` : ''}`;

// Auto, On and Off. On asks for how long, and a safety stop asks to be unlocked first.
export const OutputSwitch: FC<{ o: Output }> = ({ o }) => {
  const { run, busy } = useAction();
  const { role } = useStore();
  const [ask, setAsk] = useState(false);
  const [secs, setSecs] = useState('3600');
  const [level, setLevel] = useState(100);
  const can = role !== 'viewer';
  const set = (mode: string, seconds?: number, lv?: number) => run(() => post(`outputs/${o.id}/mode`, { mode, seconds, level: lv }));
  const limit = o.maxOnS || Infinity;
  const times = [60, 300, 900, 3600, 14400, 43200].filter((s) => s <= limit);
  if (o.maxOnS && !times.includes(o.maxOnS) && o.maxOnS < 43200) times.push(o.maxOnS);
  if (o.trip) return <Note severity="error">{o.trip}<br />{can && <Button size="small" color="error" onClick={() => run(() => post(`outputs/${o.id}/reset`), 'Unlocked')} disabled={busy}>I fixed it, unlock</Button>}</Note>;
  return (
    <>
      <ToggleButtonGroup size="small" exclusive value={o.mode} disabled={!can || busy || !o.enabled} aria-label={'Mode of ' + o.name} onChange={(_, v) => { if (v === 'on') setAsk(true); else if (v) set(v, 0); }}>
        <ToggleButton value="auto">Auto</ToggleButton><ToggleButton value="on">On</ToggleButton><ToggleButton value="off">Off</ToggleButton>
      </ToggleButtonGroup>
      <Sheet open={ask} onClose={() => setAsk(false)} title={`Switch on ${o.name}`} actions={<><Button onClick={() => setAsk(false)}>Cancel</Button><Button variant="contained" onClick={() => { setAsk(false); set('on', Number(secs) > limit ? limit : Number(secs), level / 100); }}>Switch on</Button></>}>
        <Pick label="For how long" value={times.includes(Number(secs)) ? secs : String(times[times.length - 1] ?? '')} onChange={setSecs} options={times.map((t) => ({ value: String(t), label: duration(t) }))} help="It returns to automatic afterwards. Safety limits still apply." />
        {o.dimmable && ['light', 'fan'].includes(o.type) && <div><Typography variant="body2" color="text.secondary">{o.type === 'light' ? 'Brightness' : 'Power'} {level}%</Typography><Slider value={level} min={10} max={100} step={5} onChange={(_, v) => setLevel(v as number)} aria-label="Power" /></div>}
      </Sheet>
    </>
  );
};

export const OutputCard: FC<{ o: Output }> = ({ o }) => (
  <Panel>
    <Stack direction="row" justifyContent="space-between" alignItems="flex-start" gap={1}>
      <div><Typography sx={{ fontWeight: 600 }} color="text.primary">{o.name}</Typography><Typography variant="body2" color="text.secondary">{o.connector}</Typography></div>
      <Dot tone={o.trip || !o.reachable ? 'bad' : o.on ? 'good' : 'idle'} label={outputState(o)} />
    </Stack>
    <Typography variant="body2" color="text.secondary" sx={{ my: 1, minHeight: 40 }}>{outputNote(o)}</Typography>
    <LampLevels o={o} />
    <OutputSwitch o={o} />
  </Panel>
);
