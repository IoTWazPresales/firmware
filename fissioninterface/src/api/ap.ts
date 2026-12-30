import { get, post } from '../lib/api';
import { APNetworkStatus, APSettings, APStatus } from '../types';

const settings = (a: any): APSettings => ({
  provision_mode: a.mode, ssid: a.ssid, password: a.password, channel: a.channel, ssid_hidden: a.hidden, max_clients: a.maxClients,
  local_ip: a.ip, gateway_ip: a.gateway, subnet_mask: a.mask,
});

export async function readAPStatus(): Promise<{ data: APStatus }> {
  const s = (await get('ap')).status;
  return { data: { status: s.leaving ? APNetworkStatus.LINGERING : s.active ? APNetworkStatus.ACTIVE : APNetworkStatus.INACTIVE, ip_address: s.ip, mac_address: s.mac, station_num: s.clients } };
}

export async function readAPSettings(): Promise<{ data: APSettings }> {
  return { data: settings(await get('ap')) };
}

export async function updateAPSettings(a: APSettings): Promise<{ data: APSettings }> {
  return { data: settings(await post('ap', { mode: Number(a.provision_mode), ssid: a.ssid, password: a.password, channel: Number(a.channel), hidden: a.ssid_hidden, maxClients: Number(a.max_clients), ip: a.local_ip, gateway: a.gateway_ip, mask: a.subnet_mask })) };
}
