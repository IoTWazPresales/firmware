import { get, post } from '../lib/api';
import { TIME_ZONES } from '../framework/ntp/TZ';
import { NTPSettings, NTPStatus, NTPSyncStatus, Time } from '../types';

// The zone chosen when the account was made comes without a city: show one that has the same clock
const city = (label: string, tz: string) => (TIME_ZONES[label] === tz ? label : TIME_ZONES['Africa/Johannesburg'] === tz ? 'Africa/Johannesburg' : Object.keys(TIME_ZONES).find((z) => TIME_ZONES[z] === tz) || label);
const settings = (n: any): NTPSettings => ({ enabled: n.enabled, server: n.server, tz_label: city(n.tzLabel, n.tz), tz_format: n.tz });

export async function readNTPStatus(): Promise<{ data: NTPStatus }> {
  const n = await get('ntp');
  return { data: { status: n.status.active ? NTPSyncStatus.NTP_ACTIVE : NTPSyncStatus.NTP_INACTIVE, utc_time: n.status.utc, local_time: n.status.local, server: n.server, uptime: n.status.uptime } };
}

export async function readNTPSettings(): Promise<{ data: NTPSettings }> {
  return { data: settings(await get('ntp')) };
}

export async function updateNTPSettings(n: NTPSettings): Promise<{ data: NTPSettings }> {
  return { data: settings(await post('ntp', { enabled: n.enabled, server: n.server, tzLabel: n.tz_label, tz: n.tz_format })) };
}

export async function updateTime(time: Time): Promise<{ data: Time }> {
  await post('time', { epoch: Math.floor(new Date(time.local_time).getTime() / 1000) });
  return { data: time };
}
