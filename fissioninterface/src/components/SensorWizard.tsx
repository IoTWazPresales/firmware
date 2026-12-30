import React, { FC, useEffect, useState } from 'react';
import {
  Dialog,
  DialogTitle,
  DialogContent,
  DialogActions,
  Button,
  Stepper,
  Step,
  StepLabel,
  Box,
  Typography,
  TextField,
  Select,
  MenuItem,
  FormControl,
  InputLabel,
  RadioGroup,
  FormControlLabel,
  Radio,
  Alert,
  LinearProgress,
  Stack,
} from '@mui/material';
import { get, post } from '../lib/api';
import { useAction, useStore } from '../lib/store';
import { connText, duration, slug } from '../lib/format';
import { Conn, Driver, Found, Place, Scan } from '../lib/types';
import { isWireless } from './ConnFields';
import { TryBox } from './TryBox';

export interface WizardStart { interfaceType?: Interface }
type Interface = 'analog' | 'digital' | 'modbus' | 'i2c' | 'lorawan' | 'ble' | 'push';

interface SensorWizardProps {
  start: WizardStart;
  scan: Scan | null;
  onScan: () => void;
  onClose: () => void;
  onCreateDriver: (driver: Partial<Driver>) => void;
}

const JUMPERS: Record<string, [string, string, string]> = { X5: ['JP9', 'JP10', 'JP19'], X6: ['JP11', 'JP12', 'JP20'], X7: ['JP13', 'JP14', 'JP21'], X8: ['JP15', 'JP16', 'JP22'], X9: ['JP17', 'JP18', 'JP23'] };
const steps = ['Select Interface', 'Choose Port', 'Select Sensor', 'Test Reading', 'Confirm'];

const INTERFACES: { value: Interface; label: string; note: string; buses: string[] }[] = [
  { value: 'analog', label: 'Analog Port', note: 'For analog sensors (3.3 V, 0-10 V or 4-20 mA)', buses: ['analog'] },
  { value: 'digital', label: 'Digital Port', note: 'For digital sensors (on/off, pulse, 1-Wire, DHT)', buses: ['digital', 'pulse', 'onewire', 'dht'] },
  { value: 'modbus', label: 'RS-485 Bus', note: 'For Modbus sensors (multiple devices on one bus)', buses: ['modbus'] },
  { value: 'i2c', label: 'I²C Bus', note: 'For I²C sensors (multiple devices on one bus)', buses: ['i2c'] },
  { value: 'lorawan', label: 'Wireless, LoRaWAN', note: 'Long range and battery powered. This controller is the gateway', buses: ['lorawan'] },
  { value: 'ble', label: 'Wireless, Bluetooth', note: 'Small battery sensors in the same room', buses: ['ble'] },
  { value: 'push', label: 'Wireless, Wi-Fi', note: 'ESPHome, Tasmota, Shelly, your own device, or a switch at a relay board', buses: ['push'] },
];
const clean = (s: string) => s.replace(/[^0-9a-f]/gi, '').toLowerCase();

