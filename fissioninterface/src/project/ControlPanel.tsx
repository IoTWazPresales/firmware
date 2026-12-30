// src/components/ControlPanel.tsx
import React, { FC, useEffect, useState } from 'react';
import { useSnackbar } from 'notistack';
import {
  Table,
  TableBody,
  TableCell,
  TableContainer,
  TableHead,
  TableRow,
  Paper,
  Button,
  Box,
  Typography,
  Chip,
  Select,
  MenuItem,
  Slider,
  Tooltip,
  Menu,
  Dialog,
  DialogTitle,
  DialogContent,
  DialogActions,
  TextField,
  IconButton,
} from '@mui/material';
import SaveIcon from '@mui/icons-material/Save';
import FolderIcon from '@mui/icons-material/Folder';
import DeleteIcon from '@mui/icons-material/Delete';
import DownloadIcon from '@mui/icons-material/Download';
import UploadIcon from '@mui/icons-material/Upload';
import AddIcon from '@mui/icons-material/Add';
import { useNavigate } from 'react-router-dom';
import RelayWizard from '../components/RelayWizard';
import { OutputSwitch, outputNote, outputState } from '../components/OutputCard';
import { LampLevels } from '../components/LightFields';
import { lampOn, colour, percent } from '../lib/lights';
import { OutputForm } from '../components/OutputForm';
import { Confirm } from '../components/ui';
import { PresetManager, Preset } from '../utils/presetManager';
import { del, post } from '../lib/api';
import { useAction, useStore } from '../lib/store';
import { Output } from '../lib/types';
import { Assignment, activation, allSlots, deviceLabel, DEVICE_TYPES, parameters as listParameters, ruleParameter, scale, sliderRule, Slot, slotKey, startsLow } from '../lib/control';
import { describe } from '../pages/Rules';

const EMPTY: Assignment = { deviceType: 'none', parameter: '', min: 0, max: 100 };

