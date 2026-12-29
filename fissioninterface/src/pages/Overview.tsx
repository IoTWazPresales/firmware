import React, { FC, useState } from 'react';
import { Link, useNavigate } from 'react-router-dom';
import { Box, Button, Stack, Typography } from '@mui/material';
import { Area } from '../lib/types';
import { useStore } from '../lib/store';
import { ORDER, qLabel, qUnit, qValue, rangeState, rangeText } from '../lib/format';
import { Dot, Empty, Grid, Page, Panel } from '../components/ui';
import { Alerts } from '../components/Alerts';
import { AreaForm } from '../components/AreaForm';

export const Measures: FC<{ a: Area; max?: number }> = ({ a, max = 99 }) => {
  const list = Object.keys(a.measures).filter(q => a.measures[q] !== null && q !== 'signal').sort((x, y) => (ORDER.indexOf(x) + 99) % 99 - (ORDER.indexOf(y) + 99) % 99).slice(0, max);
  if (!list.length) return <Typography variant="body2" color="text.secondary">No readings yet. Assign a sensor to this area.</Typography>;
  return <Box sx={{ display: 'grid', gridTemplateColumns: 'repeat(auto-fill, minmax(130px, 1fr))', gap: 2 }}>{list.map(q => {
    const s = rangeState(a.measures[q], a.activeTargets[q]);
    return <div key={q}><Typography variant="body2" color="text.secondary">{qLabel(q)}</Typography>
      <Typography sx={{ fontSize: 24, fontWeight: 600, lineHeight: 1.3, fontVariantNumeric: 'tabular-nums' }} color="text.primary">{qValue(q, a.measures[q])}<Typography component="span" variant="body2" color="text.secondary"> {qUnit(q)}</Typography></Typography>
      {s !== 'none' && <Dot tone={s === 'ok' ? 'good' : 'warn'} label={(s === 'ok' ? 'Good, ' : s === 'low' ? 'Low, target ' : 'High, target ') + rangeText(a.activeTargets[q])} />}</div>;
  })}</Box>;
};

const Overview: FC = () => {
  const { state, role } = useStore();
  const go = useNavigate();
  const [add, setAdd] = useState(false);
  const loose = state.sensors.filter(s => !s.area).length;
  const button = role !== 'viewer' ? <Button variant="contained" onClick={() => setAdd(true)}>Add a grow area</Button> : undefined;
  return <Page title="Overview" action={state.areas.length ? button : undefined}>
    {state.alerts.length > 0 && <Box sx={{ mb: 2 }}><Alerts list={state.alerts.filter(a => !a.acked)} /></Box>}
    {!state.areas.length ? <Empty title="Start with a grow area" text="A grow area is a tent, a room, a bench or a single bed. Each one gets its own crop, sensors and outputs." action={button} /> :
      <Grid min={380}>{state.areas.map(a => { const outs = state.outputs.filter(o => o.areas.includes(a.id)); return (
        <Panel key={a.id} onClick={() => go('/areas/' + a.id)}>
          <Stack direction="row" justifyContent="space-between" alignItems="flex-start" sx={{ mb: 1.5 }}>
            <div><Typography component={Link} to={'/areas/' + a.id} onClick={(e: any) => e.stopPropagation()} sx={{ fontWeight: 650, fontSize: 18, color: 'text.primary', textDecoration: 'none' }}>{a.name}</Typography>
              <Typography variant="body2" color="text.secondary">{a.stageName ? `${a.stageName}${a.stageDay ? `, day ${a.stageDay}${a.stageDays ? ' of ' + a.stageDays : ''}` : ''}` : 'No crop chosen'}</Typography></div>
            <Typography variant="body2" color="text.secondary">{a.day ? 'Day' : 'Night'}</Typography>
          </Stack>
          <Measures a={a} max={6} />
          {outs.length > 0 && <Stack direction="row" flexWrap="wrap" columnGap={2} rowGap={0.5} sx={{ mt: 2, pt: 1.5, borderTop: 1, borderColor: 'divider' }}>{outs.map(o => <Dot key={o.id} tone={o.trip || !o.reachable ? 'bad' : o.on ? 'good' : 'idle'} label={`${o.name} ${o.trip ? 'locked' : o.on ? 'on' : 'off'}`} />)}</Stack>}
        </Panel>); })}</Grid>}
    {loose > 0 && state.areas.length > 0 && <Typography sx={{ mt: 2 }} color="text.secondary">{loose} {loose === 1 ? 'sensor has' : 'sensors have'} no grow area yet. <Button size="small" onClick={() => go('/sensors')}>Open sensors</Button></Typography>}
    {add && <AreaForm onClose={() => setAdd(false)} onSaved={id => go('/areas/' + id)} />}
  </Page>;
};
export default Overview;
