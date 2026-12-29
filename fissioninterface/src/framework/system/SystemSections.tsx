import { FC, ReactNode, useCallback, useEffect, useState } from 'react';
import { Button, FormControlLabel, Stack, Switch, Typography } from '@mui/material';
import { ApiError, del, get, post } from '../../lib/api';
import { useAction, useStore } from '../../lib/store';
import { SectionContent } from '../../components';
import { Confirm, Dot, Note, Num, Pick, Sheet, Text } from '../../components/ui';

const Section: FC<{ title: string; children: ReactNode }> = ({ title, children }) => <SectionContent title={title} titleGutter><Stack gap={2} alignItems="flex-start" sx={{ '& > .MuiTextField-root': { maxWidth: 480 } }}>{children}</Stack></SectionContent>;

const RELAYS = [{ value: 'shelly2', label: 'Shelly Plus / Pro / Gen3', note: 'Switches itself off when it loses the controller' }, { value: 'shelly1', label: 'Shelly, first generation', note: 'Switches itself off when it loses the controller' }, { value: 'tasmota', label: 'Tasmota', note: 'Switches itself off when it loses the controller' }, { value: 'custom', label: 'Something else with web addresses', note: 'Use {ch} for the channel and {ttl} for the time limit in seconds' }];
const RelayForm: FC<{ node?: any; onClose: () => void }> = ({ node, onClose }) => {
  const { run, busy } = useAction(); const [f, setF] = useState<any>(node ?? { name: '', kind: 'shelly2', host: '', channels: 1, onUrl: '', offUrl: '' }); const set = (p: any) => setF({ ...f, ...p });
  return <Sheet open title={node ? node.name : 'Add a Wi-Fi relay'} onClose={onClose} actions={<>{node && <Button color="error" sx={{ mr: 'auto' }} onClick={async () => { if (await run(() => del('wireless/nodes/' + node.id), 'Removed')) onClose(); }}>Remove</Button>}<Button onClick={onClose}>Cancel</Button><Button variant="contained" disabled={busy || !f.name.trim()} onClick={async () => { const { name, kind, host, channels, onUrl, offUrl } = f; if (await run(() => post('wireless/nodes' + (node ? '/' + node.id : ''), { name, kind, host, channels, onUrl, offUrl }), 'Saved. Now choose what its relays switch on the Control Panel.')) onClose(); }}>Save</Button></>}>
    <Text label="Name" value={f.name} onChange={name => set({ name })} placeholder="Greenhouse plug" />
    {f.kind !== 'board' && <><Pick label="Make" value={f.kind} onChange={kind => set({ kind })} options={RELAYS} />
      {f.kind === 'custom' ? <><Text label="Address that switches on" value={f.onUrl ?? ''} onChange={onUrl => set({ onUrl })} mono /><Text label="Address that switches off" value={f.offUrl ?? ''} onChange={offUrl => set({ offUrl })} mono /><Note severity="warning">Only use a relay that switches itself off after a time. Otherwise a pump could stay on when the Wi-Fi fails.</Note></> : <Text label="Address on your network" value={f.host ?? ''} onChange={host => set({ host })} placeholder="192.168.1.40" help="Give the relay a fixed address in your router." />}
      <Num label="Number of relays" value={f.channels} onChange={channels => set({ channels: channels ?? 1 })} min={1} max={16} /></>}
  </Sheet>;
};
export const Wireless: FC<{ can: boolean }> = ({ can }) => {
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
export const Users: FC = () => {
  const { user } = useStore(); const { run, busy } = useAction();
  const [list, setList] = useState<any[]>([]); const [open, setOpen] = useState(false); const [f, setF] = useState({ name: '', password: '', role: 'operator' }); const [gone, setGone] = useState('');
  const load = useCallback(() => { get('users').then(setList).catch(() => {}); }, []); useEffect(load, [load]);
  return <Section title="People">{list.map(u => <Stack key={u.name} direction="row" justifyContent="space-between" alignItems="center" sx={{ width: '100%' }}><Typography variant="body2" color="text.primary">{u.name} <Typography component="span" variant="body2" color="text.secondary">{u.role}</Typography></Typography>{u.name !== user && <Button size="small" onClick={() => setGone(u.name)}>Remove</Button>}</Stack>)}
    <Button size="small" onClick={() => setOpen(true)}>Add a person</Button>
    <Sheet open={open} title="Add a person" onClose={() => setOpen(false)} actions={<><Button onClick={() => setOpen(false)}>Cancel</Button><Button variant="contained" disabled={busy || !f.name || f.password.length < 8} onClick={async () => { if (await run(() => post('users', f), 'Saved')) { setOpen(false); setF({ name: '', password: '', role: 'operator' }); load(); } }}>Save</Button></>}><Text label="User name" value={f.name} onChange={name => setF({ ...f, name })} autoComplete="off" /><Text label="Password" type="password" value={f.password} onChange={password => setF({ ...f, password })} help="At least 8 characters" autoComplete="new-password" /><Pick label="May do" value={f.role} onChange={role => setF({ ...f, role })} options={[{ value: 'admin', label: 'Everything' }, { value: 'operator', label: 'Run the grow', note: 'Areas, sensors, outputs and automations, but no system settings' }, { value: 'viewer', label: 'Only look' }]} /></Sheet>
    <Confirm open={!!gone} title={`Remove ${gone}?`} text="They are signed out straight away." yes="Remove" onClose={() => setGone('')} onYes={async () => { await run(() => del('users/' + gone), 'Removed'); load(); }} />
  </Section>;
};
export const General: FC = () => {
  const { run, busy } = useAction(); const [s, setS] = useState<any>(null);
  useEffect(() => { get('settings').then(setS).catch(() => {}); }, []);
  if (!s) return null;
  return <Section title="General"><Text label="Controller name" value={s.name} onChange={name => setS({ ...s, name })} />
    <Text label="Send alerts to" value={s.webhook} onChange={webhook => setS({ ...s, webhook })} placeholder="https://ntfy.sh/your-topic" help="Optional web address. Free apps such as ntfy turn it into phone notifications." />
    <FormControlLabel control={<Switch checked={s.autoSetup} onChange={e => setS({ ...s, autoSetup: e.target.checked })} />} label="Set up plugged-in sensors by itself" />
    <Stack direction="row" gap={1} flexWrap="wrap"><Button variant="contained" disabled={busy} onClick={() => run(() => post('settings', { name: s.name, webhook: s.webhook, autoSetup: s.autoSetup }), 'Saved')}>Save</Button></Stack></Section>;
};
export const Backup: FC = () => {
  const { run } = useAction(); const { reloadLibrary } = useStore(); const [data, setData] = useState<any>(null);
  const save = async () => { const b = await get('backup'); const a = document.createElement('a'); a.href = URL.createObjectURL(new Blob([JSON.stringify(b, null, 1)], { type: 'application/json' })); a.download = `neurogrow-${new Date().toISOString().slice(0, 10)}.json`; a.click(); };
  return <Section title="Backup"><Typography variant="body2" color="text.secondary">Holds all areas, sensors, outputs, automations and templates. Passwords and history are not in it.</Typography>
    <Stack direction="row" gap={1}><Button variant="outlined" onClick={() => run(save)}>Download</Button><Button component="label">Restore<input hidden type="file" accept=".json,application/json" onChange={async e => { const f = e.target.files?.[0]; e.target.value = ''; if (f) run(async () => { let j; try { j = JSON.parse(await f.text()); } catch { throw new ApiError(400, 'This file is not a backup'); } setData(j); }); }} /></Button></Stack>
    <Confirm open={!!data} title="Restore this backup?" text={`It replaces the present setup with "${data?.name}". Outputs are off for a moment.`} yes="Restore" onClose={() => setData(null)} onYes={() => { const d = data; run(async () => { await post('backup', d); await reloadLibrary(); }, 'Restored'); }} /></Section>;
};
export const Password: FC = () => {
  const { run, busy } = useAction(); const [a, setA] = useState(''); const [b, setB] = useState('');
  return <Section title="Your password"><Text label="Current password" type="password" value={a} onChange={setA} autoComplete="current-password" /><Text label="New password" type="password" value={b} onChange={setB} autoComplete="new-password" help="At least 8 characters" /><Button disabled={busy || !a || b.length < 8} onClick={async () => { if (await run(() => post('password', { old: a, new: b }), 'Password changed')) { setA(''); setB(''); } }}>Change password</Button></Section>;
};
