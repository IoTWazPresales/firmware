import React, { FC, useState } from 'react';
import { useNavigate, useParams } from 'react-router-dom';
import { Box, Button, Stack, Typography } from '@mui/material';
import { del, post } from '../lib/api';
import { useAction, useStore } from '../lib/store';
import { suggestRules } from '../lib/suggest';
import { connText, withUnit } from '../lib/format';
import { Confirm, Dot, Empty, Grid, Note, Page, Panel } from '../components/ui';
import { Alerts } from '../components/Alerts';
import { AreaForm } from '../components/AreaForm';
import { OutputCard } from '../components/OutputCard';
import { Measures } from './Overview';
import { sensorTone, STATUS } from './Sensors';
import { AreaCharts } from './History';

const H: FC<{ children: string }> = ({ children }) => <Typography component="h2" sx={{ fontWeight: 650, fontSize: 18, mt: 3, mb: 1 }} color="text.primary">{children}</Typography>;

const AreaPage: FC = () => {
  const { id } = useParams();
  const go = useNavigate();
  const { state, crops, role } = useStore();
  const { run, busy } = useAction();
  const [edit, setEdit] = useState(false);
  const [remove, setRemove] = useState(false);
  const a = state.areas.find(x => x.id === id);
  if (!a) return <Empty title="This area does not exist" text="It may have been removed." action={<Button onClick={() => go('/')}>Go to the overview</Button>} />;
  const crop = crops.find(c => c.id === a.crop);
  const outs = state.outputs.filter(o => o.areas.includes(a.id)), sens = state.sensors.filter(s => s.area === a.id), rules = state.rules.filter(r => r.area === a.id);
  const ideas = suggestRules(a, state.outputs, state.rules, crop);
  const alerts = state.alerts.filter(x => x.area === a.id && !x.acked);
  const can = role !== 'viewer';
  return <Page title={a.name} action={can ? <Stack direction="row"><Button color="error" onClick={() => setRemove(true)}>Remove</Button><Button variant="outlined" onClick={() => setEdit(true)}>Settings</Button></Stack> : undefined}
    intro={crop ? `${crop.name}, ${a.stageName}${a.stageDay ? `, day ${a.stageDay}${a.stageDays ? ' of ' + a.stageDays : ''}` : ''}. ${a.day ? 'It is day here.' : 'It is night here.'}` : 'No crop chosen. Pick one in Settings to get targets for every stage.'}>
    <Stack gap={2}>{alerts.length > 0 && <Alerts list={alerts} />}
      {ideas.length > 0 && can && <Note><b>Ready to automate:</b> {ideas.map(i => `${i.name} (${state.outputs.find(o => o.id === i.output)?.name})`).join(', ')}. They follow the crop targets and you can change them later.<br />
        <Button size="small" disabled={busy} onClick={() => run(async () => { for (const r of ideas) await post('rules', r); }, 'Automations are running')}>Set these up</Button></Note>}
      <Panel><Measures a={a} /></Panel></Stack>
    <H>Outputs</H>
    {outs.length ? <Grid min={280}>{outs.map(o => <OutputCard key={o.id} o={o} />)}</Grid> : <Typography color="text.secondary">Nothing is assigned to this area. Add outputs on the Outputs page, then assign them in Settings.</Typography>}
    <H>Last 24 hours</H>
    <AreaCharts area={a} hours={24} />
    <H>Automations</H>
    {rules.length ? <Panel>{rules.map(r => <Box key={r.id} sx={{ py: 0.75 }}><Dot tone={!r.enabled ? 'idle' : r.active ? 'good' : 'idle'} label={`${r.name} (${state.outputs.find(o => o.id === r.output)?.name}): ${r.status}`} /></Box>)}<Button size="small" onClick={() => go('/automations')}>Change automations</Button></Panel> : <Typography color="text.secondary">None yet.</Typography>}
    <H>Sensors</H>
    {sens.length ? <Panel>{sens.map(s => <Stack key={s.id} direction={{ xs: 'column', sm: 'row' }} justifyContent="space-between" sx={{ py: 0.75 }}><span><Dot tone={sensorTone[s.status]} label="" /><Typography component="span" color="text.primary">{s.name}</Typography> <Typography component="span" variant="body2" color="text.secondary">{connText(s.bus, s.conn)}</Typography></span>
      <Typography variant="body2" color="text.secondary">{s.status === 'ok' ? s.values.filter(v => v.value !== null).map(v => withUnit(v.quantity, v.value)).join(' · ') : STATUS[s.status]}</Typography></Stack>)}</Panel> : <Typography color="text.secondary">No sensors here yet.</Typography>}
    {edit && <AreaForm area={a} onClose={() => setEdit(false)} />}
    <Confirm open={remove} title={'Remove ' + a.name + '?'} text="Its sensors and automations must be moved or removed first. The history stays on the controller." yes="Remove" onClose={() => setRemove(false)} onYes={async () => { if (await run(() => del('areas/' + a.id), 'Removed')) go('/'); }} />
  </Page>;
};
export default AreaPage;
