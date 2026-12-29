import React, { FC, useState } from 'react';
import { Button, Stack, Typography } from '@mui/material';
import { Conn, Driver } from '../lib/types';
import { post } from '../lib/api';
import { num } from '../lib/format';
import { ConnFields, isWireless } from './ConnFields';
import { Note, Panel, Text } from './ui';

// Reads the sensor once (or decodes an example message) and shows every value
export const TryBox: FC<{ driver: Driver | string; info: Partial<Driver>; conn: Conn; onConn?: (c: Conn) => void; payload?: string }> = ({ driver, info, conn, onConn, payload: given }) => {
  const radio = isWireless(info.bus || '');
  const [payload, setPayload] = useState(given ?? '');
  const [res, setRes] = useState<any>(null);
  const [busy, setBusy] = useState(false);
  const go = async () => {
    setBusy(true);
    try { setRes(await post('try', { driver, conn, ...(radio ? { payload } : {}) })); } catch (e: any) { setRes({ ok: false, error: e.message, values: [] }); }
    setBusy(false);
  };
  return <Panel><Stack gap={2}>
    {onConn && !radio && <ConnFields driver={info} conn={conn} onChange={onConn} />}
    {radio && <Text label="An example message from the sensor" value={payload} onChange={setPayload} mono multiline={info.format === 'json'} help={info.format === 'json' ? 'JSON, for example {"temperature": 22.5}' : 'As hex bytes, for example 01 75 64 03 67 E1 00. Datasheets usually have one.'} />}
    <Button variant="outlined" onClick={go} disabled={busy || (radio && !payload.trim())} sx={{ alignSelf: 'flex-start' }}>{busy ? 'Reading…' : 'Test it'}</Button>
    {res && (res.error && <Note severity={res.ok ? 'warning' : 'error'}>{res.error}</Note>)}
    {res && res.values?.map((v: any) => <Stack key={v.id} direction="row" justifyContent="space-between"><Typography variant="body2" color="text.secondary">{v.label}</Typography><Typography variant="body2" color="text.primary">{v.value !== null ? `${num(v.value)} ${v.unit}` : v.problem ?? 'not in this message'}</Typography></Stack>)}
    {res?.raw && <Typography variant="body2" color="text.secondary" sx={{ fontFamily: 'ui-monospace, monospace', wordBreak: 'break-all' }}>Bytes: {res.raw}</Typography>}
  </Stack></Panel>;
};
