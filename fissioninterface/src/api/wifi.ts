import { get, post } from '../lib/api';
import { WiFiEncryptionType, WiFiNetworkList, WiFiSettings, WiFiStatus } from '../types';

// Translates between the pages and the controller's /api/v1/wifi
const settings = (w: any): WiFiSettings => ({
    ssid: w.ssid ?? '', password: '', hostname: w.host ?? 'neurogrow', static_ip_config: !!w.ip,
    local_ip: w.ip, gateway_ip: w.gateway, subnet_mask: w.mask, dns_ip_1: w.dns, dns_ip_2: w.dns2,
});

class WiFiService {
    public async readWiFiStatus(): Promise<WiFiStatus> {
        const s = (await get('wifi')).status;
        return { status: s.state, local_ip: s.ip ?? '', mac_address: s.mac ?? '', rssi: s.rssi ?? 0, ssid: s.ssid ?? '', bssid: s.bssid ?? '', channel: s.channel ?? 0, subnet_mask: s.mask ?? '', gateway_ip: s.gateway ?? '', dns_ip_1: s.dns ?? '', dns_ip_2: s.dns2 && s.dns2 !== '0.0.0.0' ? s.dns2 : '' };
    }

    public async scanNetworks(): Promise<void> {
        await get('wifi/scan?start=1');
    }

    public async listNetworks(): Promise<WiFiNetworkList & { scanning?: boolean; scanned?: boolean }> {
        const r = await get('wifi/scan');
        return {
            scanning: r.running, scanned: r.scanned,
            networks: (r.networks ?? []).map((n: any) => ({ ssid: n.ssid, rssi: n.rssi, bssid: n.bssid ?? n.ssid, channel: n.channel ?? 0, encryption_type: n.security ?? (n.open ? WiFiEncryptionType.WIFI_AUTH_OPEN : WiFiEncryptionType.WIFI_AUTH_WPA_WPA2_PSK), status: 0 })),
        };
    }

    public async readWiFiSettings(): Promise<WiFiSettings> {
        return settings(await get('wifi'));
    }

    public async updateWiFiSettings(s: WiFiSettings): Promise<WiFiSettings> {
        const fixed = s.static_ip_config ? { ip: s.local_ip, gateway: s.gateway_ip, mask: s.subnet_mask, dns: s.dns_ip_1 ?? '', dns2: s.dns_ip_2 ?? '' } : {};
        // An empty password keeps the stored one when the network stays the same
        return settings(await post('wifi', { ssid: s.ssid, ...(s.password ? { password: s.password } : {}), host: s.hostname, ...fixed }));
    }
}

const wifiService = new WiFiService();

export default wifiService;
