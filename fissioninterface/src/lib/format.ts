import { Range } from './types';
export const QUANTITIES: Record<string, { label: string; unit: string; digits?: number }> = {
  air_temp: { label: 'Air temperature', unit: '°C', digits: 1 }, humidity: { label: 'Humidity', unit: '%', digits: 0 }, vpd: { label: 'VPD', unit: 'kPa', digits: 2 },
  co2: { label: 'CO₂', unit: 'ppm', digits: 0 }, eco2: { label: 'Estimated CO₂', unit: 'ppm', digits: 0 }, soil_moisture: { label: 'Soil moisture', unit: '%', digits: 0 }, soil_temp: { label: 'Soil temperature', unit: '°C', digits: 1 },
  soil_ec: { label: 'Soil EC', unit: 'µS/cm', digits: 0 }, soil_ph: { label: 'Soil pH', unit: '', digits: 1 }, water_temp: { label: 'Water temperature', unit: '°C', digits: 1 }, ph: { label: 'pH', unit: '', digits: 2 }, ec: { label: 'EC', unit: 'mS/cm', digits: 2 }, tds: { label: 'TDS', unit: 'ppm', digits: 0 },
  par: { label: 'Light (PAR)', unit: 'µmol/m²/s', digits: 0 }, dli: { label: 'Light today (DLI)', unit: 'mol/m²', digits: 1 }, lux: { label: 'Light level', unit: 'lux', digits: 0 }, leaf_temp: { label: 'Leaf temperature', unit: '°C', digits: 1 },
  pressure: { label: 'Air pressure', unit: 'hPa', digits: 0 }, flow: { label: 'Water flow', unit: 'L/min', digits: 1 }, level: { label: 'Tank level', unit: '%', digits: 0 }, leak: { label: 'Leak', unit: '' }, tank_empty: { label: 'Tank empty', unit: '' },
  nitrogen: { label: 'Nitrogen', unit: 'mg/kg', digits: 0 }, phosphorus: { label: 'Phosphorus', unit: 'mg/kg', digits: 0 }, potassium: { label: 'Potassium', unit: 'mg/kg', digits: 0 }, tvoc: { label: 'TVOC', unit: 'ppb', digits: 0 }, aqi: { label: 'Air quality index', unit: '', digits: 0 },
  signal: { label: 'Raw signal', unit: 'mV', digits: 0 }, battery: { label: 'Battery', unit: '%', digits: 0 }, battery_v: { label: 'Battery', unit: 'V', digits: 2 }, custom: { label: 'Other', unit: '' },
};
export const ORDER = Object.keys(QUANTITIES);
export const qLabel = (q: string) => QUANTITIES[q.replace(/_night$/, '')]?.label ?? q.replace(/_/g, ' ');
export const qUnit = (q: string) => QUANTITIES[q.replace(/_night$/, '')]?.unit ?? '';
export const isSwitch = (q: string) => q === 'leak' || q === 'tank_empty';
export const num = (v: number | null | undefined, digits?: number) => v === null || v === undefined ? '–' : digits === undefined ? String(Math.round(v * 100) / 100) : v.toFixed(digits);
export const qValue = (q: string, v: number | null | undefined) => v === null || v === undefined ? '–' : isSwitch(q) ? (v > 0 ? 'Yes' : 'No') : num(v, QUANTITIES[q]?.digits ?? (Math.abs(v) < 10 ? 2 : 1));
export const withUnit = (q: string, v: number | null | undefined) => qValue(q, v) + (v !== null && v !== undefined && qUnit(q) ? (qUnit(q) === '%' ? '%' : ' ' + qUnit(q)) : '');
export const rangeText = (r?: Range) => !r ? '' : r[0] !== null && r[1] !== null ? `${num(r[0])} to ${num(r[1])}` : r[0] !== null ? `at least ${num(r[0])}` : `at most ${num(r[1])}`;
export const rangeState = (v: number | null | undefined, r?: Range) => v === null || v === undefined || !r ? 'none' : r[0] !== null && v < r[0]! ? 'low' : r[1] !== null && v > r[1]! ? 'high' : 'ok';
export const duration = (s: number) => s < 60 ? `${Math.round(s)} s` : s < 3600 ? `${+(s / 60).toFixed(s % 60 && s < 600 ? 1 : 0)} min` : s < 86400 ? `${+(s / 3600).toFixed(1)} h` : `${Math.round(s / 86400)} days`;
export const when = (t: number) => t ? new Date(t * 1000).toLocaleString([], { month: 'short', day: 'numeric', hour: '2-digit', minute: '2-digit' }) : 'Before the clock was set';
export const slug = (s: string) => s.toLowerCase().replace(/[^a-z0-9]+/g, '_').replace(/^_|_$/g, '').slice(0, 28) || 'item';
export const BUS: Record<string, string> = { i2c: 'I2C port', modbus: 'RS-485 (Modbus)', analog: 'Analog sensor port', digital: 'Switch on a sensor port', pulse: 'Pulse on a sensor port', onewire: '1-Wire on a sensor port', dht: 'DHT on a sensor port', lorawan: 'LoRaWAN', ble: 'Bluetooth', push: 'Wi-Fi' };
export const connText = (bus: string, c: any) => bus === 'i2c' ? `I2C port ${c.port + 1}, address 0x${(c.addr || 0).toString(16).toUpperCase()}` : bus === 'modbus' ? `RS-485 bus ${c.port + 1}, address ${c.addr}` : ['lorawan', 'ble', 'push'].includes(bus) ? `${BUS[bus]} ${c.dev}` : `Sensor port ${c.port + 1}`;
