import React, { FC } from 'react';
import { Alert, Button, Stack } from '@mui/material';
import { AlertItem } from '../lib/types';
import { post } from '../lib/api';
import { useAction, useStore } from '../lib/store';
import { when } from '../lib/format';

export const Alerts: FC<{ list: AlertItem[] }> = ({ list }) => {
  const { run } = useAction();
  const { role, state } = useStore();
  const rank = { critical: 0, warning: 1, info: 2 };
  return <Stack gap={1}>{[...list].sort((a, b) => rank[a.severity] - rank[b.severity]).map(a => (
    <Alert key={a.key} severity={a.severity === 'critical' ? 'error' : a.severity} variant="outlined" sx={{ opacity: a.acked ? 0.7 : 1 }}
      action={role !== 'viewer' && !a.acked ? <Button size="small" color="inherit" onClick={() => run(() => post(`alerts/${encodeURIComponent(a.key)}/ack`))}>{a.severity === 'info' ? 'Dismiss' : 'Seen'}</Button> : undefined}>
      {a.area ? <b>{state.areas.find(x => x.id === a.area)?.name}: </b> : null}{a.text} <span style={{ opacity: 0.7 }}>{when(a.since)}</span>
    </Alert>))}</Stack>;
};
