import { Area, Crop, Output, Rule } from './types';
// Sensible starting automations for the outputs of an area, driven by its crop targets.
export const suggestRules = (area: Area, outputs: Output[], rules: Rule[], crop?: Crop): Partial<Rule>[] => {
  const stages = crop?.stages ?? [];
  const has = (q: string) => stages.some(s => s.targets?.[q]) || !!area.targets[q] || !!area.activeTargets[q];
  const lit = stages.some(s => s.lightHours !== undefined);
  const out: Partial<Rule>[] = [];
  for (const o of outputs) {
    if (!o.areas.includes(area.id) || rules.some(r => r.output === o.id && r.area === area.id)) continue;
    const base = { area: area.id, output: o.id, enabled: true, useTarget: true, onLoss: 'off' };
    const th = (name: string, quantity: string, below: boolean, more = {}) => has(quantity) && out.push({ ...base, name, type: 'threshold', quantity, below, ...more });
    if (o.type === 'light' && lit) out.push({ ...base, name: 'Light cycle', type: 'light', start: '06:00' });
    if (o.type === 'pump' || o.type === 'valve') th('Water when dry', 'soil_moisture', true);
    if (o.type === 'fan') { th('Cool with fresh air', 'air_temp', false); th('Vent humid air', 'humidity', false, has('air_temp') ? { conds: [{ quantity: 'air_temp', above: true, value: 0, target: true }] } : {}); }
    if (o.type === 'heater') th('Keep warm', 'air_temp', true);
    if (o.type === 'cooler') th('Keep cool', 'air_temp', false);
    if (o.type === 'humidifier') th('Raise humidity', 'humidity', true);
    if (o.type === 'dehumidifier') th('Lower humidity', 'humidity', false);
    if (o.type === 'doser' && has('ph')) out.push({ ...base, name: 'Lower pH', type: 'dose', quantity: 'ph', below: false, runS: 2, everyS: 900, maxPerDay: 12 });
  }
  return out;
};
export const OUTPUT_TYPES = [
  { value: 'light', label: 'Grow light' }, { value: 'fan', label: 'Fan' }, { value: 'pump', label: 'Water pump' }, { value: 'valve', label: 'Water valve' }, { value: 'heater', label: 'Heater' }, { value: 'cooler', label: 'Air conditioner / cooler' },
  { value: 'humidifier', label: 'Humidifier' }, { value: 'dehumidifier', label: 'Dehumidifier' }, { value: 'doser', label: 'Dosing pump' }, { value: 'other', label: 'Something else' },
];
