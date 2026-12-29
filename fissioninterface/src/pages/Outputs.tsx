import React, { FC, useState } from 'react';
import { Accordion, AccordionDetails, AccordionSummary, Button, FormControlLabel, Switch, Typography } from '@mui/material';
import ExpandMoreIcon from '@mui/icons-material/ExpandMore';
import { Output } from '../lib/types';
import { del, post } from '../lib/api';
import { useAction, useStore } from '../lib/store';
import { OUTPUT_TYPES } from '../lib/suggest';
import { Confirm, Empty, Grid, Num, Page, Pick, PickMany, Row, Sheet, Text } from '../components/ui';
import { OutputCard } from '../components/OutputCard';

type Slot = { node: string; ch: number; label: string };
const Form: FC<{ o?: Output; slots: Slot[]; onClose: () => void }> = ({ o, slots, onClose }) => {
  const { state } = useStore();
  const { run, busy } = useAction();
  const [f, setF] = useState<Partial<Output>>(o ?? { name: '', type: 'pump', areas: state.areas.length === 1 ? [state.areas[0].id] : [], follows: [], notWith: [], enabled: true });
  const [slot, setSlot] = useState(o ? `${o.node}|${o.ch}` : slots[0] ? `${slots[0].node}|${slots[0].ch}` : '');
  const [ask, setAsk] = useState(false);
  const set = (p: Partial<Output>) => setF({ ...f, ...p });
  const others = state.outputs.filter(x => x.id !== o?.id).map(x => ({ value: x.id, label: x.name }));
  const save = async () => {
    const cut = slot.lastIndexOf('|');
    const { name, type, areas, follows, notWith, maxOnS, minOnS, minOffS, dailyMaxS, maxAmps, minAmps, enabled } = f;
    const body: any = { name: name?.trim(), type, areas, follows, notWith, enabled, node: slot.slice(0, cut), ch: Number(slot.slice(cut + 1)), maxOnS, minOnS, minOffS, dailyMaxS, maxAmps, minAmps };
    Object.keys(body).forEach(k => body[k] === undefined && delete body[k]);
    ['maxOnS', 'minOnS', 'minOffS', 'dailyMaxS'].forEach(k => { if (body[k] === null) body[k] = 0; });
    if (await run(() => post(o ? 'outputs/' + o.id : 'outputs', body), 'Saved')) onClose();
  };
  const opts = [...(o ? [{ value: `${o.node}|${o.ch}`, label: o.connector }] : []), ...slots.map(s => ({ value: `${s.node}|${s.ch}`, label: s.label }))];
  return <Sheet open title={o ? o.name : 'Add an output'} onClose={onClose} actions={<>{o && <Button color="error" sx={{ mr: 'auto' }} onClick={() => setAsk(true)}>Remove</Button>}<Button onClick={onClose}>Cancel</Button><Button variant="contained" disabled={busy || !f.name?.trim() || !slot} onClick={save}>Save</Button></>}>
    <Text label="Name" value={f.name ?? ''} onChange={name => set({ name })} placeholder="Water pump" />
    <Pick label="What is connected" value={f.type ?? 'other'} onChange={type => set({ type })} options={OUTPUT_TYPES} help={o ? undefined : 'Sets careful safety limits for this kind of device.'} />
    <Pick label="Connector" value={slot} onChange={setSlot} options={opts} />
    <PickMany label="Grow areas it serves" value={f.areas ?? []} onChange={areas => set({ areas })} options={state.areas.map(a => ({ value: a.id, label: a.name }))} />
    <Accordion disableGutters elevation={0} defaultExpanded={!!o} sx={{ border: 1, borderColor: 'divider', '&:before': { display: 'none' } }}><AccordionSummary expandIcon={<ExpandMoreIcon />}><Typography>Safety limits</Typography></AccordionSummary><AccordionDetails sx={{ display: 'grid', gap: 2 }}>
      <Row><Num label="Longest run" unit="s" value={f.maxOnS} onChange={v => set({ maxOnS: v as any })} min={0} help={o ? '0 means no limit' : 'Empty: chosen for you'} /><Num label="Most per day" unit="s" value={f.dailyMaxS} onChange={v => set({ dailyMaxS: v as any })} min={0} help="0 means no limit" /></Row>
      <Row><Num label="Shortest run" unit="s" value={f.minOnS} onChange={v => set({ minOnS: v as any })} min={0} /><Num label="Shortest pause" unit="s" value={f.minOffS} onChange={v => set({ minOffS: v as any })} min={0} help="Protects compressors" /></Row>
      <Row><Num label="Stop above" unit="A" value={f.maxAmps} onChange={v => set({ maxAmps: v })} min={0} help="Blocked pump or short circuit" /><Num label="Warn below" unit="A" value={f.minAmps} onChange={v => set({ minAmps: v })} min={0} help="Unplugged or broken" /></Row>
      <PickMany label="Runs together with" value={f.follows ?? []} onChange={follows => set({ follows })} options={others} help="For example one pump behind several valves." />
      <PickMany label="Never at the same time as" value={f.notWith ?? []} onChange={notWith => set({ notWith })} options={others} />
      <FormControlLabel control={<Switch checked={f.enabled ?? true} onChange={e => set({ enabled: e.target.checked })} />} label="In use" />
    </AccordionDetails></Accordion>
    <Confirm open={ask} title={`Remove ${o?.name}?`} text="The connector is switched off and becomes free." yes="Remove" onClose={() => setAsk(false)} onYes={async () => { if (await run(() => del('outputs/' + o!.id), 'Removed')) onClose(); }} />
  </Sheet>;
};

const Outputs: FC = () => {
  const { state, role } = useStore();
  const [edit, setEdit] = useState<Output | 'new' | null>(null);
  const used = new Set(state.outputs.map(o => `${o.node}|${o.ch}`));
  const slots: Slot[] = [...((state.system?.connectors ?? []) as string[]).map((label, ch) => ({ node: '', ch, label })), ...((state.system?.nodes ?? []) as any[]).flatMap(n => Array.from({ length: n.channels }, (_, ch) => ({ node: n.id, ch, label: `${n.name || n.id}, relay ${ch + 1}` })))].filter(s => !used.has(`${s.node}|${s.ch}`));
  const button = role !== 'viewer' ? <Button variant="contained" disabled={!slots.length} onClick={() => setEdit('new')}>Add an output</Button> : undefined;
  return <Page title="Outputs" action={state.outputs.length ? button : undefined} intro="Auto follows your automations. On and Off are manual and return to Auto after the time you choose.">
    {state.outputs.length ? <Grid min={290}>{state.outputs.map(o => <OutputCard key={o.id} o={o} onEdit={() => setEdit(o)} />)}</Grid> : <Empty title="No outputs yet" text="Tell the controller what is plugged into its output connectors: a pump, a light, a fan." action={button} />}
    {edit && <Form o={edit === 'new' ? undefined : edit} slots={slots} onClose={() => setEdit(null)} />}
  </Page>;
};
export default Outputs;
