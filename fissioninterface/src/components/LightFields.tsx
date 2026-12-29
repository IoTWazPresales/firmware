import React, { FC } from 'react';
import { Box, Button, FormControlLabel, IconButton, Slider, Stack, Switch, Typography } from '@mui/material';
import CloseIcon from '@mui/icons-material/Close';
import { Lamp, Output } from '../lib/types';
import { COLOURS, colour, lampOn, MIXES, mixText, percent } from '../lib/lights';
import { useStore } from '../lib/store';
import { Num, Pick, Row } from './ui';

const Swatch: FC<{ c: string }> = ({ c }) => <Box component="span" sx={{ width: 12, height: 12, borderRadius: '50%', bgcolor: colour(c).hex, border: 1, borderColor: 'divider', flexShrink: 0, display: 'inline-block' }} />;

// What each colour gives right now
export const LampLevels: FC<{ o: Output }> = ({ o }) => (!o.lamps?.length ? null : (
  <Stack direction="row" flexWrap="wrap" columnGap={1.5} rowGap={0.25} sx={{ my: 0.5 }}>
    {o.lamps.map((l) => <Stack key={l.ch} direction="row" alignItems="center" gap={0.5} component="span"><Swatch c={l.colour} /><Typography variant="caption" color="text.secondary" component="span">{colour(l.colour).label} {percent(l.now ?? 0)}</Typography></Stack>)}
    {o.on && o.mixNow && o.mix === 'stage' && <Typography variant="caption" color="text.secondary">{MIXES[o.mixNow]?.label} mix</Typography>}
  </Stack>
));

// Brightness and colours of a light: one line for each colour that has its own dimming wire
export const LightFields: FC<{ f: Partial<Output>; id?: string; node: string; ch: number; set: (p: Partial<Output>) => void }> = ({ f, id, node, ch, set }) => {
  const { state } = useStore();
  const lamps = f.lamps ?? [];
  const mine = (c: number) => state.outputs.some((o) => o.id === id && o.lamps?.some((l) => l.ch === c));
  const places = (state.board.outputPlaces ?? []).map((p, c) => ({ ...p, c }))
    .filter((p) => p.dims && p.present && ((node === '' && p.c === ch) || mine(p.c) || (!lampOn(state, p.c) && !state.outputs.some((o) => o.id !== id && o.node === '' && o.ch === p.c))));
  const free = places.filter((p) => !lamps.some((l) => l.ch === p.c));
  const change = (i: number, p: Partial<Lamp>) => set({ lamps: lamps.map((l, j) => (j === i ? { ...l, ...p } : l)) });
  const parts = MIXES[f.mix ?? 'stage']?.parts;
  const kinds = COLOURS.filter((c) => lamps.some((l) => l.colour === c.value));
  if (!places.length && !lamps.length) return null;
  return (
    <Stack gap={2}>
      <div>
        <Typography sx={{ fontWeight: 600 }} color="text.primary">Brightness and colours</Typography>
        <Typography variant="body2" color="text.secondary">{lamps.length ? 'Every colour is dimmed at its own connector.' : 'Add a line for each wire that dims this light: a 0-10 V dimmer, or an LED strip on a 24 V output. A white lamp needs one line.'}</Typography>
      </div>
      {lamps.map((l, i) => (
        <Stack key={i} direction="row" alignItems="flex-start" gap={0.5}>
          <Box sx={{ pt: 1.5, pr: 0.5 }}><Swatch c={l.colour} /></Box>
          <Box sx={{ flex: 1, minWidth: 0 }}><Row>
            <Pick label="Colour" value={l.colour} onChange={(v) => change(i, { colour: v })} options={COLOURS} />
            <Pick label="Dimmed at" value={String(l.ch)} onChange={(v) => change(i, { ch: Number(v) })} options={places.filter((p) => p.c === l.ch || !lamps.some((x) => x.ch === p.c)).map((p) => ({ value: String(p.c), label: `${p.label}, ${p.plug}`, note: p.signal ? `0-10 V, ${p.pin}` : p.pin }))} />
            <Num label="Highest" unit="%" value={Math.round(l.most * 100)} onChange={(v) => change(i, { most: (v ?? 100) / 100 })} min={5} max={100} />
          </Row></Box>
          <IconButton aria-label={`Remove ${colour(l.colour).label}`} onClick={() => set({ lamps: lamps.filter((_, j) => j !== i) })}><CloseIcon /></IconButton>
        </Stack>
      ))}
      {free.length > 0 && <Button sx={{ alignSelf: 'flex-start' }} onClick={() => set({ lamps: [...lamps, { colour: ['white', 'red', 'blue', 'farred', 'warm', 'cool', 'green', 'uv'].find((c) => !lamps.some((l) => l.colour === c)) ?? 'white', ch: free[0].c, most: 1 }] })}>{lamps.length ? 'Add another colour' : 'Add a dimmed colour'}</Button>}
      {lamps.length > 0 && (
        <>
          <Pick label="Colour mix" value={f.mix ?? 'stage'} onChange={(v) => set(v === 'own' && !Object.keys(f.own ?? {}).length ? { mix: v, own: { ...(parts ?? MIXES.veg.parts!) } } : { mix: v })} options={Object.entries(MIXES).map(([value, m]) => ({ value, label: m.label, note: m.note }))}
            help={parts ? mixText(lamps, parts) : f.mix === 'own' ? undefined : (f.areas?.length ? `Now: ${MIXES[f.mixNow ?? 'veg']?.label}. ` : 'Give the light a grow area with a crop, otherwise it uses the leaf growth mix. ')} />
          {f.mix === 'own' && kinds.map((c) => (
            <div key={c.value}>
              <Typography variant="body2" color="text.secondary"><Swatch c={c.value} /> {c.label} {percent(f.own?.[c.value] ?? 0)}</Typography>
              <Slider value={Math.round((f.own?.[c.value] ?? 0) * 100)} min={0} max={100} step={5} onChange={(_, v) => set({ own: { ...f.own, [c.value]: (v as number) / 100 } })} aria-label={c.label} size="small" />
            </div>
          ))}
          <FormControlLabel control={<Switch checked={f.heatDim ?? true} onChange={(e) => set({ heatDim: e.target.checked })} />} label="Dim when the grow area gets too hot" />
        </>
      )}
    </Stack>
  );
};
