import { Lamp, State } from './types';

// Colours a light can dim separately, and the mixes the board knows (the same numbers as in ng_controller.cpp)
export const COLOURS = [
  { value: 'white', label: 'White', hex: '#f3efe2' }, { value: 'warm', label: 'Warm white', hex: '#ffd08a' }, { value: 'cool', label: 'Cool white', hex: '#d6e8ff' },
  { value: 'red', label: 'Deep red', hex: '#e5383b' }, { value: 'blue', label: 'Blue', hex: '#3a6df0' }, { value: 'green', label: 'Green', hex: '#3fae5a' },
  { value: 'farred', label: 'Far red', hex: '#8c1c2b' }, { value: 'uv', label: 'UV', hex: '#8a4fd3' },
];
export const colour = (c: string) => COLOURS.find((x) => x.value === c) ?? COLOURS[0];
const mix = (white: number, warm: number, cool: number, red: number, blue: number, green: number, farred: number, uv: number): Record<string, number> => ({ white, warm, cool, red, blue, green, farred, uv });
export const MIXES: Record<string, { label: string; note: string; parts?: Record<string, number> }> = {
  stage: { label: 'Follow the crop stage', note: 'Changes by itself from seedling to leaves to flowers' },
  seedling: { label: 'Seedling', note: 'Gentle, more blue', parts: mix(0.5, 0.3, 0.5, 0.3, 0.5, 0.3, 0, 0) },
  veg: { label: 'Leaf growth', note: 'Full blue, less red', parts: mix(1, 0.6, 1, 0.6, 1, 0.5, 0.1, 0) },
  flower: { label: 'Flower and fruit', note: 'Full red, some far red', parts: mix(1, 1, 0.6, 1, 0.5, 0.4, 0.4, 0.2) },
  full: { label: 'Everything at full power', note: 'All colours at their highest', parts: mix(1, 1, 1, 1, 1, 1, 1, 1) },
  own: { label: 'My own mix', note: 'Set every colour yourself' },
};
export const percent = (v: number) => Math.round(v * 100) + '%';
export const mixText = (lamps: Lamp[], parts: Record<string, number>) => lamps.map((l) => `${colour(l.colour).label} ${percent((parts[l.colour] ?? 0) * l.most)}`).join(', ');
// The light that uses this connector as one of its colours
export const lampOn = (s: State, ch: number) => s.outputs.find((o) => o.lamps?.some((l) => l.ch === ch));
