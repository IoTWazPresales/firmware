import React, { FC, useState } from 'react';
import { Box, Button, IconButton, Stack, Typography } from '@mui/material';
import CloseIcon from '@mui/icons-material/Close';
import { Crop, Stage } from '../lib/types';
import { del, post } from '../lib/api';
import { useAction, useStore } from '../lib/store';
import { qLabel, qUnit, rangeText, slug } from '../lib/format';
import { Confirm, Grid, Note, Num, Page, Panel, Row, Sheet, Text } from '../components/ui';

const KEYS = ['air_temp', 'air_temp_night', 'humidity', 'vpd', 'soil_moisture', 'co2', 'ec', 'ph'];
const name = (q: string) => qLabel(q) + (q.endsWith('_night') ? ' at night' : '');
const Editor: FC<{ crop: Crop; isNew: boolean; onClose: () => void }> = ({ crop, isNew, onClose }) => {
  const { run, busy } = useAction();
  const { reloadLibrary } = useStore();
  const [c, setC] = useState<Crop>(crop);
  const [ask, setAsk] = useState(false);
  const stage = (i: number, p: Partial<Stage>) => setC({ ...c, stages: c.stages.map((s, j) => j === i ? { ...s, ...p } : s) });
  const save = async () => {
    const ids = new Set<string>();
    const stages = c.stages.map(s => { let id = s.id || slug(s.name), n = 2; while (ids.has(id)) id = slug(s.name).slice(0, 24) + '_' + n++; ids.add(id); return { ...s, id }; });
    const { builtin, ...body } = { ...c, stages, id: isNew ? slug(c.name) : c.id };
    if (await run(async () => { await post('crops', body); await reloadLibrary(); }, 'Saved')) onClose();
  };
  return <Sheet open wide title={isNew ? 'New crop template' : c.name} onClose={onClose} actions={<>{!isNew && <Button color="error" sx={{ mr: 'auto' }} onClick={() => setAsk(true)}>Remove</Button>}<Button onClick={onClose}>Cancel</Button><Button variant="contained" onClick={save} disabled={busy || !c.name.trim() || !c.stages.length || c.stages.some(s => !s.name.trim())}>Save</Button></>}>
    <Row><Text label="Name" value={c.name} onChange={v => setC({ ...c, name: v })} /><Text label="Group" value={c.group} onChange={v => setC({ ...c, group: v })} /></Row>
    <Text label="Notes" value={c.note} onChange={v => setC({ ...c, note: v })} />
    {c.stages.map((s, i) => <Panel key={i}><Stack gap={2}>
      <Row><Text label={`Stage ${i + 1}`} value={s.name} onChange={v => stage(i, { name: v })} /><Num label="Days" value={s.days} onChange={v => stage(i, { days: v ?? 0 })} help="0 stays here" /><Num label="Light hours" value={s.lightHours ?? null} onChange={v => stage(i, { lightHours: v ?? undefined })} min={0} max={24} /><Num label="DLI" value={s.dli ?? null} onChange={v => stage(i, { dli: v ?? undefined })} />
        <IconButton aria-label="Remove this stage" onClick={() => setC({ ...c, stages: c.stages.filter((_, j) => j !== i) })}><CloseIcon /></IconButton></Row>
      <Box sx={{ display: 'grid', gridTemplateColumns: 'repeat(auto-fill, minmax(230px, 1fr))', gap: 2 }}>{KEYS.map(q => { const t = s.targets[q] ?? [null, null]; const set = (k: 0 | 1, v: number | null) => { const r: any = [...t]; r[k] = v; const n = { ...s.targets, [q]: r }; if (r[0] === null && r[1] === null) delete n[q]; stage(i, { targets: n }); };
        return <div key={q}><Typography variant="body2" color="text.secondary" sx={{ mb: 0.75 }}>{name(q)} {qUnit(q) && `(${qUnit(q)})`}</Typography><Stack direction="row" gap={1}><Num label="Low" value={t[0]} onChange={v => set(0, v)} /><Num label="High" value={t[1]} onChange={v => set(1, v)} /></Stack></div>; })}</Box>
    </Stack></Panel>)}
    <Button onClick={() => setC({ ...c, stages: [...c.stages, { id: '', name: '', days: 14, targets: {} }] })}>Add a stage</Button>
    <Confirm open={ask} title={`Remove ${c.name}?`} text="Areas that use it must be changed first." yes="Remove" onClose={() => setAsk(false)} onYes={async () => { if (await run(async () => { await del('crops/' + c.id); await reloadLibrary(); }, 'Removed')) onClose(); }} />
  </Sheet>;
};

