import React, { FC, useState } from 'react';
import { Link, useNavigate } from 'react-router-dom';
import { Button, Stack, Typography } from '@mui/material';
import { useStore } from '../lib/store';
import { Dot, Empty, Grid, Page, Panel } from '../components/ui';
import { Measures } from '../components/Measures';
import { AreaForm } from '../components/AreaForm';

const GrowAreas: FC = () => {
  const { state, role } = useStore();
  const go = useNavigate();
  const [add, setAdd] = useState(false);
  const loose = state.sensors.filter(s => !s.area).length;
  const button = role !== 'viewer' ? <Button variant="contained" onClick={() => setAdd(true)}>Add a grow area</Button> : undefined;
  return <Page title="Grow Areas" intro="A grow area is a tent, a room, a bench or a single bed. Each one has its own crop, sensors and devices." action={state.areas.length ? button : undefined}>
    {!state.areas.length ? <Empty title="Start with a grow area" text="Name it and choose what grows there. Sensors and devices can be assigned now or later." action={button} /> :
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
    {loose > 0 && state.areas.length > 0 && <Typography sx={{ mt: 2 }} color="text.secondary">{loose} {loose === 1 ? 'sensor has' : 'sensors have'} no grow area yet. <Button size="small" onClick={() => go('/devices')}>Open Devices</Button></Typography>}
    {add && <AreaForm onClose={() => setAdd(false)} onSaved={id => go('/areas/' + id)} />}
  </Page>;
};
export default GrowAreas;
