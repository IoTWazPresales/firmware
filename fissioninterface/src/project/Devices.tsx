// src/components/Devices.tsx

import React, { FC, ReactNode, useCallback, useEffect, useState } from 'react';
import '../App.css';
import { useSnackbar } from 'notistack';
import {
  Table, TableBody, TableCell, TableContainer,
  TableHead, TableRow, Paper, Select, MenuItem,
  Button, Box, Typography, Chip, Tooltip, Dialog,
  DialogTitle, DialogContent, DialogActions, DialogContentText,
  TextField, InputAdornment,
} from '@mui/material';
import SearchIcon from '@mui/icons-material/Search';
import AddIcon from '@mui/icons-material/Add';
import SensorWizard, { WizardStart } from '../components/SensorWizard';
import { DriverEditor } from '../components/DriverEditor';
import { SensorSettings, STATUS } from '../components/SensorSettings';
import { isWireless } from '../components/ConnFields';
import { del, get, post } from '../lib/api';
import { useAction, useStore } from '../lib/store';
import { BUS, qValue } from '../lib/format';
import { Conn, Driver, Found, Place, Scan, Sensor } from '../lib/types';

const PIN_BUSES = ['analog', 'digital', 'pulse', 'onewire', 'dht'];
const hex = (a?: number) => '0x' + (a ?? 0).toString(16).toUpperCase();

interface Port { key: string; label: string; pin: string; buses: string[]; port: number }
interface Row { key: string; port: Port; sensor?: Sensor; found?: Found }

