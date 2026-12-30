import { get, getToken, post } from '../lib/api';
import { EspPlatform, OTASettings, SystemStatus } from '../types';

class SystemService {
    // The timeout is used while waiting for a restart
    public async readSystemStatus(timeout?: number): Promise<SystemStatus> {
        const ask = get('state');
        const s = (await (timeout ? Promise.race([ask, new Promise<never>((_, no) => setTimeout(() => no(new Error('No answer')), timeout))]) : ask)).system ?? {};
        return {
            esp_platform: EspPlatform.ESP32, chip: s.chip, board: s.board, version: s.version, reset_reason: s.resetReason,
            sdk_version: s.sdk ?? '', cpu_freq_mhz: s.cpuMhz ?? 0, free_heap: s.freeHeap ?? 0, max_alloc_heap: s.maxAlloc ?? 0,
            psram_size: s.psram ?? 0, free_psram: s.freePsram ?? 0, sketch_size: s.sketchSize ?? 0, free_sketch_space: s.sketchFree ?? 0,
            flash_chip_size: s.flashSize ?? 0, flash_chip_speed: s.flashSpeed ?? 0, fs_used: s.storage?.used ?? 0, fs_total: s.storage?.total ?? 0,
        };
    }

    public async restart(): Promise<void> {
        await post('restart');
    }

    public async factoryReset(): Promise<void> {
        await post('factory-reset', { confirm: 'erase' });
    }

    public async readOTASettings(): Promise<OTASettings> {
        return get('ota');
    }

    public async updateOTASettings(o: OTASettings): Promise<OTASettings> {
        return post('ota', o);
    }

    public uploadFirmware(file: File, onProgress: (percent: number) => void): Promise<void> {
        if (window.neurogrowTransport) return Promise.reject(new Error("The board simulator already runs the newest firmware. Uploading works on a real board."));
        return new Promise((resolve, reject) => {
            const x = new XMLHttpRequest();
            x.open('POST', '/api/v1/firmware');
            x.setRequestHeader('Authorization', 'Bearer ' + getToken());
            x.setRequestHeader('Content-Type', 'application/octet-stream');
            x.upload.onprogress = (e) => onProgress((e.loaded / e.total) * 100);
            x.onerror = () => reject(new Error('The connection broke. The old version is still running.'));
            x.onload = () => {
                let error = '';
                try { error = JSON.parse(x.responseText).error; } catch { /* no text */ }
                x.status === 200 ? resolve() : reject(new Error(error || 'The update was refused.'));
            };
            x.send(file);
        });
    }
}

const systemService = new SystemService();

export default systemService;
