import { FC, useEffect, useMemo, useState } from 'react';
import { useNavigate } from 'react-router-dom';
import '../App.css';
import { Box, Button, Paper, Typography, Chip, Stack, FormControlLabel, Switch, LinearProgress, Tab, Tabs } from '@mui/material';
import SensorCard from '../components/SensorCard';
import HistoricalTrends, { Trend } from '../components/HistoricalTrends';
import SensorDetailDialog from '../components/SensorDetailDialog';
import { Alerts } from '../components/Alerts';
import { get } from '../lib/api';
import { useStore } from '../lib/store';
import { isSwitch, ORDER, qLabel, QUANTITIES, qUnit, qValue } from '../lib/format';
import { Range } from '../lib/types';

const formatUptime = (ms: number | undefined) => {
  if (!ms || ms <= 0) {
    return '—';
  }
  const totalSeconds = Math.floor(ms / 1000);
  const days = Math.floor(totalSeconds / 86400);
  const hours = Math.floor((totalSeconds % 86400) / 3600);
  const minutes = Math.floor((totalSeconds % 3600) / 60);
  if (days > 0) {
    return `${days}d ${hours}h ${minutes}m`;
  }
  if (hours > 0) {
    return `${hours}h ${minutes}m`;
  }
  return `${minutes}m`;
};

const formatBytes = (bytes: number | undefined) => {
  if (!bytes || bytes <= 0) {
    return '0 B';
  }
  const units = ['B', 'KB', 'MB', 'GB'];
  let size = bytes;
  let unitIndex = 0;
  while (size >= 1024 && unitIndex < units.length - 1) {
    size /= 1024;
    unitIndex += 1;
  }
  return `${size.toFixed(1)} ${units[unitIndex]}`;
};

interface DashboardCardConfig {
  id: string;                        // what is measured, as the controller calls it
  title: string;
  chartType: 'sparkline' | 'pie' | 'circular';
  devices?: string[];                // kinds of output that react to it, for the switch on the card
}

const CARD_DEFINITIONS: DashboardCardConfig[] = [
  { id: 'air_temp', title: 'Air Temperature', chartType: 'sparkline', devices: ['fan', 'cooler', 'heater'] },
  { id: 'water_temp', title: 'Water Temperature', chartType: 'sparkline', devices: ['heater'] },
  { id: 'humidity', title: 'Air Humidity', chartType: 'sparkline', devices: ['fan', 'humidifier', 'dehumidifier'] },
  { id: 'soil_moisture', title: 'Soil Moisture', chartType: 'sparkline', devices: ['pump', 'valve'] },
  { id: 'tds', title: 'Water Particulates', chartType: 'sparkline', devices: ['doser'] },
  { id: 'co2', title: 'CO₂ Levels', chartType: 'sparkline', devices: ['fan'] },
  { id: 'tvoc', title: 'TVOC Levels', chartType: 'sparkline', devices: ['fan'] },
  { id: 'aqi', title: 'Air Quality Index', chartType: 'sparkline', devices: ['fan'] },
  { id: 'soil_ph', title: 'Soil PH', chartType: 'sparkline', devices: ['doser'] },
  { id: 'nitrogen', title: 'Nitrogen', chartType: 'sparkline', devices: ['doser'] },
  { id: 'phosphorus', title: 'Phosphorus', chartType: 'sparkline', devices: ['doser'] },
  { id: 'potassium', title: 'Potassium', chartType: 'sparkline', devices: ['doser'] },
  { id: 'par', title: 'PAR', chartType: 'sparkline', devices: ['light'] },
  { id: 'spectrum', title: 'Light Spectrum', chartType: 'pie', devices: ['light'] },
];
const NOT_SHOWN = ['signal', 'battery', 'battery_v', 'custom'];
const LOOSE = '-';