const Devices: FC = () => {
  const { enqueueSnackbar } = useSnackbar();
  const { state, drivers, role, reloadLibrary } = useStore();
  const { run, busy } = useAction();
  const [scan, setScan] = useState<Scan | null>(null);
  // Sensor types picked in the table and not saved yet, by row
  const [assignments, setAssignments] = useState<Record<string, string>>({});
  const [resetConfirmOpen, setResetConfirmOpen] = useState(false);
  const [searchFilter, setSearchFilter] = useState<string>('');
  const [wizard, setWizard] = useState<WizardStart | null>(null);
  const [editor, setEditor] = useState<Partial<Driver> | null>(null);
  const [settings, setSettings] = useState<Sensor | null>(null);
  const can = role !== 'viewer';
  const scanning = !!scan?.running;
  const loading = busy || scanning;

  const doScan = useCallback(async () => {
    try {
      setScan(await get<Scan>('scan'));
    } catch {
      /* the bar at the top says that the controller does not answer */
    }
  }, []);

  // on mount & every 10s read the last scan, more often while one is running
  useEffect(() => {
    doScan();
    const iv = setInterval(doScan, scanning ? 1000 : 10000);
    return () => clearInterval(iv);
  }, [doScan, scanning]);

  const handleTrigger = async () => {
    if (await run(() => post('scan'))) setScan((old) => ({ ...(old ?? { note: '', finished: 0, i2c: 0, modbus: 0, ports: 0, found: [] }), running: true }));
  };

  const ports = (count: number, places: Place[] | undefined, buses: string[], name: string): Port[] =>
    Array.from({ length: count }, (_, i) => ({ key: `${buses[0]}${i}`, label: places?.[i]?.plug || `${name} ${i + 1}`, pin: places?.[i]?.pin || '--', buses, port: i }));
  const { board } = state;
  const sections = [
    { title: '', ports: ports(board.ports, board.portPlaces, PIN_BUSES, 'Sensor port') },
    { title: 'RS-485 Bus Connections', ports: ports(board.modbus, board.modbusPlaces, ['modbus'], 'RS-485 bus') },
    { title: 'I²C Bus Connections', ports: ports(board.i2c, board.i2cPlaces, ['i2c'], 'I²C port') },
  ];

  // One line for every sensor on a port, one for everything found there without a type, or one empty line
  const rowsOf = (port: Port): Row[] => {
    const on = (bus: string, conn: Conn) => port.buses.includes(bus) && (conn.port ?? 0) === port.port;
    const sensors = state.sensors.filter((s) => on(s.bus, s.conn));
    const found = (scan?.found ?? []).filter((f) => on(f.bus, f.conn) && !sensors.some((s) => s.bus === f.bus && (PIN_BUSES.includes(f.bus) ? (s.conn.rom ?? '') === (f.conn.rom ?? '') : s.conn.addr === f.conn.addr)));
    const rows: Row[] = [
      ...sensors.map((sensor) => ({ key: 's:' + sensor.id, port, sensor })),
      ...found.map((f) => ({ key: `f:${f.bus}:${port.port}:${f.conn.addr ?? ''}:${f.conn.rom ?? ''}`, port, found: f })),
    ];
    return rows.length ? rows : [{ key: 'e:' + port.key, port }];
  };
  const typeOf = (row: Row) => assignments[row.key] ?? row.sensor?.driver ?? '';
  const matches = (row: Row) => {
    const filter = searchFilter.toLowerCase();
    return !filter || [row.port.label, row.port.pin, row.sensor?.name, row.sensor?.driverName, row.found?.name, drivers.find((d) => d.id === typeOf(row))?.name].some((x) => x?.toLowerCase().includes(filter));
  };
  const allRows = sections.flatMap((s) => s.ports.flatMap(rowsOf));
  const changed = allRows.filter((row) => assignments[row.key] !== undefined && assignments[row.key] !== (row.sensor?.driver ?? ''));

  const handleChange = (key: string, type: string) =>
    setAssignments((prev) => ({ ...prev, [key]: type }));

  // save all assignments
  const handleSaveAll = async () => {
    const left = { ...assignments };
    await run(async () => {
      for (const row of changed) {
        const type = assignments[row.key];
        const driver = drivers.find((d) => d.id === type);
        if (row.sensor) await del('sensors/' + row.sensor.id);
        if (driver) {
          const conn: Conn = row.found?.conn ?? { port: row.port.port, ...(row.sensor?.bus === driver.bus ? row.sensor.conn : driver.addresses?.length ? { addr: driver.addresses[0] } : {}) };
          await post('sensors', { name: driver.name.slice(0, 34), driver: type, conn, area: row.sensor?.area ?? (state.areas.length === 1 ? state.areas[0].id : '') });
        }
        delete left[row.key];
      }
    }, 'All assignments saved!');
    setAssignments(left);
    doScan();
  };

  // reset config
  const handleReset = async () => {
    setResetConfirmOpen(false);
    setAssignments({});
    await run(async () => {
      for (const s of state.sensors.filter((x) => !isWireless(x.bus))) await del('sensors/' + s.id);
    }, 'Configuration reset!');
    doScan();
  };

  const handlePackageUpload = async (event: React.ChangeEvent<HTMLInputElement>) => {
    const file = event.target.files?.[0];
    event.target.value = '';
    if (!file) return;
    let driver: any;
    try {
      driver = JSON.parse(await file.text());
    } catch {
      enqueueSnackbar('Upload failed: this file is not JSON', { variant: 'error' });
      return;
    }
    await run(async () => {
      for (const d of Array.isArray(driver) ? driver : [driver]) await post('drivers', d);
      await reloadLibrary();
    }, 'Driver package uploaded');
  };

  const reading = (s: Sensor) => s.values.filter((v) => v.value !== null).slice(0, 4).map((v) => `${v.label} ${qValue(v.quantity, v.value)} ${v.unit}`.trim()).join(', ');
  const statusChip = (s: Sensor): ReactNode => (
    <Tooltip title={s.error ?? ''}>
      <Chip
        label={STATUS[s.status]}
        color={s.status === 'ok' ? 'success' : s.status === 'unsteady' ? 'warning' : s.status === 'lost' || s.status === 'error' ? 'error' : 'default'}
        size="small"
        variant={s.status === 'ok' ? 'filled' : 'outlined'}
      />
    </Tooltip>
  );
  const sectionRow = (title: string) => (
    <TableRow key={title}>
      <TableCell
        colSpan={4}
        sx={{
          backgroundColor: 'primary.dark',
          color: 'primary.contrastText',
          fontWeight: 'bold',
          py: 1.5,
          fontSize: '0.95rem',
          letterSpacing: 0.5,
        }}
      >
        {title}
      </TableCell>
    </TableRow>
  );
  const under = (s: Sensor) => (
    <Box display="flex" alignItems="center" justifyContent="space-between" gap={1}>
      <Typography variant="caption" color="text.secondary">
        {s.name}{s.area ? ` in ${state.areas.find((a) => a.id === s.area)?.name}` : ', no grow area yet'}
      </Typography>
      {can && <Button size="small" onClick={() => setSettings(s)}>Settings</Button>}
    </Box>
  );

  const renderRow = (row: Row, first: boolean) => {
    const { port, sensor, found } = row;
    const pinPort = port.buses.length > 1;
    // A probe or switch cannot introduce itself, so its type can always be picked. The buses can tell what is there.
    const open = pinPort || !!sensor || !!found;
    const options = drivers.filter((d) => port.buses.includes(d.bus) && (!found || pinPort || !found.drivers.length || found.drivers.includes(d.id)));
    const type = typeOf(row);
    return (
      <TableRow
        key={row.key}
        sx={{
          opacity: open ? 1 : 0.5,
          '&:hover': { backgroundColor: 'action.hover' },
          transition: 'background-color 0.2s',
        }}
      >
        <TableCell sx={{ fontWeight: 500, whiteSpace: 'nowrap', borderLeft: 3, borderLeftColor: changed.includes(row) ? 'warning.main' : 'transparent' }}>{first ? port.label : ''}</TableCell>
        <TableCell sx={{ fontFamily: 'monospace', color: 'text.secondary' }}>
          {first && port.pin}
          {port.buses[0] === 'i2c' && (sensor || found) && <div>{hex((sensor ?? found)!.conn.addr)}</div>}
          {port.buses[0] === 'modbus' && (sensor || found) && <div>address {(sensor ?? found)!.conn.addr}</div>}
        </TableCell>
        <TableCell>
          {sensor ? statusChip(sensor) : (
            <Chip
              label={found ? 'Detected' : 'Not Detected'}
              color={found ? 'success' : 'default'}
              size="small"
              variant={found ? 'filled' : 'outlined'}
            />
          )}
          <Typography variant="caption" component="div" color="text.secondary" sx={{ mt: 0.5 }}>
            {sensor ? reading(sensor) || (sensor.status !== 'ok' ? sensor.error : '') : found ? found.name || (found.drivers.length ? '' : 'Unknown sensor') : ''}
          </Typography>
        </TableCell>
        <TableCell>
          <Select
            value={options.some((d) => d.id === type) ? type : ''}
            onChange={(e) => handleChange(row.key, e.target.value)}
            disabled={!open || !can || loading}
            displayEmpty
            fullWidth
            size="small"
            inputProps={{ 'aria-label': `Sensor type on ${port.label}` }}
          >
            <MenuItem value="">None</MenuItem>
            {options.map((d) => (
              <MenuItem key={d.id} value={d.id}>
                {d.name}{pinPort && !d.name.endsWith(')') ? ` (${BUS[d.bus].replace(' on a sensor port', '').replace(' sensor port', '')})` : ''}
              </MenuItem>
            ))}
          </Select>
          {sensor && under(sensor)}
          {found && !found.drivers.length && can && (
            <Button size="small" onClick={() => setEditor({ name: found.name, bus: found.bus, values: [], addresses: found.conn.addr ? [found.conn.addr] : undefined, baud: found.conn.baud, _conn: found.conn } as any)}>
              Create a driver for it
            </Button>
          )}
        </TableCell>
      </TableRow>
    );
  };

  const wireless = state.sensors.filter((s) => isWireless(s.bus) && (!searchFilter || (s.name + s.driverName + s.conn.dev + BUS[s.bus]).toLowerCase().includes(searchFilter.toLowerCase())));
  const own = drivers.filter((d) => !d.builtin);

  return (
    <>
        <Box sx={{ m:2, overflowX:'auto' }}>
        <Box sx={{ display:'flex', justifyContent:'space-between', mb:2, gap:1, flexWrap: 'wrap', alignItems: 'center' }}>
          <TextField
            size="small"
            placeholder="Search ports or sensors..."
            value={searchFilter}
            onChange={(e) => setSearchFilter(e.target.value)}
            InputProps={{
              startAdornment: (
                <InputAdornment position="start">
                  <SearchIcon />
                </InputAdornment>
              ),
            }}
            sx={{ minWidth: 250, flexGrow: { xs: 1, sm: 0 } }}
          />
          <Box sx={{ display:'flex', gap:1, flexWrap: 'wrap' }}>
            <Tooltip title="Add a new sensor using the setup wizard">
              <Button variant="contained" color="primary" onClick={() => setWizard({})} disabled={!can} startIcon={<AddIcon />}>
                Add Sensor
              </Button>
            </Tooltip>
            <Tooltip title="Scan for connected sensors on all ports">
              <Button variant="outlined" onClick={handleTrigger} disabled={loading || !can}>
                Scan Now
              </Button>
            </Tooltip>
            <Tooltip title="Save all sensor assignments to device">
              <Button variant="contained" onClick={handleSaveAll} disabled={loading || !changed.length}>
                Save All{changed.length ? ` (${changed.length})` : ''}
              </Button>
            </Tooltip>
            <Tooltip title="Reset all sensor assignments">
              <Button variant="outlined" color="error" onClick={() => setResetConfirmOpen(true)} disabled={loading || !can}>
                Reset
              </Button>
            </Tooltip>
          </Box>
        </Box>

        <TableContainer 
          component={Paper} 
          sx={{ 
            boxShadow: 3,
            overflowX: 'auto',
            maxWidth: '100%',
          }}
        >
          <Table sx={{ minWidth: 650 }}>
            <TableHead>
              <TableRow>
                <TableCell>Connection Port</TableCell>
                <TableCell>GPIO Pin</TableCell>
                <TableCell>Device Detected</TableCell>
                <TableCell>Sensor Type</TableCell>
              </TableRow>
            </TableHead>
            <TableBody>
              {sections.map((section) => {
                const rows = section.ports.flatMap((port) => rowsOf(port).filter(matches).map((row, i) => renderRow(row, i === 0)));
                return rows.length ? [section.title && sectionRow(section.title), ...rows] : null;
              })}
              {(wireless.length > 0 || !searchFilter) && sectionRow('Wireless Sensors')}
              {!state.sensors.some((s) => isWireless(s.bus)) && !searchFilter && (
                <TableRow>
                  <TableCell colSpan={4}>
                    <Typography variant="body2" color="text.secondary">None yet. Click "Add Sensor" for LoRaWAN, Bluetooth and Wi-Fi sensors.</Typography>
                  </TableCell>
                </TableRow>
              )}
              {wireless.map((s) => (
                <TableRow key={s.id} sx={{ '&:hover': { backgroundColor: 'action.hover' } }}>
                  <TableCell sx={{ fontWeight: 500 }}>{BUS[s.bus]}</TableCell>
                  <TableCell sx={{ fontFamily: 'monospace', color: 'text.secondary', wordBreak: 'break-all' }}>{s.conn.dev}</TableCell>
                  <TableCell>
                    {statusChip(s)}
                    <Typography variant="caption" component="div" color="text.secondary" sx={{ mt: 0.5 }}>
                      {[reading(s), s.rssi ? `${s.rssi} dBm` : ''].filter(Boolean).join(', ')}
                    </Typography>
                  </TableCell>
                  <TableCell>
                    <Typography variant="body2">{s.driverName}</Typography>
                    {under(s)}
                  </TableCell>
                </TableRow>
              ))}
            </TableBody>
          </Table>
        </TableContainer>

        {scanning && (
          <Typography align="center" sx={{ mt:2 }}>
            Scanning… {scan?.note}
          </Typography>
        )}

        <Paper sx={{ mt:4, p:2 }}>
          <Box sx={{ display:'flex', justifyContent:'space-between', alignItems:'center', mb:2 }}>
            <Typography variant="h6">Driver Packages</Typography>
            <Box sx={{ display:'flex', gap:1, flexWrap:'wrap' }}>
            <Tooltip title="Describe a sensor from its datasheet, no new firmware needed">
              <Button variant="outlined" onClick={() => setEditor({})} disabled={!can}>
                Create Driver
              </Button>
            </Tooltip>
            <Tooltip title="Upload a driver package JSON file to install new sensor drivers">
              <Button component="label" variant="contained" disabled={busy || !can}>
                Upload Package
                <input type="file" hidden accept=".json" onChange={handlePackageUpload} />
              </Button>
            </Tooltip>
            </Box>
          </Box>
          <Typography variant="body2" color="text.secondary" sx={{ mb: 2 }}>
            {drivers.length - own.length} sensor types are built in. If yours is missing, create or upload a driver for it here.
          </Typography>
          {own.length === 0 ? (
            <Typography color="text.secondary">No packages installed yet.</Typography>
          ) : (
            <Table size="small">
              <TableHead>
                <TableRow>
                  <TableCell>Name</TableCell>
                  <TableCell>Connection</TableCell>
                  <TableCell align="right" />
                </TableRow>
              </TableHead>
              <TableBody>
                {own.map((pkg) => (
                  <TableRow key={pkg.id}>
                    <TableCell>{pkg.name}</TableCell>
                    <TableCell>{BUS[pkg.bus]}</TableCell>
                    <TableCell align="right">{can && <Button size="small" onClick={() => setEditor(pkg)}>Edit</Button>}</TableCell>
                  </TableRow>
                ))}
              </TableBody>
            </Table>
          )}
        </Paper>

        {/* Reset Confirmation Dialog */}
        <Dialog
          open={resetConfirmOpen}
          onClose={() => setResetConfirmOpen(false)}
        >
          <DialogTitle>Confirm Reset</DialogTitle>
          <DialogContent>
            <DialogContentText>
              Are you sure you want to reset all sensor assignments? Wired sensors are removed from the controller, with their names and calibration. Wireless sensors stay. This action cannot be undone.
            </DialogContentText>
          </DialogContent>
          <DialogActions>
            <Button onClick={() => setResetConfirmOpen(false)}>Cancel</Button>
            <Button onClick={handleReset} color="error" variant="contained">
              Reset
            </Button>
          </DialogActions>
        </Dialog>

        {wizard && (
          <SensorWizard
            start={wizard}
            scan={scan}
            onScan={handleTrigger}
            onClose={() => { setWizard(null); doScan(); }}
            onCreateDriver={(d) => { setWizard(null); setEditor(d); }}
          />
        )}
        {editor && <DriverEditor start={editor} onClose={() => setEditor(null)} />}
        {settings && <SensorSettings s={state.sensors.find((x) => x.id === settings.id) ?? settings} onClose={() => { setSettings(null); doScan(); }} />}
      </Box>
    </>
  );
};

export default Devices;
