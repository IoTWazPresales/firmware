export type Range = [number | null, number | null];
export interface Conn { port?: number; addr?: number; baud?: number; rom?: string; dev?: string; input?: string }
export interface Area {
  id: string; name: string; crop: string; stage: string; stageName?: string; stageDay?: number; stageDays?: number; autoAdvance: boolean;
  targets: Record<string, Range>; agg: Record<string, string>; leafOffset: number | null; cutoutTemp: number | null;
  measures: Record<string, number | null>; activeTargets: Record<string, Range>; day: boolean;
}
export interface SensorValue { id: string; label: string; quantity: string; unit: string; value: number | null; last?: number; problem?: string }
export interface Sensor {
  id: string; name: string; driver: string; driverName: string; bus: string; area: string; conn: Conn; intervalS: number; staleS: number; enabled: boolean;
  cal: Record<string, [number, number][]>; values: SensorValue[]; status: 'ok' | 'unsteady' | 'lost' | 'error' | 'waiting' | 'disabled'; error?: string; ageS?: number; rssi?: number; autoAdded?: boolean;
}
export interface Lamp { colour: string; ch: number; most: number; now?: number }
export interface Output {
  lamps?: Lamp[]; mix?: string; own?: Record<string, number>; heatDim?: boolean; mixNow?: string;
  id: string; name: string; type: string; node: string; ch: number; areas: string[]; follows: string[]; notWith: string[];
  maxOnS: number; minOnS: number; minOffS: number; dailyMaxS: number; maxAmps: number | null; minAmps: number | null; enabled: boolean;
  on: boolean; level: number; mode: 'auto' | 'on' | 'off'; reason: string; trip: string; manualLeftS?: number; sinceS: number; onTodayS: number; amps: number | null;
  reachable: boolean; dimmable: boolean; connector: string;
}
export interface Rule {
  id: string; name: string; area: string; output: string; type: string; enabled: boolean; block: boolean; level: number; quantity: string; sensor: string; below: boolean;
  on: number | null; off: number | null; useTarget: boolean; onLoss: string; runS: number; everyS: number; maxPerDay: number; start: string; hours: number | null; fadeM: number; dliStop: number | null;
  times: string[]; days: number[]; window?: [string, string]; when: string; conds: { quantity: string; above: boolean; value: number; target?: boolean }[]; active: boolean; status: string; dosesToday: number;
}
export interface AlertItem { key: string; text: string; severity: 'critical' | 'warning' | 'info'; area: string; since: number; acked: boolean }
export interface Stage { id: string; name: string; days: number; lightHours?: number; dli?: number; targets: Record<string, Range> }
export interface Crop { id: string; name: string; group: string; note: string; stages: Stage[]; builtin?: boolean }
export interface DriverField { id: string; label?: string; quantity?: string; unit?: string; at?: number; type?: string; expr?: string; min?: number; max?: number; hidden?: boolean; tag?: string; path?: string }
export interface Driver { id: string; name: string; maker?: string; bus: string; addresses?: number[]; baud?: number; input?: string; format?: string; fport?: number; ble?: any; read?: any[]; init?: any[]; values: DriverField[]; builtin?: boolean }
export interface Found { bus: string; conn: Conn; name: string; sure: boolean; rssi?: number; payload?: string; drivers: string[]; ageS: number }
export interface Scan { running: boolean; note: string; finished: number; i2c: number; modbus: number; ports: number; found: Found[] }
export interface Place { plug: string; pin: string }
export interface OutputPlace extends Place { label: string; dims: boolean; signal: boolean; present: boolean }
export interface State {
  time: number; local?: string; uptimeS: number; name: string; safeMode: boolean; areas: Area[]; sensors: Sensor[]; outputs: Output[]; rules: Rule[]; alerts: AlertItem[];
  board: { i2c: number; modbus: number; ports: number; inputModes?: boolean; connectors: string[]; portPlaces?: Place[]; i2cPlaces?: Place[]; modbusPlaces?: Place[]; outputPlaces?: OutputPlace[] };
  nodes: { id: string; name: string; kind: string; channels: number; host?: string; onUrl?: string; offUrl?: string; online: boolean; ageS?: number; rssi?: number; error?: string }[];
  wireless: { pairing: number; bluetooth: { available: boolean; note?: string }; lorawan: { available: boolean; note?: string; region: string; packets: number; unknown?: string; devices: { devEui: string; name: string; joined: boolean; last: number; rssi?: number; snr?: number }[] } };
  system?: Record<string, any>;
}
