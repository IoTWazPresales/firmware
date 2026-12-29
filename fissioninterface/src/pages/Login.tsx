import React, { FC, FormEvent, useState } from 'react';
import { Box, Button, Stack, Typography } from '@mui/material';
import { post, setToken } from '../lib/api';
import { Note, Panel, Pick, Text } from '../components/ui';
import { TIMEZONES } from '../lib/timezones';

const Login: FC<{ name: string; setup: boolean; onDone: () => void }> = ({ name, setup, onDone }) => {
  const [user, setUser] = useState(setup ? 'admin' : '');
  const [password, setPassword] = useState('');
  const [again, setAgain] = useState('');
  const [box, setBox] = useState(name);
  const [tz, setTz] = useState('SAST-2');
  const [error, setError] = useState('');
  const [busy, setBusy] = useState(false);
  const go = async (e: FormEvent) => {
    e.preventDefault();
    if (setup && password !== again) return setError('The two passwords are different');
    setBusy(true); setError('');
    try {
      const r = await post(setup ? 'setup' : 'login', { user, password, ...(setup ? { name: box, tz } : {}) });
      setToken(r.token);
      if (setup) await post('time', { epoch: Math.floor(Date.now() / 1000) }).catch(() => {});
      onDone();
    } catch (x: any) { setError(x.message); setBusy(false); }
  };
  return (
    <Box sx={{ minHeight: '100vh', display: 'grid', placeItems: 'center', p: 2 }}>
      <Panel sx={{ width: '100%', maxWidth: 400, p: 3 }}>
        <form onSubmit={go}><Stack gap={2}>
          <div><Typography component="h1" sx={{ fontSize: 24, fontWeight: 650 }} color="text.primary">{setup ? 'Set up your controller' : name}</Typography>
            <Typography color="text.secondary">{setup ? 'Choose the admin account. You need it to change anything later.' : 'Sign in to continue.'}</Typography></div>
          {setup && <Text label="Controller name" value={box} onChange={setBox} />}
          {setup && <Pick label="Time zone" value={tz} onChange={setTz} options={TIMEZONES} />}
          <Text label="User name" value={user} onChange={setUser} autoComplete="username" />
          <Text label="Password" type="password" value={password} onChange={setPassword} help={setup ? 'At least 8 characters' : undefined} autoComplete={setup ? 'new-password' : 'current-password'} />
          {setup && <Text label="Repeat the password" type="password" value={again} onChange={setAgain} autoComplete="new-password" />}
          {error && <Note severity="error">{error}</Note>}
          <Button type="submit" variant="contained" disabled={busy || !user || !password}>{setup ? 'Create account' : 'Sign in'}</Button>
        </Stack></form>
      </Panel>
    </Box>
  );
};
export default Login;
