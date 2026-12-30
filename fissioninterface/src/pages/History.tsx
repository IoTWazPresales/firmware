import React, { FC, useEffect, useMemo, useState } from 'react';
import { Button, Stack, Table, TableBody, TableCell, TableHead, TableRow, ToggleButton, ToggleButtonGroup, Typography } from '@mui/material';
import { Area } from '../lib/types';
import { get } from '../lib/api';
import { useStore } from '../lib/store';
import { ORDER, qLabel, qUnit, when, withUnit } from '../lib/format';
import { LineChart } from '../components/Chart';
import { Empty, Grid, Page, Panel, Pick } from '../components/ui';

const Series: FC<{ id: string; quantity: string; title: string; hours: number; band?: any; table?: boolean }> = ({ id, quantity, title, hours, band, table }) => {
  const { state } = useStore();
  const [pts, setPts] = useState<[number, number | null][] | null>(null);
  const bucket = Math.floor(state.time / 300);
  const to = state.time;
  useEffect(() => { let live = true; if (to) get(`history?series=${encodeURIComponent(id)}&from=${to - hours * 3600}&to=${to}&points=300`).then(r => live && setPts(r)).catch(() => {}); return () => { live = false; };
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [id, hours, bucket]);
  const vals = (pts ?? []).filter(p => p[1] !== null).map(p => p[1] as number);
  const csv = () => { const b = new Blob(['time,' + id + '\n' + (pts ?? []).map(p => new Date(p[0] * 1000).toISOString() + ',' + p[1]).join('\n')], { type: 'text/csv' }); const a = document.createElement('a'); a.href = URL.createObjectURL(b); a.download = id + '.csv'; a.click(); };
  return <Panel><Stack direction="row" justifyContent="space-between"><Typography sx={{ fontWeight: 600 }} color="text.primary">{title} <Typography component="span" variant="body2" color="text.secondary">{qUnit(quantity)}</Typography></Typography>
    {table && vals.length > 0 && <Button size="small" onClick={csv}>Download</Button>}</Stack>
    {vals.length > 0 && <Typography variant="body2" color="text.secondary">Lowest {withUnit(quantity, Math.min(...vals))}, highest {withUnit(quantity, Math.max(...vals))}</Typography>}
    {pts && <LineChart quantity={quantity} points={pts} from={to - hours * 3600} to={to} band={band} gapS={Math.max(1500, hours * 3600 / 300 * 3.5)} />}
    {table && vals.length > 0 && <details><summary style={{ cursor: 'pointer' }}><Typography component="span" variant="body2" color="text.secondary">Show as a table</Typography></summary><Table size="small"><TableHead><TableRow><TableCell>Time</TableCell><TableCell align="right">{title}</TableCell></TableRow></TableHead><TableBody>{pts!.filter((_, i) => i % Math.ceil(pts!.length / 48) === 0).map(p => <TableRow key={p[0]}><TableCell>{when(p[0])}</TableCell><TableCell align="right">{withUnit(quantity, p[1])}</TableCell></TableRow>)}</TableBody></Table></details>}
  </Panel>;
};
export const AreaCharts: FC<{ area: Area; hours: number; table?: boolean }> = ({ area, hours, table }) => {
  const key = Object.keys(area.measures).join();
  const list = useMemo(() => key.split(',').filter(q => q && !['signal', 'leak', 'tank_empty', 'battery', 'battery_v'].includes(q)).sort((a, b) => ORDER.indexOf(a) - ORDER.indexOf(b)), [key]);
  if (!list.length) return <Typography color="text.secondary">Charts appear once a sensor in this area has measured for a few minutes.</Typography>;
  return <Grid min={340}>{list.map(q => <Series key={q} id={area.id + '.' + q} quantity={q} title={qLabel(q)} hours={hours} band={area.activeTargets[q]} table={table} />)}</Grid>;
};
const History: FC = () => {
  const { state } = useStore();
  const [hours, setHours] = useState(24);
  const [pick, setPick] = useState('');
  const area = state.areas.find(a => a.id === (pick || state.areas[0]?.id));
  const loose = state.sensors.filter(s => !s.area);
  return <Page title="History" intro="The shaded band is the target of the current crop stage. Measurements are stored on the controller every 5 minutes.">
    <Stack direction="row" gap={2} flexWrap="wrap" sx={{ mb: 2, '& > .MuiTextField-root': { maxWidth: 260 } }}>
      <Pick label="Show" value={pick || area?.id || 'loose'} onChange={setPick} options={[...state.areas.map(a => ({ value: a.id, label: a.name })), ...(loose.length ? [{ value: 'loose', label: 'Sensors without an area' }] : [])]} />
      <ToggleButtonGroup size="small" exclusive value={hours} onChange={(_, v) => v && setHours(v)} aria-label="Period">{[[6, '6 h'], [24, 'Day'], [168, 'Week'], [720, 'Month'], [2160, '3 months']].map(([v, l]) => <ToggleButton key={v} value={v}>{l}</ToggleButton>)}</ToggleButtonGroup>
    </Stack>
    {!state.time ? <Empty title="The clock is not set" text="History starts as soon as the controller knows the time. It gets it from the internet, or set it on the Network Time page." /> :
      pick === 'loose' || !area ? <Grid min={340}>{loose.flatMap(s => s.values.map(v => <Series key={s.id + v.id} id={s.id + '.' + v.id} quantity={v.quantity} title={`${s.name}: ${v.label}`} hours={hours} table />))}</Grid> : <AreaCharts area={area} hours={hours} table />}
  </Page>;
};
export default History;
