import { Output, Rule, State } from './types';
import { qLabel, qUnit } from './format';

// What the Control Panel and its wizard need to know about devices, connectors and measurements

export interface Slot { key: string; node: string; ch: number; label: string; pin: string; signal?: boolean }
export const slotKey = (node: string, ch: number) => `${node || 'board'}:${ch}`;

// Every connector that can switch something: the board's own, then the wireless relays. 0-10 V dimmers only set brightness
export const allSlots = (s: State): { board: Slot[]; wireless: Slot[] } => ({
  board: s.board.connectors.map((name, ch) => {
    const place = s.board.outputPlaces?.[ch];
    return { key: slotKey('', ch), node: '', ch, label: place?.plug || name, pin: place?.pin || name, signal: place?.signal };
  }).filter((x) => s.board.outputPlaces?.[x.ch]?.present !== false),
  wireless: s.nodes.flatMap((n) => Array.from({ length: n.channels }, (_, ch) => ({ key: slotKey(n.id, ch), node: n.id, ch, label: n.name, pin: `Relay ${ch + 1}` }))),
});

export const DEVICE_TYPES = [
  { value: 'pump', label: 'Water Pump', icon: '💧' },
  { value: 'valve', label: 'Water Valve', icon: '🚰' },
  { value: 'fan', label: 'Extractor / Intake Fan', icon: '🌀' },
  { value: 'light', label: 'Grow Lights', icon: '💡' },
  { value: 'heater', label: 'Heater', icon: '🔥' },
  { value: 'cooler', label: 'Air Conditioner / Cooler', icon: '❄️' },
  { value: 'humidifier', label: 'Humidifier', icon: '🌫️' },
  { value: 'dehumidifier', label: 'Dehumidifier', icon: '🏜️' },
  { value: 'doser', label: 'Dosing Pump', icon: '🧪' },
  { value: 'other', label: 'Something else', icon: '🔌' },
];
export const deviceLabel = (type: string) => DEVICE_TYPES.find((d) => d.value === type)?.label ?? type;

// A pump starts when the value is too low, a fan when it is too high
export const startsLow = (type: string) => !['fan', 'cooler', 'dehumidifier'].includes(type);

// The value is "area|quantity" or "|sensor.value" for a sensor without an area
export interface Parameter { id: string; label: string; unit: string; quantity: string }
export const parameters = (s: State): Parameter[] => {
  const skip = ['signal', 'battery', 'battery_v', 'dli'];
  const several = s.areas.length > 1;
  return [
    ...s.areas.flatMap((a) => Object.keys(a.measures).filter((q) => !skip.includes(q)).map((q) => ({ id: `${a.id}|${q}`, label: qLabel(q) + (several ? ` in ${a.name}` : ''), unit: qUnit(q), quantity: q }))),
    ...s.sensors.filter((x) => !x.area).flatMap((x) => x.values.filter((v) => !skip.includes(v.quantity)).map((v) => ({ id: `|${x.id}.${v.id}`, label: `${v.label} of ${x.name}`, unit: v.unit, quantity: v.quantity }))),
  ];
};
export const ruleParameter = (r: Rule) => (r.sensor ? `|${r.sensor}` : `${r.area}|${r.quantity}`);

const MAX: Record<string, number> = { air_temp: 50, soil_temp: 50, water_temp: 50, leaf_temp: 50, co2: 3000, eco2: 3000, ph: 14, soil_ph: 14, ec: 5, soil_ec: 5000, vpd: 3, lux: 100000, par: 2000, tds: 3000, tvoc: 2000, aqi: 5, pressure: 1100, nitrogen: 500, phosphorus: 500, potassium: 500, flow: 50 };
export const scale = (q: string) => {
  const max = MAX[q] ?? 100;
  return { max, step: max <= 14 ? 0.1 : max <= 100 ? 0.5 : max <= 1000 ? 1 : max <= 5000 ? 10 : 500 };
};

// The one rule the slider on the Control Panel shows: a measurement with fixed limits
export const sliderRule = (rules: Rule[], o?: Output) => rules.find((r) => r.output === o?.id && r.type === 'threshold' && !r.block && !r.useTarget && r.on !== null && r.off !== null);

export interface Assignment { deviceType: string; parameter: string; min: number; max: number }
export const activation = (type: string, a: { min: number; max: number }, unit: string, below = startsLow(type)) =>
  below ? `Starts below ${a.min} ${unit}, stops at ${a.max} ${unit}` : `Starts above ${a.max} ${unit}, stops at ${a.min} ${unit}`;