const Dashboard: FC = () => {
  const { state, live, setLive, role } = useStore();
  const navigate = useNavigate();
  const [picked, setPicked] = useState('');
  const [samples, setSamples] = useState<Record<string, number[]>>({});
  const [trends, setTrends] = useState<Trend[]>([]);
  const [historyLoading, setHistoryLoading] = useState(false);
  const [historyError, setHistoryError] = useState<string | null>(null);
  const [selectedCard, setSelectedCard] = useState<DashboardCardConfig | null>(null);

  // One tab per grow area, and one for sensors that are not in an area yet
  const loose = state.sensors.filter((s) => !s.area);
  const tabs = [...state.areas.map((a) => ({ id: a.id, name: a.name })), ...(loose.length ? [{ id: LOOSE, name: state.areas.length ? 'Not in an area' : 'All sensors' }] : [])];
  const tab = tabs.some((t) => t.id === picked) ? picked : tabs[0]?.id ?? '';
  const area = state.areas.find((a) => a.id === tab);

  const values = useMemo(() => {
    const all: Record<string, number | null> = {};
    if (area) Object.assign(all, area.measures);
    else state.sensors.filter((s) => !s.area).forEach((s) => s.values.forEach((v) => { if (all[v.quantity] === undefined || all[v.quantity] === null) all[v.quantity] = v.value; }));
    return all;
  }, [area, state.sensors]);

  const spectrum = useMemo(() => {
    const s = state.sensors.find((x) => x.area === (area?.id ?? '') && ['blue', 'green', 'red'].every((c) => x.values.some((v) => v.id === c)));
    const part = (id: string) => s?.values.find((v) => v.id === id)?.value ?? 0;
    return s ? { Blue: part('blue'), Green: part('green'), Red: part('red') } : null;
  }, [state.sensors, area]);

  const names = Object.keys(values).filter((q) => !NOT_SHOWN.includes(q)).sort((a, b) => ORDER.indexOf(a) - ORDER.indexOf(b));
  const key = names.join();
  const cardConfigs: DashboardCardConfig[] = [
    ...CARD_DEFINITIONS.filter((c) => (c.id === 'spectrum' ? spectrum : names.includes(c.id))),
    ...names.filter((q) => !CARD_DEFINITIONS.some((c) => c.id === q)).map((q) => ({ id: q, title: qLabel(q), chartType: 'sparkline' as const })),
  ];

  // The small line on a card: the last 20 readings
  useEffect(() => {
    setSamples((prev) => {
      const next = { ...prev };
      Object.entries(values).forEach(([q, v]) => { if (v !== null && v !== undefined) next[`${tab}.${q}`] = [...(next[`${tab}.${q}`] ?? []).slice(-19), v]; });
      return next;
    });
  }, [values, tab]);

  // Historical trends come from the controller's own memory
  const minute = Math.floor(state.time / 300);
  useEffect(() => {
    let cancelled = false;
    const load = async () => {
      if (!key || !minute) { setTrends([]); return; }
      setHistoryLoading(true);
      setHistoryError(null);
      try {
        const list: Trend[] = [];
        for (const q of key.split(',').filter((x) => !isSwitch(x))) {
          const id = tab === LOOSE ? state.sensors.filter((s) => !s.area).flatMap((s) => s.values.filter((v) => v.quantity === q).map((v) => `${s.id}.${v.id}`))[0] : `${tab}.${q}`;
          const points: [number, number | null][] = id ? await get(`history?series=${encodeURIComponent(id)}&points=48`) : [];
          if (cancelled) return;
          list.push({ id: q, label: qLabel(q), unit: qUnit(q), series: points.map((p) => p[1]).filter((v): v is number => v !== null) });
        }
        setTrends(list);
      } catch {
        if (!cancelled) setHistoryError('Unable to load historical sensor data right now.');
      } finally {
        if (!cancelled) setHistoryLoading(false);
      }
    };
    load();
    return () => { cancelled = true; };
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [key, tab, minute]);

  const limits = (id: string): { min?: number | null; max?: number | null } | undefined => {
    const r: Range | undefined = area?.activeTargets[id];
    return r ? { min: r[0], max: r[1] } : undefined;
  };
  const deviceStatus = (card: DashboardCardConfig) => {
    const outs = state.outputs.filter((o) => card.devices?.includes(o.type) && area && o.areas.includes(area.id));
    return outs.length ? outs.some((o) => o.on) : undefined;
  };

  const renderCard = (config: DashboardCardConfig) => {
    const range = limits(config.id);
    return (
      <SensorCard
        key={config.id}
        title={config.title}
        value={config.id === 'spectrum' ? values.lux ?? null : isSwitch(config.id) && typeof values[config.id] === 'number' ? qValue(config.id, values[config.id]) : values[config.id] ?? null}
        digits={QUANTITIES[config.id]?.digits}
        unit={config.id === 'spectrum' ? 'lux' : qUnit(config.id)}
        loading={false}
        chartType={config.chartType}
        chartData={config.id === 'spectrum' ? spectrum : samples[`${tab}.${config.id}`] ?? []}
        minThreshold={range?.min}
        maxThreshold={range?.max}
        deviceStatus={deviceStatus(config)}
        onClick={() => setSelectedCard(config)}
      />
    );
  };

  const system = state.system ?? {};
  const working = state.sensors.filter((s) => s.status === 'ok').length;
  const open = state.alerts.filter((a) => !a.acked);

  return (
      <>
        <Box sx={{ display: 'flex', flexDirection: 'column', gap: 2, padding: 1 }}>
          <Stack direction={{ xs: 'column', sm: 'row' }} spacing={2} alignItems={{ xs: 'flex-start', sm: 'center' }} justifyContent="space-between">
            <Chip
              label={live ? 'Realtime updates active' : 'Realtime updates paused'}
              color={live ? 'success' : 'default'}
            />
            <FormControlLabel
              control={<Switch checked={live} onChange={(_, checked) => setLive(checked)} />}
              label="Realtime updates"
            />
          </Stack>

          {open.length > 0 && <Alerts list={open} />}

          {tabs.length > 1 && (
            <Tabs value={tab} onChange={(_, v) => setPicked(v)} variant="scrollable" allowScrollButtonsMobile>
              {tabs.map((t) => <Tab key={t.id} value={t.id} label={t.name} />)}
            </Tabs>
          )}

          {state.system && (
            <Paper 
              sx={{ 
                p: 2,
                backgroundColor: 'background.paper',
                borderRadius: 2,
                boxShadow: 2,
              }}
            >
              <Typography variant="h6" gutterBottom sx={{ fontWeight: 600, mb: 2 }}>
                Device Health
              </Typography>
              <Stack direction={{ xs: 'column', sm: 'row' }} spacing={3} useFlexGap flexWrap="wrap">
                <Stack spacing={0.5} sx={{ minWidth: 150 }}>
                  <Typography variant="caption" color="text.secondary" sx={{ textTransform: 'uppercase', letterSpacing: 0.5, fontSize: '0.7rem' }}>
                    Uptime
                  </Typography>
                  <Typography variant="body1" sx={{ fontWeight: 500 }}>{formatUptime(state.uptimeS * 1000)}</Typography>
                </Stack>
                <Stack spacing={0.5} sx={{ minWidth: 150 }}>
                  <Typography variant="caption" color="text.secondary" sx={{ textTransform: 'uppercase', letterSpacing: 0.5, fontSize: '0.7rem' }}>
                    Memory
                  </Typography>
                  <Typography variant="body2" sx={{ fontWeight: 500 }}>
                    {formatBytes(system.freeHeap)} free
                  </Typography>
                  <Typography variant="caption" color="text.secondary">
                    Max: {formatBytes(system.maxAlloc)}
                  </Typography>
                </Stack>
                <Stack spacing={0.5} sx={{ minWidth: 150 }}>
                  <Typography variant="caption" color="text.secondary" sx={{ textTransform: 'uppercase', letterSpacing: 0.5, fontSize: '0.7rem' }}>
                    Wi-Fi Status
                  </Typography>
                  <Stack direction="row" spacing={1} alignItems="center">
                    <Chip
                      size="small"
                      label={system.wifi?.ssid ? 'Connected' : 'Offline'}
                      color={system.wifi?.ssid ? 'success' : 'default'}
                      sx={{ fontWeight: 500 }}
                    />
                    {typeof system.wifi?.rssi === 'number' && (
                      <Typography variant="caption" color="text.secondary">
                        {system.wifi.rssi} dBm
                      </Typography>
                    )}
                  </Stack>
                </Stack>
                <Stack spacing={0.5} sx={{ minWidth: 150 }}>
                  <Typography variant="caption" color="text.secondary" sx={{ textTransform: 'uppercase', letterSpacing: 0.5, fontSize: '0.7rem' }}>
                    Sensors and Alerts
                  </Typography>
                  <Stack direction="row" spacing={1}>
                    <Chip 
                      size="small" 
                      label={`Sensors: ${working} of ${state.sensors.length}`}
                      variant="outlined"
                    />
                    <Chip 
                      size="small" 
                      label={`Alerts: ${open.length}`}
                      variant="outlined"
                    />
                  </Stack>
                </Stack>
              </Stack>
            </Paper>
          )}

          {cardConfigs.length === 0 ? (
            <Paper sx={{ p: 4, textAlign: 'center' }}>
              <Typography variant="h6" color="text.secondary" gutterBottom>
                No Sensors Configured
              </Typography>
              <Typography variant="body2" color="text.secondary">
                {state.sensors.length ? 'No sensor is assigned to this grow area yet.' : 'Go to the Devices page to configure your sensors'}
              </Typography>
              {role !== 'viewer' && <Button variant="contained" sx={{ mt: 2 }} onClick={() => navigate(state.sensors.length ? `/areas/${tab}` : '/devices')}>{state.sensors.length ? 'Open the area' : 'Open Devices'}</Button>}
            </Paper>
          ) : (
        <Box
          sx={{
            display: 'grid',
                gridTemplateColumns: {
                  xs: '1fr',
                  sm: 'repeat(2, 1fr)',
                  md: 'repeat(3, 1fr)',
                  lg: 'repeat(4, 1fr)',
                },
            gap: 2,
              }}
            >
              {cardConfigs.map(renderCard)}
            </Box>
          )}

          <Box>
            {historyLoading && <LinearProgress sx={{ mb: 1 }} />}
            {historyError && (
              <Typography variant="body2" color="error" sx={{ mb: 1 }}>
                {historyError}
              </Typography>
            )}
            <HistoricalTrends trends={trends} />
          </Box>
        </Box>
        <SensorDetailDialog
          open={Boolean(selectedCard)}
          onClose={() => setSelectedCard(null)}
          sensorName={selectedCard?.title ?? ''}
          unit={selectedCard ? (selectedCard.id === 'spectrum' ? 'lux' : qUnit(selectedCard.id)) : ''}
          value={selectedCard ? (selectedCard.id === 'spectrum' ? values.lux : values[selectedCard.id]) ?? null : null}
          history={selectedCard ? samples[`${tab}.${selectedCard.id === 'spectrum' ? 'lux' : selectedCard.id}`] ?? [] : []}
          thresholds={selectedCard ? limits(selectedCard.id) : undefined}
          deviceStatus={selectedCard ? deviceStatus(selectedCard) : undefined}
        />
      </>
  );
};

export default Dashboard;
