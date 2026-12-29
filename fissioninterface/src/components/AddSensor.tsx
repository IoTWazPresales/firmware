import React, { FC, useEffect, useMemo, useState } from 'react';
import { Box, Button, LinearProgress, Stack, Typography } from '@mui/material';
import { Conn, Driver, Found, Scan } from '../lib/types';
import { get, post } from '../lib/api';
import { useAction, useStore } from '../lib/store';
import { BUS, connText, duration, slug } from '../lib/format';
import { Choice, Note, Panel, Pick, Row, Sheet, Text } from './ui';
import { ConnFields, isWireless } from './ConnFields';
import { TryBox } from './TryBox';

type Step = 'how' | 'search' | 'list' | 'setup' | 'lorawan' | 'ble' | 'push';
export const AddSensor: FC<{ onClose: () => void; onNewType: (d?: Driver) => void }> = ({ onClose, onNewType }) => {
  const { state, drivers } = useStore();
  const { run, busy } = useAction();
  const [step, setStep] = useState<Step>('how');
  const [scan, setScan] = useState<Scan | null>(null);
  const [find, setFind] = useState('');
  const [driver, setDriver] = useState<Driver | null>(null);
  const [conn, setConn] = useState<Conn>({ port: 0 });
  const [name, setName] = useState('');
  const [area, setArea] = useState(state.areas.length === 1 ? state.areas[0].id : '');
  const [choice, setChoice] = useState<Record<number, string>>({});
  const [lora, setLora] = useState({ devEui: '', joinEui: '', appKey: '' });
  const [payload, setPayload] = useState<string>();
  const [wifi, setWifi] = useState<any>(null);
  const [done, setDone] = useState(false);
  const watching = ['search', 'ble', 'push', 'lorawan'].includes(step);
  useEffect(() => { if (!watching) return; let live = true; const f = () => get<Scan>('scan').then(s => live && setScan(s)).catch(() => {}); f(); const t = setInterval(f, 1500); return () => { live = false; clearInterval(t); }; }, [watching]);
  useEffect(() => { if (step === 'push') get('settings').then(s => setWifi(s)).catch(() => setWifi({})); }, [step]);
  const start = async () => { setStep('search'); await run(() => post('scan')); setScan(await get('scan')); };
  const areaPick = <Pick label="Grow area" value={area || 'none'} onChange={v => setArea(v === 'none' ? '' : v)} options={[...state.areas.map(a => ({ value: a.id, label: a.name })), { value: 'none', label: 'Decide later' }]} />;
  const setup = (d: Driver, c: Conn, p?: string) => { setDriver(d); setConn(d.bus === 'modbus' && !c.addr ? { ...c, addr: d.addresses?.[0] ?? 1 } : c); setPayload(p); setName(d.name.length > 34 ? d.name.slice(0, 34) : d.name); setStep('setup'); };
  const found = (scan?.found ?? []).map((f, i) => ({ f, i })).filter(({ f }) => step === 'ble' ? f.bus === 'ble' : step === 'push' ? f.bus === 'push' : step === 'lorawan' ? f.bus === 'lorawan' : !isWireless(f.bus));
  const byBus = (b: string) => drivers.filter(d => d.bus === b);
  const newType = (f: Found) => onNewType({ id: '', name: f.name || '', bus: f.bus, values: [], addresses: f.conn.addr ? [f.conn.addr] : undefined, baud: f.conn.baud, _conn: f.conn, _payload: f.payload } as any);
  const list = useMemo(() => drivers.filter(d => (d.name + ' ' + (d.maker || '') + ' ' + BUS[d.bus]).toLowerCase().includes(find.toLowerCase())), [drivers, find]);

  const foundList = <Stack gap={1.5}>{found.map(({ f, i }) => { const opts = f.drivers.length ? f.drivers : isWireless(f.bus) ? byBus(f.bus).map(d => d.id) : []; const id = choice[i] || (f.drivers.length ? f.drivers[0] : ''); const d = drivers.find(x => x.id === id); return (
    <Panel key={i}><Stack gap={1.5}><div><Typography sx={{ fontWeight: 600 }} color="text.primary">{f.drivers.length === 1 && d ? d.name : f.name || (f.drivers.length ? 'One of these types' : 'Unknown sensor')}</Typography><Typography variant="body2" color="text.secondary">{connText(f.bus, f.conn)}{f.rssi ? `, signal ${f.rssi} dBm` : ''}{isWireless(f.bus) ? `, seen ${duration(f.ageS)} ago` : ''}</Typography></div>
      {(opts.length > 1 || (!f.drivers.length && opts.length > 0)) && <Pick label="Sensor type" value={id} onChange={v => setChoice({ ...choice, [i]: v })} options={opts.map(o => ({ value: o, label: drivers.find(x => x.id === o)?.name ?? o }))} />}
      <Stack direction="row" gap={1}>{d && <Button variant="contained" size="small" onClick={() => setup(d, f.conn, f.payload)}>Continue</Button>}{!f.drivers.length && <Button size="small" variant={opts.length ? 'text' : 'contained'} onClick={() => newType(f)}>Describe this sensor</Button>}</Stack></Stack></Panel>); })}</Stack>;

  const save = async () => {
    const ok = await run(async () => {
      if (driver!.bus === 'lorawan' && lora.appKey) await post('wireless/devices', { ...lora, devEui: conn.dev, name });
      await post('sensors', { name: name.trim(), driver: driver!.id, conn, area });
    }, 'Sensor added');
    if (ok) driver!.bus === 'push' ? setDone(true) : onClose();
  };
  const back = <Button sx={{ mr: 'auto' }} onClick={() => setStep(step === 'setup' && driver && !isWireless(driver.bus) ? 'list' : 'how')}>Back</Button>;
  const close = <Button onClick={onClose}>Close</Button>;
  const url = `http://${state.system?.wifi?.ip || 'neurogrow.local'}/api/v1/push/${conn.dev || 'my_sensor'}?key=${wifi?.pushKey ?? 'KEY'}`;

  if (done) return <Sheet open title="Now point the device here" onClose={onClose} actions={close}><Typography>Let the device send its readings as JSON with an HTTP POST to:</Typography><Panel><Typography sx={{ fontFamily: 'ui-monospace, monospace', fontSize: 13, wordBreak: 'break-all' }}>{url}</Typography></Panel><Typography variant="body2" color="text.secondary">ESPHome, Tasmota and Shelly can all do this. The sensor shows as waiting until the first message arrives.</Typography></Sheet>;
  if (step === 'how') return <Sheet open title="Add a sensor" onClose={onClose} actions={<Button onClick={onClose}>Cancel</Button>}>
    <Choice title="It is plugged in, find it" text="Searches the I2C, RS-485 and sensor ports and recognises what it can." onClick={start} />
    <Choice title="Pick the type myself" text="For analog probes and switches, which cannot introduce themselves." onClick={() => setStep('list')} />
    <Choice title="LoRaWAN" text="Long range, battery powered, up to kilometres away." onClick={() => setStep('lorawan')} />
    <Choice title="Bluetooth" text="Small battery sensors in the same room." onClick={() => setStep('ble')} />
    <Choice title="Wi-Fi" text="ESPHome, Tasmota, Shelly or your own device." onClick={() => { setStep('push'); setConn({ dev: '' }); }} />
  </Sheet>;
  if (step === 'search') return <Sheet open title="Searching the ports" onClose={onClose} actions={<>{back}<Button onClick={start} disabled={busy || scan?.running}>Search again</Button>{close}</>}>
    {!scan || scan.running ? <Box><LinearProgress /><Typography variant="body2" color="text.secondary" sx={{ mt: 1 }}>{scan?.note || 'Starting'}</Typography></Box> : !found.length ? <Note>Nothing new was found. Sensors that are fully recognised are set up by themselves and already in your list. Check the plug and power, or pick the type yourself.</Note> : null}
    {foundList}<Button onClick={() => setStep('list')} sx={{ alignSelf: 'flex-start' }}>Pick the type myself</Button>
  </Sheet>;
  if (step === 'list') return <Sheet open title="Which sensor is it?" onClose={onClose} actions={<>{back}<Button onClick={() => onNewType()}>Mine is not here</Button></>}>
    <Text label="Search by name or maker" value={find} onChange={setFind} />
    {list.filter(d => !isWireless(d.bus)).map(d => <Choice key={d.id} title={d.name} text={`${d.maker ? d.maker + ', ' : ''}${BUS[d.bus]}`} onClick={() => setup(d, { port: 0, addr: d.addresses?.[0] })} />)}
    {!list.length && <Note>No match. Choose "Mine is not here" to describe it once, no new firmware needed.</Note>}
  </Sheet>;
  if (step === 'lorawan') { const w = state.wireless.lorawan; const eui = lora.devEui.replace(/[^0-9a-f]/gi, '').toLowerCase(), key = lora.appKey.replace(/[^0-9a-f]/gi, ''), join = lora.joinEui.replace(/[^0-9a-f]/gi, ''); return <Sheet open title="LoRaWAN sensor" onClose={onClose} actions={<>{back}<Button variant="contained" disabled={eui.length !== 16 || key.length !== 32 || !driver} onClick={() => { setLora({ devEui: eui, joinEui: join || '0000000000000000', appKey: key }); setup(driver!, { dev: eui }); }}>Continue</Button></>}>
    {!w.available && <Note severity="warning">{w.note || 'The LoRaWAN radio is not ready on this board.'} You can enter the sensor now and it joins later.</Note>}
    <Typography variant="body2" color="text.secondary">The three codes are on the label, the box or the maker's app. This controller is the gateway, so the sensor needs no internet account. Choose the {w.region} region in the sensor.</Typography>
    <Text label="DevEUI" value={lora.devEui} onChange={devEui => setLora({ ...lora, devEui })} mono help="16 characters" /><Text label="JoinEUI (AppEUI)" value={lora.joinEui} onChange={joinEui => setLora({ ...lora, joinEui })} mono help="16 characters. Leave empty if the maker gives none" /><Text label="AppKey" value={lora.appKey} onChange={appKey => setLora({ ...lora, appKey })} mono help="32 characters" />
    {w.unknown && !state.wireless.lorawan.devices.some(d => w.unknown === d.devEui) && <Note>A sensor nobody expected tried to join: {w.unknown}. <Button size="small" onClick={() => setLora({ ...lora, devEui: w.unknown!.slice(0, 16) })}>Use this one</Button></Note>}
    <Pick label="Sensor type" value={driver?.bus === 'lorawan' ? driver.id : ''} onChange={v => setDriver(drivers.find(d => d.id === v)!)} options={byBus('lorawan').map(d => ({ value: d.id, label: d.name, note: d.maker }))} /><Button sx={{ alignSelf: 'flex-start' }} onClick={() => onNewType({ id: '', name: '', bus: 'lorawan', values: [] })}>My sensor type is not here</Button></Sheet>; }
  if (step === 'ble') { const b = state.wireless.bluetooth; return <Sheet open title="Bluetooth sensors nearby" onClose={onClose} actions={<>{back}{close}</>}>
    {!b.available && <Note severity="warning">{b.note || 'Bluetooth is off on this board.'}</Note>}{!found.length && <Box><LinearProgress /><Typography variant="body2" color="text.secondary" sx={{ mt: 1 }}>Listening. Wake the sensor up or take out its battery strip. Most send every few seconds, some once a minute.</Typography></Box>}{foundList}</Sheet>; }
  if (step === 'push') return <Sheet open title="Wi-Fi sensor" onClose={onClose} actions={<>{back}<Button variant="contained" disabled={!conn.dev || !driver} onClick={() => { const dev = slug(conn.dev!); setup(driver!, { dev }); setName(conn.dev!); }}>Continue</Button></>}>
    {found.length > 0 && <><Typography>These devices already send to this controller:</Typography>{foundList}</>}
    <Text label="Give the device a name" value={conn.dev ?? ''} onChange={dev => setConn({ dev })} placeholder="veg_tent_1" /><Pick label="What it sends" value={driver?.bus === 'push' ? driver.id : ''} onChange={v => setDriver(drivers.find(d => d.id === v)!)} options={byBus('push').map(d => ({ value: d.id, label: d.name }))} /><Button sx={{ alignSelf: 'flex-start' }} onClick={() => onNewType({ id: '', name: '', bus: 'push', format: 'json', values: [] })}>It sends something else</Button></Sheet>;
  return <Sheet open title={driver!.name} onClose={onClose} actions={<>{back}<Button variant="contained" disabled={busy || !name.trim()} onClick={save}>Add sensor</Button></>}>
    {!isWireless(driver!.bus) && <><Typography variant="body2" color="text.secondary">Test it first, so you know the plug and the type are right.</Typography><TryBox driver={driver!.id} info={driver!} conn={conn} onConn={setConn} /></>}
    {payload && isWireless(driver!.bus) && <TryBox driver={driver!.id} info={driver!} conn={conn} payload={payload} />}
    {isWireless(driver!.bus) && <ConnFields driver={driver!} conn={conn} onChange={setConn} />}
    <Row><Text label="Name" value={name} onChange={setName} />{areaPick}</Row>
  </Sheet>;
};
