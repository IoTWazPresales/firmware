import { FC } from 'react';
import { Box, Typography } from '@mui/material';
import { Area } from '../lib/types';
import { ORDER, qLabel, qUnit, qValue, rangeState, rangeText } from '../lib/format';
import { Dot } from './ui';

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