const Crops: FC = () => {
  const { crops, role } = useStore();
  const [show, setShow] = useState<Crop | null>(null);
  const [edit, setEdit] = useState<{ crop: Crop; isNew: boolean } | null>(null);
  const [find, setFind] = useState('');
  const can = role !== 'viewer';
  const list = crops.filter(c => (c.name + c.group).toLowerCase().includes(find.toLowerCase()));
  const groups = Array.from(new Set(list.map(c => c.group)));
  return <Page title="Crops" intro="Each template holds the climate, water and light targets for every stage. Choose one in the settings of a grow area." action={can ? <Button variant="contained" onClick={() => setEdit({ isNew: true, crop: { id: '', name: '', group: 'My templates', note: '', stages: [{ id: '', name: 'Seedling', days: 14, targets: {} }] } })}>New template</Button> : undefined}>
    <Box sx={{ maxWidth: 320, mb: 1 }}><Text label="Search" value={find} onChange={setFind} /></Box>
    {groups.map(g => <Box key={g}><Typography component="h2" sx={{ fontWeight: 650, fontSize: 18, mt: 2, mb: 1 }} color="text.primary">{g}</Typography><Grid min={250}>{list.filter(c => c.group === g).map(c => <Panel key={c.id} sx={{ p: 0 }}><Button fullWidth onClick={() => setShow(c)} sx={{ justifyContent: 'flex-start', textAlign: 'left', p: 2, display: 'block' }}><Typography component="span" sx={{ fontWeight: 600, display: 'block' }} color="text.primary">{c.name}</Typography><Typography component="span" variant="body2" color="text.secondary">{c.stages.map(s => s.name).join(', ')}</Typography></Button></Panel>)}</Grid></Box>)}
    {show && <Sheet open wide title={show.name} onClose={() => setShow(null)} actions={<>{can && <Button onClick={() => { const c = JSON.parse(JSON.stringify(show)); if (show.builtin) { c.id = ''; c.name += ' (mine)'; c.group = 'My templates'; delete c.builtin; } setEdit({ crop: c, isNew: !!show.builtin }); setShow(null); }}>{show.builtin ? 'Copy and change' : 'Change'}</Button>}<Button variant="contained" onClick={() => setShow(null)}>Close</Button></>}>
      {show.note && <Note>{show.note}</Note>}
      <Grid min={240}>{show.stages.map(s => <Panel key={s.id}><Typography sx={{ fontWeight: 600 }} color="text.primary">{s.name}</Typography><Typography variant="body2" color="text.secondary" sx={{ mb: 1 }}>{s.days ? `${s.days} days` : 'Until you move on'}{s.lightHours !== undefined ? `, ${s.lightHours} h light` : ''}{s.dli ? `, DLI ${s.dli}` : ''}</Typography>
        {Object.entries(s.targets).map(([q, r]) => <Stack key={q} direction="row" justifyContent="space-between"><Typography variant="body2" color="text.secondary">{name(q)}</Typography><Typography variant="body2" color="text.primary">{rangeText(r)} {qUnit(q)}</Typography></Stack>)}</Panel>)}</Grid>
    </Sheet>}
    {edit && <Editor {...edit} onClose={() => setEdit(null)} />}
  </Page>;
};
export default Crops;
