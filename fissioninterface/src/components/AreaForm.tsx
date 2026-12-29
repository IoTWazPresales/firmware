import React, { FC, useState } from 'react';
import { Accordion, AccordionDetails, AccordionSummary, Button, FormControlLabel, Switch, Typography } from '@mui/material';
import ExpandMoreIcon from '@mui/icons-material/ExpandMore';
import { Area, Range } from '../lib/types';
import { post } from '../lib/api';
import { useAction, useStore } from '../lib/store';
import { Num, Opt, Pick, PickMany, Row, Sheet, Text } from './ui';
import { qLabel, qUnit } from '../lib/format';

export const AreaForm: FC<{ area?: Area; onClose: () => void; onSaved?: (id: string) => void }> = ({ area, onClose, onSaved }) => {
  const { state, crops } = useStore();
  const { run, busy } = useAction();
  const [name, setName] = useState(area?.name ?? '');
  const [crop, setCrop] = useState(area?.crop ?? '');
  const [stage, setStage] = useState(area?.stage ?? '');
  const [day, setDay] = useState<number | null>(area?.stageDay || 1);
  const [auto, setAuto] = useState(area?.autoAdvance ?? true);
  const [leaf, setLeaf] = useState<number | null>(area?.leafOffset ?? -2);
  const [cut, setCut] = useState<number | null>(area?.cutoutTemp ?? 40);
  const [targets, setTargets] = useState<Record<string, Range>>(area?.targets ?? {});
  const [sensors, setSensors] = useState<string[]>(state.sensors.filter(s => area && s.area === area.id).map(s => s.id));
  const [outputs, setOutputs] = useState<string[]>(state.outputs.filter(o => area && o.areas.includes(area.id)).map(o => o.id));
  const c = crops.find(x => x.id === crop);
  const st = c?.stages.find(s => s.id === stage) ?? c?.stages[0];
  const cropOpts: Opt[] = [{ value: 'none', label: 'No crop, I set my own limits' }, ...crops.map(x => ({ value: x.id, label: x.name, note: x.group }))];
  const keys = Array.from(new Set(['air_temp', 'air_temp_night', 'humidity', 'vpd', 'soil_moisture', 'co2', 'ph', 'ec', ...Object.keys(targets)]));
  const setT = (q: string, i: 0 | 1, v: number | null) => { const r: Range = [...(targets[q] ?? [null, null])] as Range; r[i] = v; const n = { ...targets, [q]: r }; if (r[0] === null && r[1] === null) delete n[q]; setTargets(n); };
  const save = async () => {
    let id = area?.id ?? '';
    const ok = await run(async () => {
      id = (await post(id ? 'areas/' + id : 'areas', { name: name.trim(), autoAdvance: auto, leafOffset: leaf, cutoutTemp: cut, targets })).id;
      if (crop && st && (crop !== area?.crop || st.id !== area?.stage || day !== area?.stageDay)) await post(`areas/${id}/crop`, { crop, stage: st.id, day: day ?? 1 });
      if (!crop && area?.crop) await post('areas/' + id, { crop: '', stage: '' });
      for (const s of state.sensors) { const want = sensors.includes(s.id); if (want !== (s.area === id)) await post('sensors/' + s.id, { area: want ? id : '' }); }
      for (const o of state.outputs) { const want = outputs.includes(o.id); if (want !== o.areas.includes(id)) await post('outputs/' + o.id, { areas: want ? [...o.areas, id] : o.areas.filter(x => x !== id) }); }
    }, 'Saved');
    if (ok) { onClose(); onSaved?.(id); }
  };
  return (
    <Sheet open title={area ? 'Settings of ' + area.name : 'New grow area'} onClose={onClose} actions={<><Button onClick={onClose}>Cancel</Button><Button variant="contained" disabled={busy || !name.trim()} onClick={save}>{area ? 'Save' : 'Create area'}</Button></>}>
      <Text label="Name" value={name} onChange={setName} placeholder="Veg tent" />
      <Pick label="Crop" value={crop || 'none'} onChange={v => { setCrop(v === 'none' ? '' : v); setStage(''); setDay(1); }} options={cropOpts} help={c?.note} />
      {c && st && <Row><Pick label="Stage" value={st.id} onChange={v => { setStage(v); setDay(1); }} options={c.stages.map(s => ({ value: s.id, label: s.name, note: s.days ? s.days + ' days' : undefined }))} /><Num label="Day of this stage" value={day} onChange={setDay} min={1} /></Row>}
      {c && <FormControlLabel control={<Switch checked={auto} onChange={e => setAuto(e.target.checked)} />} label="Move to the next stage by itself" />}
      <PickMany label="Sensors in this area" value={sensors} onChange={setSensors} options={state.sensors.map(s => ({ value: s.id, label: s.name + (s.area && s.area !== area?.id ? ` (now in ${state.areas.find(a => a.id === s.area)?.name})` : '') }))} />
      <PickMany label="Outputs that serve this area" value={outputs} onChange={setOutputs} options={state.outputs.map(o => ({ value: o.id, label: o.name }))} help="A shared pump or fan can serve several areas." />
      <Accordion disableGutters elevation={0} sx={{ border: 1, borderColor: 'divider', '&:before': { display: 'none' } }}><AccordionSummary expandIcon={<ExpandMoreIcon />}><Typography>My own limits</Typography></AccordionSummary><AccordionDetails sx={{ display: 'grid', gap: 2 }}>
        <Typography variant="body2" color="text.secondary">Leave a field empty to use the crop's value.</Typography>
        {keys.map(q => { const d = st?.targets[q]; return <Row key={q}><Num label={qLabel(q) + (q.endsWith('_night') ? ' at night' : '') + ', lowest'} unit={qUnit(q)} value={targets[q]?.[0] ?? null} onChange={v => setT(q, 0, v)} help={d && d[0] !== null ? 'Crop: ' + d[0] : undefined} /><Num label="highest" unit={qUnit(q)} value={targets[q]?.[1] ?? null} onChange={v => setT(q, 1, v)} help={d && d[1] !== null ? 'Crop: ' + d[1] : undefined} /></Row>; })}
        <Row><Num label="Cut lights and heaters above" unit="°C" value={cut} onChange={setCut} /><Num label="Leaf minus air temperature" unit="°C" value={leaf} onChange={setLeaf} help="Used to work out VPD" /></Row>
      </AccordionDetails></Accordion>
    </Sheet>
  );
};
