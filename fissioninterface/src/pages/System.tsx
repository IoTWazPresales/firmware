import React, { FC, ReactNode, useCallback, useEffect, useState } from 'react';
import { Box, Button, FormControlLabel, LinearProgress, Stack, Switch, Typography } from '@mui/material';
import { ApiError, del, get, getToken, post } from '../lib/api';
import { useAction, useStore } from '../lib/store';
import { duration } from '../lib/format';
import { TIMEZONES } from '../lib/timezones';
import { Confirm, Dot, Grid, Note, Num, Page, Panel, Pick, Sheet, Text } from '../components/ui';

const Section: FC<{ title: string; children: ReactNode }> = ({ title, children }) => <Panel><Typography component="h2" sx={{ fontWeight: 650, fontSize: 17, mb: 1.5 }} color="text.primary">{title}</Typography><Stack gap={2} alignItems="flex-start" sx={{ '& > .MuiTextField-root': { maxWidth: 420 } }}>{children}</Stack></Panel>;
const Fact: FC<{ k: string; v: ReactNode }> = ({ k, v }) => <Stack direction="row" justifyContent="space-between" gap={2} sx={{ width: '100%' }}><Typography variant="body2" color="text.secondary">{k}</Typography><Typography variant="body2" color="text.primary" align="right">{v}</Typography></Stack>;