const ControlPanel: FC = () => {
  const { enqueueSnackbar } = useSnackbar();
  const { state, role } = useStore();
  const { run, busy: loading } = useAction();
  const navigate = useNavigate();
  // Only what was changed here and not saved yet. Everything else follows the controller.
  const [changes, setChanges] = useState<Record<string, Assignment>>({});
  const [settings, setSettings] = useState<Output | null>(null);
  const [lightOn, setLightOn] = useState('');
  const [removeAsk, setRemoveAsk] = useState(false);
  const [presetMenuAnchor, setPresetMenuAnchor] = useState<null | HTMLElement>(null);
  const [presets, setPresets] = useState<Preset[]>([]);
  const [presetDialogOpen, setPresetDialogOpen] = useState(false);
  const [presetName, setPresetName] = useState('');
  const [presetDescription, setPresetDescription] = useState('');
  const [relayWizardOpen, setRelayWizardOpen] = useState(false);

  const can = role !== 'viewer';
  const { board: all, wireless } = allSlots(state);
  const board = all.filter((slot) => !slot.signal), dimmers = all.filter((slot) => slot.signal);
  const outputOf = (slot: Slot) => state.outputs.find((o) => slotKey(o.node, o.ch) === slot.key);
  const slots = [...board, ...dimmers.filter(outputOf), ...wireless];
  const free = (slot: Slot) => !outputOf(slot) && !(slot.node === '' && lampOn(state, slot.ch));
  const parameters = listParameters(state);
  const saved = (slot: Slot): Assignment => {
    const o = outputOf(slot);
    if (!o) return EMPTY;
    const r = sliderRule(state.rules, o);
    return r ? { deviceType: o.type, parameter: ruleParameter(r), min: Math.min(r.on!, r.off!), max: Math.max(r.on!, r.off!) } : { ...EMPTY, deviceType: o.type };
  };
  const assignments: Record<string, Assignment> = Object.fromEntries(slots.map((slot) => [slot.key, changes[slot.key] ?? saved(slot)]));
  const changed = slots.filter((slot) => changes[slot.key]);
  const change = (key: string, part: Partial<Assignment>) => setChanges((c) => ({ ...c, [key]: { ...assignments[key], ...part } }));

  useEffect(() => {
    const o = lightOn && state.outputs.find((x) => slotKey(x.node, x.ch) === lightOn);
    if (!o) return;
    setLightOn('');
    setSettings(o);
  }, [lightOn, state.outputs]);

  // Load presets
  useEffect(() => {
    setPresets(PresetManager.loadAllPresets());
  }, []);

  // Handlers
  const setParam = (key: string, id: string) => {
    const p = parameters.find((x) => x.id === id);
    const { max } = scale(p?.quantity ?? '');
    change(key, { parameter: id, min: Math.round(max * 4) / 10, max: Math.round(max * 6) / 10 });
  };

  // Preset management
  const handleSavePreset = () => {
    const thresholds: Record<string, { min: number; max: number }> = {};
    slots.forEach(({ key: pin }) => {
      const a = assignments[pin];
      if (a.deviceType !== 'none' && a.parameter) {
        thresholds[`${pin}_${a.parameter}`] = { min: a.min, max: a.max };
      }
    });

    PresetManager.savePreset({
      name: presetName || `Preset ${presets.length + 1}`,
      description: presetDescription,
      thresholds,
    });
    setPresets(PresetManager.loadAllPresets());
    setPresetDialogOpen(false);
    setPresetName('');
    setPresetDescription('');
    enqueueSnackbar('Preset saved!', { variant: 'success' });
  };

  const handleLoadPreset = (preset: Preset) => {
    setPresetMenuAnchor(null);
    const updated = { ...changes };
    slots.forEach(({ key: pin }) => {
      const a = assignments[pin];
      if (a.parameter) {
        const key = `${pin}_${a.parameter}`;
        const threshold = preset.thresholds[key];
        if (threshold) {
          updated[pin] = { ...a, min: threshold.min, max: threshold.max };
        }
      }
    });
    setChanges(updated);
    enqueueSnackbar(`Preset "${preset.name}" loaded. Click "Save All Settings" to use it.`, { variant: 'info' });
  };

  const handleDeletePreset = (id: string) => {
    PresetManager.deletePreset(id);
    setPresets(PresetManager.loadAllPresets());
    enqueueSnackbar('Preset deleted', { variant: 'info' });
  };

  const handleExportPresets = () => {
    const json = PresetManager.exportPresets();
    const blob = new Blob([json], { type: 'application/json' });
    const url = URL.createObjectURL(blob);
    const a = document.createElement('a');
    a.href = url;
    a.download = `sensor-presets-${Date.now()}.json`;
    a.click();
    URL.revokeObjectURL(url);
    enqueueSnackbar('Presets exported!', { variant: 'success' });
  };

  const handleImportPresets = (event: React.ChangeEvent<HTMLInputElement>) => {
    const file = event.target.files?.[0];
    if (!file) return;
    const reader = new FileReader();
    reader.onload = (e) => {
      const text = e.target?.result as string;
      const result = PresetManager.importPresets(text);
      if (result.success) {
        setPresets(PresetManager.loadAllPresets());
        enqueueSnackbar(`Imported ${result.count} preset(s)!`, { variant: 'success' });
      } else {
        enqueueSnackbar(`Import failed: ${result.error}`, { variant: 'error' });
      }
    };
    reader.readAsText(file);
    event.target.value = '';
  };

  const handleExportConfig = () => {
    const snapshot = {
      exportedAt: new Date().toISOString(),
      assignments,
    };
    const blob = new Blob([JSON.stringify(snapshot, null, 2)], { type: 'application/json' });
    const url = URL.createObjectURL(blob);
    const a = document.createElement('a');
    a.href = url;
    a.download = `relay-config-${Date.now()}.json`;
    a.click();
    URL.revokeObjectURL(url);
    enqueueSnackbar('Configuration exported!', { variant: 'success' });
  };

  const handleImportConfig = (event: React.ChangeEvent<HTMLInputElement>) => {
    const file = event.target.files?.[0];
    if (!file) return;
    const reader = new FileReader();
    reader.onload = (e) => {
      try {
        const text = e.target?.result as string;
        const parsed = JSON.parse(text);
        if (!parsed || typeof parsed !== 'object' || typeof parsed.assignments !== 'object') {
          throw new Error('Invalid configuration file');
        }
        const incoming = parsed.assignments as Record<string, Assignment>;
        const normalized: Record<string, Assignment> = {};
        slots.forEach(({ key }) => {
          const a = incoming[key];
          if (a && typeof a.min === 'number' && typeof a.max === 'number') normalized[key] = { deviceType: String(a.deviceType), parameter: String(a.parameter ?? ''), min: a.min, max: a.max };
        });
        setChanges(normalized);
        enqueueSnackbar('Configuration imported. Click "Save All Settings" to push to the device.', { variant: 'info' });
      } catch (err: any) {
        enqueueSnackbar(`Import failed: ${err?.message || 'Unknown error'}`, { variant: 'error' });
      }
    };
    reader.readAsText(file);
    event.target.value = '';
  };

  // Sends one row: the device itself, then the rule behind its slider
  const saveRow = async (slot: Slot, a: Assignment, name?: string) => {
    let o = outputOf(slot);
    const rule = sliderRule(state.rules, o);
    if (a.deviceType === 'none') {
      if (!o) return;
      for (const r of state.rules.filter((x) => x.output === o!.id)) await del('rules/' + r.id);
      await del('outputs/' + o.id);
      return;
    }
    const [area, what] = a.parameter.split('|');
    const areas = area && !o?.areas.includes(area) ? [...(o?.areas ?? []), area] : o?.areas;
    if (!o) o = (await post('outputs', { name: name || deviceLabel(a.deviceType), type: a.deviceType, node: slot.node, ch: slot.ch, areas: areas ?? [] })) as Output;
    else if (o.type !== a.deviceType || areas !== o.areas) await post('outputs/' + o.id, { type: a.deviceType, areas });
    if (!a.parameter) {
      if (rule) await del('rules/' + rule.id);
      return;
    }
    const p = parameters.find((x) => x.id === a.parameter);
    const below = rule && rule.output === o.id && ruleParameter(rule) === a.parameter ? rule.below : startsLow(a.deviceType);
    await post(rule ? 'rules/' + rule.id : 'rules', {
      type: 'threshold', output: o.id, area, sensor: area ? '' : what, quantity: area ? what : p?.quantity ?? '', below, useTarget: false,
      on: below ? a.min : a.max, off: below ? a.max : a.min, ...(rule ? {} : { name: `${deviceLabel(a.deviceType)}: ${p?.label ?? what}`, enabled: true }),
    });
  };

  const handleRelayWizardComplete = async (config: { slot: string; name: string } & Assignment) => {
    const slot = slots.find((x) => x.key === config.slot)!;
    const done = await run(() => saveRow(slot, config, config.name), 'Relay control added successfully!');
    if (done && config.deviceType === 'light') setLightOn(config.slot);   // go on with its brightness and colours
    return done;
  };

  // Save All
  const onSaveAll = async () => {
    setRemoveAsk(false);
    if (changed.some(({ key }) => assignments[key].parameter && assignments[key].min >= assignments[key].max)) {
      enqueueSnackbar('Please fix invalid thresholds (Min must be less than Max)', { variant: 'error' });
      return;
    }
    const left = { ...changes };
    await run(async () => {
      for (const slot of changed) {
        await saveRow(slot, assignments[slot.key]);
        delete left[slot.key];
      }
    }, 'All settings saved!');
    setChanges(left);
  };
  const removed = changed.filter((slot) => assignments[slot.key].deviceType === 'none' && outputOf(slot));

  // A connector that dims one colour of a light has no settings of its own
  const lampRow = (slot: Slot, light?: Output) => {
    const l = light?.lamps?.find((x) => x.ch === slot.ch);
    return (
      <TableRow key={slot.key}>
        <TableCell sx={{ whiteSpace: 'nowrap', borderLeft: 3, borderLeftColor: 'transparent' }}>
          <Typography variant="body2" sx={{ fontWeight: 600 }}>{slot.label}</Typography>
          <Typography variant="body2" sx={{ fontFamily: 'monospace', color: 'text.secondary' }}>{slot.pin}</Typography>
        </TableCell>
        <TableCell colSpan={4}>
          {light && l ? (
            <Box display="flex" alignItems="center" gap={1} flexWrap="wrap">
              <Typography variant="body2">{colour(l.colour).label} of {light.name}, now {percent(l.now ?? 0)}</Typography>
              {can && <Button size="small" onClick={() => setSettings(light)}>Settings</Button>}
            </Box>
          ) : <Typography variant="body2" color="text.secondary">Free</Typography>}
        </TableCell>
      </TableRow>
    );
  };

  const renderRow = (slot: Slot) => {
    if (slot.node === '' && !outputOf(slot) && lampOn(state, slot.ch)) return lampRow(slot, lampOn(state, slot.ch));
    const pin = slot.key;
    const a = assignments[pin];
    const o = outputOf(slot);
    const p = parameters.find((x) => x.id === a.parameter);
    const { max, step } = scale(p?.quantity ?? '');
    const slider = sliderRule(state.rules, o);
    const others = state.rules.filter((r) => o && r.output === o.id && r.id !== slider?.id);
    const on = !!o?.on;
    return (
      <TableRow 
        key={pin}
        sx={{ 
          '&:hover': { backgroundColor: 'action.hover' },
          transition: 'background-color 0.2s',
        }}
      >
        <TableCell sx={{ whiteSpace: 'nowrap', borderLeft: 3, borderLeftColor: changes[pin] ? 'warning.main' : 'transparent' }}>
          <Typography variant="body2" sx={{ fontWeight: 600 }}>{slot.label}</Typography>
          {slot.pin !== slot.label && <Typography variant="body2" sx={{ fontFamily: 'monospace', color: 'text.secondary' }}>{slot.pin}</Typography>}
        </TableCell>
        <TableCell>
          <Select
            value={a.deviceType}
            onChange={(e) => change(pin, { deviceType: e.target.value })}
            disabled={loading || !can}
            inputProps={{ 'aria-label': `Device on ${slot.label}` }}
            fullWidth
            size="small"
          >
            <MenuItem value="none">None</MenuItem>
            {DEVICE_TYPES.map((t) => (
              <MenuItem key={t.value} value={t.value}>
                {t.label}
              </MenuItem>
            ))}
          </Select>
          {o && (
            <Box display="flex" alignItems="center" justifyContent="space-between" gap={1}>
              <Typography variant="caption" color="text.secondary">{o.name}{o.areas.length ? `, ${o.areas.map((id) => state.areas.find((x) => x.id === id)?.name).join(', ')}` : ''}</Typography>
              {can && <Button size="small" onClick={() => setSettings(o)}>Settings</Button>}
            </Box>
          )}
        </TableCell>
        <TableCell sx={{ minWidth: 190 }}>
          {o ? (
            <>
              <Chip
                label={outputState(o)}
                color={o.trip || !o.reachable ? 'error' : on ? 'success' : 'default'}
                size="small"
                variant={on ? 'filled' : 'outlined'}
                sx={{ mr: 1, mb: 0.5 }}
              />
              <OutputSwitch o={o} />
              <LampLevels o={o} />
              <Typography variant="caption" color="text.secondary" component="div" sx={{ mt: 0.5 }}>{outputNote(o)}</Typography>
            </>
          ) : (
            <Chip label={a.deviceType === 'none' ? 'Free' : 'Not saved yet'} size="small" variant="outlined" />
          )}
        </TableCell>
        <TableCell>
          <Select
            value={p || !a.parameter ? a.parameter : ''}
            onChange={(e) => setParam(pin, e.target.value)}
            disabled={loading || !can || a.deviceType === 'none' || a.deviceType === 'doser'}
            inputProps={{ 'aria-label': `Control parameter of ${slot.label}` }}
            displayEmpty
            fullWidth
            size="small"
          >
            <MenuItem value="">
              <em>None</em>
            </MenuItem>
            {parameters.map((p) => (
              <MenuItem key={p.id} value={p.id}>
                {p.label}
                {p.unit ? ` (${p.unit})` : ''}
              </MenuItem>
            ))}
          </Select>
        </TableCell>
        <TableCell>
          {a.parameter ? (
            <Box sx={{ px: 1 }}>
              <Slider
                value={[a.min, a.max]}
                onChange={(_, v) =>
                  Array.isArray(v) && change(pin, { min: v[0], max: v[1] })
                }
                valueLabelDisplay="auto"
                min={0}
                max={Math.max(max, a.max)}
                step={step}
                disabled={loading || !can}
                getAriaLabel={(i) => `${i ? 'Max' : 'Min'} for ${slot.label}`}
                sx={{ mb: 1 }}
                size="small"
              />
              <Box display="flex" justifyContent="space-between" alignItems="center" gap={1}>
                <Typography variant="caption" color={a.min >= a.max ? 'error' : 'text.secondary'}>
                  Min: {a.min} {p?.unit}
                </Typography>
                {a.min >= a.max && (
                  <Typography variant="caption" color="error" sx={{ fontStyle: 'italic', fontSize: '0.7rem' }}>
                    Invalid range
                  </Typography>
                )}
                <Typography variant="caption" color="text.secondary">
                  Max: {a.max} {p?.unit}
                </Typography>
              </Box>
              <Typography variant="caption" color="text.secondary">
                {activation(a.deviceType, a, p?.unit ?? '', slider && ruleParameter(slider) === a.parameter ? slider.below : undefined)}
              </Typography>
            </Box>
          ) : others.length ? null : (
            <Typography variant="body2" color="text.disabled" sx={{ fontStyle: 'italic' }}>
              {a.deviceType === 'doser' ? 'Dosing is set up under Automations' : 'Not configured'}
            </Typography>
          )}
          {others.map((r) => (
            <Typography key={r.id} variant="body2" color={r.enabled ? 'text.secondary' : 'text.disabled'} sx={{ mb: 0.5 }}>{describe(r, state)}</Typography>
          ))}
          {(others.length > 0 || a.deviceType === 'doser') && <Button size="small" onClick={() => navigate('/automations')}>Automations</Button>}
        </TableCell>
      </TableRow>
    );
  };

  return (
    <>
        <Box sx={{ m: 2, overflowX: 'auto' }}>
          <Box sx={{ display: 'flex', gap: 1, mb: 2, flexWrap: 'wrap' }}>
            <Tooltip title="Add a new relay control using the setup wizard">
              <Button
                variant="contained"
                color="primary"
                onClick={() => setRelayWizardOpen(true)}
                disabled={!can}
                startIcon={<AddIcon />}
              >
                Add Relay Control
              </Button>
            </Tooltip>
            <Tooltip title="Save all relay configurations and thresholds to device">
              <Button
                variant="contained"
                onClick={() => (removed.length ? setRemoveAsk(true) : onSaveAll())}
                disabled={loading || !can || !changed.length}
                startIcon={<SaveIcon />}
              >
                Save All Settings{changed.length ? ` (${changed.length})` : ''}
              </Button>
            </Tooltip>
            <Button
              variant="outlined"
              onClick={(e) => setPresetMenuAnchor(e.currentTarget)}
              startIcon={<FolderIcon />}
            >
              Presets
            </Button>
            <Menu
              anchorEl={presetMenuAnchor}
              open={Boolean(presetMenuAnchor)}
              onClose={() => setPresetMenuAnchor(null)}
            >
              <MenuItem onClick={() => { setPresetDialogOpen(true); setPresetMenuAnchor(null); }}>
                <SaveIcon sx={{ mr: 1 }} /> Save Current as Preset
              </MenuItem>
              {presets.length > 0 && (
                <>
                  <MenuItem disabled>Load Preset:</MenuItem>
                  {presets.map((preset) => (
                    <MenuItem key={preset.id} onClick={() => handleLoadPreset(preset)}>
                      <Box sx={{ display: 'flex', justifyContent: 'space-between', width: '100%', alignItems: 'center' }}>
                        <Box>
                          <Typography variant="body2">{preset.name}</Typography>
                          {preset.description && (
                            <Typography variant="caption" color="text.secondary">
                              {preset.description}
                            </Typography>
                          )}
                        </Box>
                        <IconButton
                          size="small"
                          onClick={(e) => {
                            e.stopPropagation();
                            handleDeletePreset(preset.id);
                          }}
                          sx={{ ml: 1 }}
                        >
                          <DeleteIcon fontSize="small" />
                        </IconButton>
                      </Box>
                    </MenuItem>
                  ))}
                </>
              )}
              <MenuItem onClick={handleExportPresets}>
                <DownloadIcon sx={{ mr: 1 }} /> Export Presets
              </MenuItem>
              <MenuItem component="label">
                <UploadIcon sx={{ mr: 1 }} /> Import Presets
                <input type="file" hidden accept=".json" onChange={handleImportPresets} />
              </MenuItem>
            </Menu>
            <Tooltip title="Download the current relay configuration as JSON">
              <Button variant="outlined" startIcon={<DownloadIcon />} onClick={handleExportConfig}>
                Export Config
              </Button>
            </Tooltip>
            <Tooltip title="Load relay configuration from JSON">
              <Button variant="outlined" component="label" startIcon={<UploadIcon />}>
                Import Config
                <input type="file" hidden accept=".json" onChange={handleImportConfig} />
              </Button>
            </Tooltip>
          </Box>

          <TableContainer component={Paper} sx={{ boxShadow: 3 }}>
            <Table sx={{ minWidth: 900 }}>
              <TableHead>
                <TableRow>
                  <TableCell>Connector</TableCell>
                  <TableCell>Controlled Device</TableCell>
                  <TableCell>Current State</TableCell>
                  <TableCell>Control Parameter</TableCell>
                  <TableCell>Activation Range</TableCell>
                </TableRow>
              </TableHead>

              <TableBody>
                {board.map(renderRow)}
                {dimmers.length > 0 && (
                  <TableRow>
                    <TableCell
                      colSpan={5}
                      sx={{ backgroundColor: 'primary.dark', color: 'primary.contrastText', fontWeight: 'bold', py: 1.5, fontSize: '0.95rem', letterSpacing: 0.5 }}
                    >
                      Light Dimmers (0-10 V)
                      <Typography variant="body2" component="div" sx={{ maxWidth: '75vw', whiteSpace: 'normal' }}>Set up the connector that switches the lamp as Grow Lights, then add its dimmers in Settings.</Typography>
                    </TableCell>
                  </TableRow>
                )}
                {dimmers.map((slot) => (outputOf(slot) ? renderRow(slot) : lampRow(slot, lampOn(state, slot.ch))))}
                {wireless.length > 0 && (
                  <TableRow>
                    <TableCell
                      colSpan={5}
                      sx={{ backgroundColor: 'primary.dark', color: 'primary.contrastText', fontWeight: 'bold', py: 1.5, fontSize: '0.95rem', letterSpacing: 0.5 }}
                    >
                      Wireless Relays
                    </TableCell>
                  </TableRow>
                )}
                {wireless.map(renderRow)}
              </TableBody>
            </Table>
          </TableContainer>

          {/* Save Preset Dialog */}
          <Dialog open={presetDialogOpen} onClose={() => setPresetDialogOpen(false)}>
            <DialogTitle>Save Preset</DialogTitle>
            <DialogContent>
              <TextField
                autoFocus
                margin="dense"
                label="Preset Name"
                fullWidth
                value={presetName}
                onChange={(e) => setPresetName(e.target.value)}
                sx={{ mb: 2 }}
              />
              <TextField
                margin="dense"
                label="Description (optional)"
                fullWidth
                multiline
                rows={3}
                value={presetDescription}
                onChange={(e) => setPresetDescription(e.target.value)}
              />
            </DialogContent>
            <DialogActions>
              <Button onClick={() => setPresetDialogOpen(false)}>Cancel</Button>
              <Button onClick={handleSavePreset} variant="contained" disabled={!presetName.trim()}>
                Save
              </Button>
            </DialogActions>
          </Dialog>

          <RelayWizard
            open={relayWizardOpen}
            onClose={() => setRelayWizardOpen(false)}
            onComplete={handleRelayWizardComplete}
            slots={slots.filter(free)}
            parameters={parameters}
          />
          {settings && (
            <OutputForm
              o={state.outputs.find((x) => x.id === settings.id) ?? settings}
              slots={[...slots, ...dimmers].filter(free).map((x) => ({ node: x.node, ch: x.ch, signal: x.signal, label: x.pin === x.label ? x.label : `${x.label}, ${x.pin}` }))}
              onClose={() => setSettings(null)}
            />
          )}
          <Confirm
            open={removeAsk}
            title="Remove devices?"
            text={`${removed.map((slot) => outputOf(slot)?.name).join(', ')} will be removed together with its automations. The connector is switched off and becomes free.`}
            yes="Remove and save"
            onYes={onSaveAll}
            onClose={() => setRemoveAsk(false)}
          />
        </Box>
    </>
  );
};

export default ControlPanel;