const SensorWizard: FC<SensorWizardProps> = ({ start, scan: lastScan, onScan, onClose, onCreateDriver }) => {
  const { state, drivers } = useStore();
  const { run, busy } = useAction();
  const [activeStep, setActiveStep] = useState(start.interfaceType ? 1 : 0);
  const [interfaceType, setInterfaceType] = useState<Interface | ''>(start.interfaceType ?? '');
  const [conn, setConn] = useState<Conn | null>(null);
  const [found, setFound] = useState<Found | null>(null);
  const [selectedSensor, setSelectedSensor] = useState<string>('');
  const [sensorName, setSensorName] = useState<string>('');
  const [area, setArea] = useState(state.areas.length === 1 ? state.areas[0].id : '');
  const [lora, setLora] = useState({ devEui: '', joinEui: '', appKey: '' });
  const [live, setLive] = useState<Scan | null>(null);
  const [pushKey, setPushKey] = useState('');
  const [done, setDone] = useState(false);

  const kind = INTERFACES.find((x) => x.value === interfaceType);
  const wireless = isWireless(interfaceType);
  const scan = live ?? lastScan;
  const driver = drivers.find((d) => d.id === selectedSensor);

  // Bluetooth and Wi-Fi devices show up while the wizard is open, so keep looking
  useEffect(() => {
    if (activeStep !== 1) return;
    let open = true;
    const look = () => get<Scan>('scan').then((s) => open && setLive(s)).catch(() => {});
    look();
    const timer = setInterval(look, 1500);
    return () => { open = false; clearInterval(timer); };
  }, [activeStep]);
  useEffect(() => { if (interfaceType === 'push') get('settings').then((s) => setPushKey(s.pushKey ?? '')).catch(() => {}); }, [interfaceType]);

  const pickInterface = (value: Interface) => {
    setInterfaceType(value);
    setConn(value === 'push' ? { dev: '' } : null);
    setFound(null);
    setSelectedSensor('');
  };
  const pickFound = (f: Found) => {
    setFound(f);
    setConn(f.conn);
    setSelectedSensor(f.drivers[0] ?? '');
  };
  const pickPort = (port: number) => {
    setFound(null);
    setConn({ port });
    setSelectedSensor('');
  };
  const pickSensor = (id: string) => {
    setSelectedSensor(id);
    const d = drivers.find((x) => x.id === id);
    // Without a scan result the usual address of this type is the best guess
    if (d && conn && !found && !wireless && d.addresses?.length) setConn({ port: conn.port, addr: d.addresses[0] });
  };

  const places: Place[] | undefined = interfaceType === 'i2c' ? state.board.i2cPlaces : interfaceType === 'modbus' ? state.board.modbusPlaces : state.board.portPlaces;
  const count = interfaceType === 'i2c' ? state.board.i2c : interfaceType === 'modbus' ? state.board.modbus : state.board.ports;
  const portName = (i: number) => (places?.[i]?.plug ? `${places[i].plug}, ${places[i].pin}` : `Port ${i + 1}`);
  const candidates = (scan?.found ?? []).filter((f) => kind?.buses.includes(f.bus));

  const handleNext = async () => {
    if (activeStep === 1 && interfaceType === 'lorawan') setConn({ dev: clean(lora.devEui) });
    if (activeStep === 1 && interfaceType === 'push') setConn({ dev: slug(conn?.dev ?? '') });
    if (activeStep === 2 && !sensorName) setSensorName(interfaceType === 'push' ? conn?.dev ?? '' : (driver?.name ?? '').slice(0, 34));
    if (activeStep < steps.length - 1) {
      setActiveStep((prev) => prev + 1);
      return;
    }
    const added = await run(async () => {
      if (interfaceType === 'lorawan') await post('wireless/devices', { devEui: conn!.dev, joinEui: clean(lora.joinEui) || '0000000000000000', appKey: clean(lora.appKey), name: sensorName.trim() });
      await post('sensors', { name: sensorName.trim(), driver: selectedSensor, conn, area });
    }, 'Sensor added successfully!');
    if (added) interfaceType === 'push' && !/^relay\d+-in\d$/i.test(conn?.dev ?? '') ? setDone(true) : onClose();
  };

  const canProceed = () => {
    switch (activeStep) {
      case 0:
        return interfaceType !== '';
      case 1:
        return interfaceType === 'lorawan' ? clean(lora.devEui).length === 16 && clean(lora.appKey).length === 32 : wireless ? !!conn?.dev : conn !== null;
      case 2:
        return selectedSensor !== '';
      case 4:
        return sensorName.trim() !== '';
      default:
        return true;
    }
  };

  const foundList = candidates.length > 0 && (
    <FormControl component="fieldset" sx={{ mt: 2, width: '100%' }}>
      <Typography variant="body2" color="text.secondary">Detected</Typography>
      <RadioGroup value={found ? candidates.findIndex((f) => f.bus === found.bus && JSON.stringify(f.conn) === JSON.stringify(found.conn)) : -1} onChange={(e) => pickFound(candidates[Number(e.target.value)])}>
        {candidates.map((f, i) => (
          <FormControlLabel
            key={i}
            value={i}
            control={<Radio />}
            label={
              <Box>
                <Typography variant="body1">{f.name || (f.drivers.length ? drivers.find((d) => d.id === f.drivers[0])?.name : 'Unknown sensor')}</Typography>
                <Typography variant="caption" color="text.secondary">
                  {wireless ? `${f.conn.dev}, seen ${duration(f.ageS)} ago${f.rssi ? `, ${f.rssi} dBm` : ''}` : f.bus === 'i2c' || f.bus === 'modbus' ? `${portName(f.conn.port ?? 0)}, ${connText(f.bus, f.conn).split(', ')[1]}` : portName(f.conn.port ?? 0)}
                </Typography>
              </Box>
            }
          />
        ))}
      </RadioGroup>
    </FormControl>
  );

  const renderPort = () => {
    if (interfaceType === 'lorawan') {
      const w = state.wireless.lorawan;
      return (
        <Stack gap={2} sx={{ mt: 2 }}>
          <Typography variant="body1">Enter the three codes of your sensor:</Typography>
          {!w.available && <Alert severity="warning">{w.note || 'The LoRaWAN radio is not ready on this board.'} You can enter the sensor now and it joins later.</Alert>}
          <TextField label="DevEUI" value={lora.devEui} onChange={(e) => setLora({ ...lora, devEui: e.target.value })} helperText="16 characters" />
          <TextField label="JoinEUI (AppEUI)" value={lora.joinEui} onChange={(e) => setLora({ ...lora, joinEui: e.target.value })} helperText="16 characters. Leave empty if the maker gives none" />
          <TextField label="AppKey" value={lora.appKey} onChange={(e) => setLora({ ...lora, appKey: e.target.value })} helperText="32 characters" />
          {w.unknown && !w.devices.some((d) => w.unknown === d.devEui) && (
            <Alert severity="info" action={<Button size="small" color="inherit" onClick={() => setLora({ ...lora, devEui: w.unknown!.slice(0, 16) })}>Use it</Button>}>A sensor nobody expected tried to join: {w.unknown}</Alert>
          )}
          <Alert severity="info">The codes are on the label, the box or in the maker's app. The sensor needs no internet account. Set it to the {w.region} region.</Alert>
        </Stack>
      );
    }
    if (interfaceType === 'ble') {
      const b = state.wireless.bluetooth;
      return (
        <Box sx={{ mt: 2 }}>
          <Typography variant="body1" gutterBottom>Select your sensor:</Typography>
          {!b.available && <Alert severity="warning" sx={{ mt: 2 }}>{b.note || 'Bluetooth is off on this board.'}</Alert>}
          {foundList}
          {b.available && <Box sx={{ mt: 2 }}><LinearProgress /><Typography variant="caption" color="text.secondary">Listening. Wake the sensor up or take out its battery strip. Most send every few seconds, some once a minute.</Typography></Box>}
        </Box>
      );
    }
    if (interfaceType === 'push') {
      return (
        <Stack gap={2} sx={{ mt: 2 }}>
          <Typography variant="body1">Give the device a name:</Typography>
          <TextField label="Device Name" value={conn?.dev ?? ''} onChange={(e) => { setFound(null); setConn({ dev: e.target.value }); }} placeholder="veg_tent_1" helperText="The device sends its readings under this name. The last step shows the address to send them to." />
          {state.nodes.some((n) => n.kind === 'board') && <Typography variant="body2" color="text.secondary">A switch at the input of a relay board appears here while it is closed, so close it once.</Typography>}
          {foundList}
        </Stack>
      );
    }
    return (
      <Box sx={{ mt: 2 }}>
        <Typography variant="body1" gutterBottom>
          Select the port where your sensor is connected:
        </Typography>
        {foundList}
        <FormControl fullWidth sx={{ mt: 2 }}>
          <InputLabel>Port</InputLabel>
          <Select value={conn && !found ? String(conn.port) : ''} onChange={(e) => pickPort(Number(e.target.value))} label="Port">
            {Array.from({ length: count }, (_, i) => (
              <MenuItem key={i} value={String(i)}>
                {portName(i)}
              </MenuItem>
            ))}
          </Select>
        </FormControl>
        {scan?.running ? (
          <Box sx={{ mt: 2 }}><LinearProgress /><Typography variant="caption" color="text.secondary">Scanning… {scan.note}</Typography></Box>
        ) : (
          <Alert severity="info" sx={{ mt: 2 }} action={<Button size="small" color="inherit" onClick={onScan}>Scan Now</Button>}>
            {interfaceType === 'analog' || interfaceType === 'digital' ? 'Probes and switches cannot introduce themselves, so pick the port yourself.' : candidates.length ? 'Not the right one? Plug it in and scan again.' : 'Nothing new was detected. Sensors that are fully recognised are set up by themselves.'}
          </Alert>
        )}
      </Box>
    );
  };

  const options = drivers.filter((d) => kind?.buses.includes(d.bus));
  const likely = found?.drivers ?? [];
  const placeText = conn ? (wireless ? conn.dev : `${portName(conn.port ?? 0)}${conn.addr ? `, ${connText(interfaceType, conn).split(', ')[1]}` : ''}`) : '';

  // The sensor connectors of the board have jumpers for the signal, the sensor supply and a pull-up
  const jp = (state.board.inputModes && places === state.board.portPlaces && conn && JUMPERS[places?.[conn.port ?? 0]?.plug ?? '']) || null;
  const jumpers = jp && driver && !wireless
    ? `Set the jumpers of ${places![conn!.port ?? 0].plug}: signal ${jp[0]} on ${driver.input === '0-10v' ? '3-4 (0-10 V)' : driver.input === '4-20ma' ? '1-2 and 5-6 (4-20 mA)' : '1-2 (3.3 V)'}, sensor power ${jp[1]} on the voltage printed on your sensor, pull-up ${jp[2]} ${['onewire', 'dht'].includes(driver.bus) ? 'fitted' : 'open'}.`
    : '';

  const renderStepContent = () => {
    switch (activeStep) {
      case 0:
        return (
          <Box sx={{ mt: 2 }}>
            <Typography variant="body1" gutterBottom>
              How is your sensor connected?
            </Typography>
            <FormControl component="fieldset" sx={{ mt: 2, width: '100%' }}>
              <RadioGroup value={interfaceType} onChange={(e) => pickInterface(e.target.value as Interface)}>
                {INTERFACES.map((x) => (
                  <FormControlLabel
                    key={x.value}
                    value={x.value}
                    control={<Radio />}
                    label={
                      <Box>
                        <Typography variant="body1">{x.label}</Typography>
                        <Typography variant="caption" color="text.secondary">
                          {x.note}
                        </Typography>
                      </Box>
                    }
                  />
                ))}
              </RadioGroup>
            </FormControl>
          </Box>
        );

      case 1:
        return renderPort();

      case 2:
        return (
          <Box sx={{ mt: 2 }}>
            <Typography variant="body1" gutterBottom>
              What type of sensor is this?
            </Typography>
            <FormControl fullWidth sx={{ mt: 2 }}>
              <InputLabel>Sensor Type</InputLabel>
              <Select value={selectedSensor} onChange={(e) => pickSensor(e.target.value)} label="Sensor Type">
                {[...options.filter((d) => likely.includes(d.id)), ...options.filter((d) => !likely.includes(d.id))].map((d) => (
                  <MenuItem key={d.id} value={d.id}>
                    {d.name}{likely.includes(d.id) ? ' (matches what was detected)' : ''}
                  </MenuItem>
                ))}
              </Select>
            </FormControl>
            <Alert
              severity="info"
              sx={{ mt: 2 }}
              action={<Button size="small" color="inherit" onClick={() => onCreateDriver({ name: found?.name ?? '', bus: found?.bus ?? kind!.buses[0], values: [], ...(interfaceType === 'push' ? { format: 'json' } : {}), ...(found?.conn.addr ? { addresses: [found.conn.addr] } : {}), ...(found?.conn.baud ? { baud: found.conn.baud } : {}), ...(conn ? { _conn: conn, _payload: found?.payload } : {}) } as any)}>Create Driver</Button>}
            >
              Not in the list? Describe it once from its datasheet and it works like the others, without new firmware.
            </Alert>
          </Box>
        );

      case 3:
        return (
          <Box sx={{ mt: 2 }}>
            <Typography variant="body1" gutterBottom>
              {wireless ? 'Check a message of the sensor (optional):' : 'Test it, so you know the plug and the type are right:'}
            </Typography>
            {jumpers && <Alert severity="info" sx={{ mb: 2 }}>{jumpers}</Alert>}
            <TryBox key={selectedSensor} driver={selectedSensor} info={driver!} conn={conn!} onConn={wireless ? undefined : setConn} payload={found?.payload} />
          </Box>
        );

      case 4:
        return (
          <Box sx={{ mt: 2 }}>
            <Typography variant="h6" gutterBottom>
              Review Your Configuration
            </Typography>
            <Box sx={{ mt: 2, p: 2, bgcolor: 'background.paper', borderRadius: 1 }}>
              <Typography variant="body2" color="text.secondary">Interface</Typography>
              <Typography variant="body1" sx={{ mb: 2 }}>
                {kind?.label}
              </Typography>

              <Typography variant="body2" color="text.secondary">{wireless ? 'Device' : 'Port'}</Typography>
              <Typography variant="body1" sx={{ mb: 2, wordBreak: 'break-all' }}>
                {placeText}
              </Typography>

              <Typography variant="body2" color="text.secondary">Sensor Type</Typography>
              <Typography variant="body1">
                {driver?.name}
              </Typography>
            </Box>
            <TextField fullWidth label="Sensor Name" value={sensorName} onChange={(e) => setSensorName(e.target.value)} sx={{ mt: 2 }} placeholder="e.g., Custom Soil Sensor" />
            <FormControl fullWidth sx={{ mt: 2 }}>
              <InputLabel shrink>Grow Area</InputLabel>
              <Select value={area} onChange={(e) => setArea(e.target.value)} label="Grow Area" displayEmpty notched>
                <MenuItem value="">Decide later</MenuItem>
                {state.areas.map((a) => <MenuItem key={a.id} value={a.id}>{a.name}</MenuItem>)}
              </Select>
            </FormControl>
          </Box>
        );

      default:
        return null;
    }
  };

  if (done) {
    return (
      <Dialog open onClose={onClose} maxWidth="sm" fullWidth>
        <DialogTitle>Point the Device Here</DialogTitle>
        <DialogContent>
          <Typography gutterBottom>Let the device send its readings as JSON with an HTTP POST to:</Typography>
          <Typography sx={{ fontFamily: 'monospace', wordBreak: 'break-all', p: 2, bgcolor: 'background.paper', borderRadius: 1 }}>
            {`http://${state.system?.wifi?.ip || 'neurogrow.local'}/api/v1/push/${conn?.dev}?key=${pushKey}`}
          </Typography>
          <Alert severity="info" sx={{ mt: 2 }}>ESPHome, Tasmota and Shelly can all do this. The sensor shows as waiting until the first message arrives.</Alert>
        </DialogContent>
        <DialogActions><Button variant="contained" onClick={onClose}>Close</Button></DialogActions>
      </Dialog>
    );
  }

  return (
    <Dialog open onClose={onClose} maxWidth="sm" fullWidth>
      <DialogTitle>Add New Sensor</DialogTitle>
      <DialogContent>
        <Stepper activeStep={activeStep} alternativeLabel sx={{ mt: 2, mb: 4 }}>
          {steps.map((label) => (
            <Step key={label}>
              <StepLabel>{label}</StepLabel>
            </Step>
          ))}
        </Stepper>
        {renderStepContent()}
      </DialogContent>
      <DialogActions>
        <Button onClick={onClose}>Cancel</Button>
        <Button onClick={() => setActiveStep((prev) => prev - 1)} disabled={activeStep === 0}>
          Back
        </Button>
        <Button onClick={handleNext} variant="contained" disabled={busy || !canProceed()}>
          {activeStep === steps.length - 1 ? 'Add Sensor' : 'Next'}
        </Button>
      </DialogActions>
    </Dialog>
  );
};

export default SensorWizard;