const Wifi: FC = () => {
  const { state } = useStore(); const { run, busy } = useAction();
  const w = state.system?.wifi ?? {};
  const [nets, setNets] = useState<any[] | null>(null);
  const [scanning, setScanning] = useState(false);
  const [ssid, setSsid] = useState(''); const [pw, setPw] = useState('');
  const look = async () => { setScanning(true); try { for (let i = 0; i < 12; i++) { const r = await get('wifi/scan' + (i ? '' : '?start=1')); if (!r.running) { setNets(r.networks); break; } await new Promise(f => setTimeout(f, 1000)); } } catch { setNets([]); } setScanning(false); };
  return <Section title="Wi-Fi">
    <Fact k="Connected to" v={w.ssid ? `${w.ssid} (${w.rssi} dBm)` : 'Not connected'} /><Fact k="Address" v={w.ip || '–'} />{w.ap && <Fact k="Own setup network" v={w.ap} />}
    <Button size="small" onClick={look} disabled={scanning}>{scanning ? 'Looking for networks…' : 'Look for networks'}</Button>
    {nets && (nets.length ? <Pick label="Network" value={ssid} onChange={setSsid} options={nets.map(n => ({ value: n.ssid, label: n.ssid, note: `${n.rssi} dBm${n.open ? ', open' : ''}` }))} /> : <Text label="Network name" value={ssid} onChange={setSsid} />)}
    {(ssid || nets) && <Text label="Password" type="password" value={pw} onChange={setPw} autoComplete="off" />}
    {(ssid || nets) && <Button variant="contained" disabled={!ssid || busy} onClick={async () => { if (await run(() => post('wifi', { ssid, password: pw }), 'Connecting. If the address changes, open the new one.')) { setPw(''); setNets(null); setSsid(''); } }}>Connect</Button>}
  </Section>;
};
const Update: FC = () => {
  const { state } = useStore(); const s = state.system ?? {};
  const [file, setFile] = useState<File | null>(null); const [pct, setPct] = useState<number | null>(null); const [msg, setMsg] = useState<{ bad: boolean; text: string } | null>(null);
  const send = () => { const x = new XMLHttpRequest(); x.open('POST', '/api/v1/firmware'); x.setRequestHeader('Authorization', 'Bearer ' + getToken()); x.setRequestHeader('Content-Type', 'application/octet-stream');
    x.upload.onprogress = e => setPct(e.loaded / e.total * 100); x.onerror = () => { setPct(null); setMsg({ bad: true, text: 'The connection broke. The old version is still running.' }); };
    x.onload = () => { setPct(null); let e = ''; try { e = JSON.parse(x.responseText).error; } catch { /* no body */ } setMsg(x.status === 200 ? { bad: false, text: 'Installed. The controller restarts now. If the new version does not start properly, it goes back to this one.' } : { bad: true, text: e || 'The update was refused.' }); }; setMsg(null); setPct(0); x.send(file!); };
  return <Section title="Firmware">
    <Fact k="Version" v={s.version ?? '–'} /><Fact k="Board" v={s.board ?? '–'} /><Fact k="Running for" v={duration(state.uptimeS)} />{s.resetReason && <Fact k="Last restart" v={s.resetReason} />}{s.freeHeap !== undefined && <Fact k="Free memory" v={`${Math.round(s.freeHeap / 1024)} kB`} />}{s.storage && <Fact k="Storage used" v={`${(s.storage.used / 1048576).toFixed(1)} of ${(s.storage.total / 1048576).toFixed(1)} MB`} />}
    {s.simulator ? <Typography variant="body2" color="text.secondary">Updates are not available in the simulator.</Typography> : <><Button component="label" variant="outlined">{file ? file.name : 'Choose a firmware file'}<input hidden type="file" accept=".bin" onChange={e => setFile(e.target.files?.[0] ?? null)} /></Button>{file && <Button variant="contained" onClick={send} disabled={pct !== null}>Install</Button>}{pct !== null && <LinearProgress variant="determinate" value={pct} sx={{ width: '100%' }} />}</>}
    {msg && <Note severity={msg.bad ? 'error' : 'success'}>{msg.text}</Note>}
  </Section>;
};
const RELAYS = [{ value: 'shelly2', label: 'Shelly Plus / Pro / Gen3', note: 'Switches itself off when it loses the controller' }, { value: 'shelly1', label: 'Shelly, first generation', note: 'Switches itself off when it loses the controller' }, { value: 'tasmota', label: 'Tasmota', note: 'Switches itself off when it loses the controller' }, { value: 'custom', label: 'Something else with web addresses', note: 'Use {ch} for the channel and {ttl} for the time limit in seconds' }];
const RelayForm: FC<{ node?: any; onClose: () => void }> = ({ node, onClose }) => {
  const { run, busy } = useAction(); const [f, setF] = useState<any>(node ?? { name: '', kind: 'shelly2', host: '', channels: 1, onUrl: '', offUrl: '' }); const set = (p: any) => setF({ ...f, ...p });
  return <Sheet open title={node ? node.name : 'Add a Wi-Fi relay'} onClose={onClose} actions={<>{node && <Button color="error" sx={{ mr: 'auto' }} onClick={async () => { if (await run(() => del('wireless/nodes/' + node.id), 'Removed')) onClose(); }}>Remove</Button>}<Button onClick={onClose}>Cancel</Button><Button variant="contained" disabled={busy || !f.name.trim()} onClick={async () => { const { name, kind, host, channels, onUrl, offUrl } = f; if (await run(() => post('wireless/nodes' + (node ? '/' + node.id : ''), { name, kind, host, channels, onUrl, offUrl }), 'Saved. Now add its relays on the Outputs page.')) onClose(); }}>Save</Button></>}>
    <Text label="Name" value={f.name} onChange={name => set({ name })} placeholder="Greenhouse plug" />
    {f.kind !== 'board' && <><Pick label="Make" value={f.kind} onChange={kind => set({ kind })} options={RELAYS} />
      {f.kind === 'custom' ? <><Text label="Address that switches on" value={f.onUrl ?? ''} onChange={onUrl => set({ onUrl })} mono /><Text label="Address that switches off" value={f.offUrl ?? ''} onChange={offUrl => set({ offUrl })} mono /><Note severity="warning">Only use a relay that switches itself off after a time. Otherwise a pump could stay on when the Wi-Fi fails.</Note></> : <Text label="Address on your network" value={f.host ?? ''} onChange={host => set({ host })} placeholder="192.168.1.40" help="Give the relay a fixed address in your router." />}
      <Num label="Number of relays" value={f.channels} onChange={channels => set({ channels: channels ?? 1 })} min={1} max={16} /></>}
  </Sheet>;
};
const Wireless: FC<{ can: boolean }> = ({ can }) => {
  const { state } = useStore(); const { run, busy } = useAction(); const w = state.wireless; const [form, setForm] = useState<any>(null); const [gone, setGone] = useState<any>(null);
  return <Section title="Wireless">
    <Dot tone={w.lorawan.available ? 'good' : 'idle'} label={`LoRaWAN gateway: ${w.lorawan.available ? `ready, ${w.lorawan.region}, ${w.lorawan.packets} messages` : w.lorawan.note}`} />
    <Dot tone={w.bluetooth.available ? 'good' : 'idle'} label={`Bluetooth: ${w.bluetooth.available ? 'listening' : w.bluetooth.note}`} />
    {w.lorawan.devices.map(d => <Stack key={d.devEui} direction="row" justifyContent="space-between" alignItems="center" sx={{ width: '100%' }}><Dot tone={d.joined ? 'good' : 'idle'} label={`${d.name || d.devEui}: ${d.joined ? 'joined' : 'waiting for it to join'}${d.rssi ? `, ${Math.round(d.rssi)} dBm` : ''}`} />{can && <Button size="small" onClick={() => setGone(d)}>Remove</Button>}</Stack>)}
    <Typography sx={{ fontWeight: 600 }} color="text.primary">Wireless relays</Typography>
    {!state.nodes.length && <Typography variant="body2" color="text.secondary">None yet. Use NeuroGrow relay boards, or Wi-Fi plugs from Shelly or with Tasmota.</Typography>}
    {state.nodes.map(n => <Stack key={n.id} direction="row" justifyContent="space-between" alignItems="center" sx={{ width: '100%' }}><Dot tone={n.online ? 'good' : n.ageS === undefined && !n.error ? 'idle' : 'bad'} label={`${n.name}, ${n.channels} ${n.channels === 1 ? 'relay' : 'relays'}${n.online ? '' : n.error ? ': ' + n.error : n.ageS === undefined ? ', not used yet' : ', no contact'}`} />{can && <Button size="small" onClick={() => setForm(n)}>Change</Button>}</Stack>)}
    {w.pairing > 0 ? <Note>Hold the button on the relay board for 3 seconds. Waiting for {w.pairing} more seconds.</Note> : can && <Stack direction="row" gap={1} flexWrap="wrap"><Button size="small" variant="outlined" disabled={busy} onClick={() => run(() => post('wireless/pair', { seconds: 120 }))}>Pair a relay board</Button><Button size="small" onClick={() => setForm('new')}>Add a Wi-Fi relay</Button></Stack>}
    {form && <RelayForm node={form === 'new' ? undefined : form} onClose={() => setForm(null)} />}
    <Confirm open={!!gone} title={`Remove ${gone?.name || gone?.devEui}?`} text="It must join again before it can report." yes="Remove" onClose={() => setGone(null)} onYes={() => run(() => del('wireless/devices/' + gone.devEui), 'Removed')} />
  </Section>;
};
const Users: FC = () => {
  const { user } = useStore(); const { run, busy } = useAction();
  const [list, setList] = useState<any[]>([]); const [open, setOpen] = useState(false); const [f, setF] = useState({ name: '', password: '', role: 'operator' }); const [gone, setGone] = useState('');
  const load = useCallback(() => { get('users').then(setList).catch(() => {}); }, []); useEffect(load, [load]);
  return <Section title="People">{list.map(u => <Stack key={u.name} direction="row" justifyContent="space-between" alignItems="center" sx={{ width: '100%' }}><Typography variant="body2" color="text.primary">{u.name} <Typography component="span" variant="body2" color="text.secondary">{u.role}</Typography></Typography>{u.name !== user && <Button size="small" onClick={() => setGone(u.name)}>Remove</Button>}</Stack>)}
    <Button size="small" onClick={() => setOpen(true)}>Add a person</Button>
    <Sheet open={open} title="Add a person" onClose={() => setOpen(false)} actions={<><Button onClick={() => setOpen(false)}>Cancel</Button><Button variant="contained" disabled={busy || !f.name || f.password.length < 8} onClick={async () => { if (await run(() => post('users', f), 'Saved')) { setOpen(false); setF({ name: '', password: '', role: 'operator' }); load(); } }}>Save</Button></>}><Text label="User name" value={f.name} onChange={name => setF({ ...f, name })} autoComplete="off" /><Text label="Password" type="password" value={f.password} onChange={password => setF({ ...f, password })} help="At least 8 characters" autoComplete="new-password" /><Pick label="May do" value={f.role} onChange={role => setF({ ...f, role })} options={[{ value: 'admin', label: 'Everything' }, { value: 'operator', label: 'Run the grow', note: 'Areas, sensors, outputs and automations, but no system settings' }, { value: 'viewer', label: 'Only look' }]} /></Sheet>
    <Confirm open={!!gone} title={`Remove ${gone}?`} text="They are signed out straight away." yes="Remove" onClose={() => setGone('')} onYes={async () => { await run(() => del('users/' + gone), 'Removed'); load(); }} />
  </Section>;
};
const General: FC = () => {
  const { run, busy } = useAction(); const [s, setS] = useState<any>(null);
  useEffect(() => { get('settings').then(setS).catch(() => {}); }, []);
  if (!s) return null;
  const zones = TIMEZONES.some(t => t.value === s.tz) ? TIMEZONES : [...TIMEZONES, { value: s.tz, label: s.tz }];
  return <Section title="General"><Text label="Controller name" value={s.name} onChange={name => setS({ ...s, name })} /><Pick label="Time zone" value={s.tz} onChange={tz => setS({ ...s, tz })} options={zones} />
    <Text label="Send alerts to" value={s.webhook} onChange={webhook => setS({ ...s, webhook })} placeholder="https://ntfy.sh/your-topic" help="Optional web address. Free apps such as ntfy turn it into phone notifications." />
    <FormControlLabel control={<Switch checked={s.autoSetup} onChange={e => setS({ ...s, autoSetup: e.target.checked })} />} label="Set up plugged-in sensors by itself" />
    <Stack direction="row" gap={1} flexWrap="wrap"><Button variant="contained" disabled={busy} onClick={() => run(() => post('settings', { name: s.name, tz: s.tz, webhook: s.webhook, autoSetup: s.autoSetup }), 'Saved')}>Save</Button><Button onClick={() => run(() => post('time', { epoch: Math.floor(Date.now() / 1000) }), 'Clock set')}>Set the clock from this device</Button></Stack></Section>;
};
const Backup: FC = () => {
  const { run } = useAction(); const { reloadLibrary } = useStore(); const [data, setData] = useState<any>(null);
  const save = async () => { const b = await get('backup'); const a = document.createElement('a'); a.href = URL.createObjectURL(new Blob([JSON.stringify(b, null, 1)], { type: 'application/json' })); a.download = `neurogrow-${new Date().toISOString().slice(0, 10)}.json`; a.click(); };
  return <Section title="Backup"><Typography variant="body2" color="text.secondary">Holds all areas, sensors, outputs, automations and templates. Passwords and history are not in it.</Typography>
    <Stack direction="row" gap={1}><Button variant="outlined" onClick={() => run(save)}>Download</Button><Button component="label">Restore<input hidden type="file" accept=".json,application/json" onChange={async e => { const f = e.target.files?.[0]; e.target.value = ''; if (f) run(async () => { let j; try { j = JSON.parse(await f.text()); } catch { throw new ApiError(400, 'This file is not a backup'); } setData(j); }); }} /></Button></Stack>
    <Confirm open={!!data} title="Restore this backup?" text={`It replaces the present setup with "${data?.name}". Outputs are off for a moment.`} yes="Restore" onClose={() => setData(null)} onYes={() => { const d = data; run(async () => { await post('backup', d); await reloadLibrary(); }, 'Restored'); }} /></Section>;
};
const Password: FC = () => {
  const { run, busy } = useAction(); const [a, setA] = useState(''); const [b, setB] = useState('');
  return <Section title="Your password"><Text label="Current password" type="password" value={a} onChange={setA} autoComplete="current-password" /><Text label="New password" type="password" value={b} onChange={setB} autoComplete="new-password" help="At least 8 characters" /><Button disabled={busy || !a || b.length < 8} onClick={async () => { if (await run(() => post('password', { old: a, new: b }), 'Password changed')) { setA(''); setB(''); } }}>Change password</Button></Section>;
};
const System: FC = () => {
  const { state, role } = useStore(); const { run } = useAction(); const [ask, setAsk] = useState<'' | 'restart' | 'erase'>(''); const [word, setWord] = useState(''); const admin = role === 'admin';
  return <Page title="System"><Stack gap={2}>
    {state.safeMode && admin && <Box><Button variant="contained" onClick={() => run(() => post('resume'), 'Automations are running again')}>Resume automations</Button></Box>}
    <Grid min={360}>{admin && <General />}{admin && <Wifi />}<Wireless can={role !== 'viewer'} /><Update />{admin && <Users />}<Password />{admin && <Backup />}
      {admin && <Section title="Restart or erase"><Stack direction="row" gap={1}><Button variant="outlined" onClick={() => setAsk('restart')}>Restart</Button><Button color="error" onClick={() => setAsk('erase')}>Erase everything</Button></Stack></Section>}</Grid>
    <Confirm open={ask === 'restart'} title="Restart the controller?" text="All outputs are off for about ten seconds." yes="Restart" onClose={() => setAsk('')} onYes={() => run(() => post('restart'), 'Restarting')} />
    <Sheet open={ask === 'erase'} title="Erase everything?" onClose={() => setAsk('')} actions={<><Button onClick={() => setAsk('')}>Cancel</Button><Button color="error" variant="contained" disabled={word !== 'erase'} onClick={() => { setAsk(''); run(() => post('factory-reset', { confirm: 'erase' }), 'Erased. The controller starts as new.'); }}>Erase</Button></>}><Typography>Areas, sensors, automations, users and history are removed for good. Download a backup first.</Typography><Text label="Type erase to confirm" value={word} onChange={setWord} /></Sheet>
  </Stack></Page>;
};
export default System;
