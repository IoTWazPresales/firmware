import React, { FC, useEffect, useState } from 'react';
import { Box, Typography } from '@mui/material';
import { get } from '../lib/api';
import { useStore } from '../lib/store';
import { when } from '../lib/format';
import { Alerts } from '../components/Alerts';
import { Page, Panel, Text } from '../components/ui';

const Activity: FC = () => {
  const { state } = useStore();
  const [events, setEvents] = useState<{ t: number; who: string; what: string }[]>([]);
  const [find, setFind] = useState('');
  useEffect(() => { const load = () => get('events').then(setEvents).catch(() => {}); load(); const t = setInterval(load, 10000); return () => clearInterval(t); }, []);
  const list = events.filter(e => (e.who + ' ' + e.what).toLowerCase().includes(find.toLowerCase()));
  return <Page title="Alerts and log">
    {state.alerts.length ? <Alerts list={state.alerts} /> : <Panel><Typography>Everything is fine. There are no open alerts.</Typography></Panel>}
    <Typography component="h2" sx={{ fontWeight: 650, fontSize: 18, mt: 3, mb: 1 }} color="text.primary">What happened</Typography>
    <Box sx={{ maxWidth: 320, mb: 2 }}><Text label="Search the log" value={find} onChange={setFind} /></Box>
    <Panel>{list.length ? list.map((e, i) => <Box key={i} sx={{ display: 'grid', gridTemplateColumns: { xs: '1fr', sm: '150px 90px 1fr' }, columnGap: 2, py: 0.75, borderBottom: i < list.length - 1 ? 1 : 0, borderColor: 'divider' }}><Typography variant="body2" color="text.secondary">{when(e.t)}</Typography><Typography variant="body2" color="text.secondary">{e.who}</Typography><Typography variant="body2" color="text.primary">{e.what}</Typography></Box>) : <Typography color="text.secondary">Nothing yet.</Typography>}</Panel>
  </Page>;
};
export default Activity;
