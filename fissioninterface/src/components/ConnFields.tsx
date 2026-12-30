import React, { FC } from 'react';
import { Driver, Conn } from '../lib/types';
import { useStore } from '../lib/store';
import { Num, Pick, Row, Text } from './ui';

export const isWireless = (bus: string) => ['lorawan', 'ble', 'push'].includes(bus);
export const INPUTS = [{ value: 'direct', label: 'Up to 3.1 V' }, { value: '0-10v', label: '0-10 V' }, { value: '4-20ma', label: '4-20 mA' }];
const JUMPER: Record<string, string> = { direct: 'Set the jumper at this port to 1-2.', '0-10v': 'Set the jumper at this port to 3-4.', '4-20ma': 'Set two jumpers at this port: 1-2 and 5-6.' };
export const ConnFields: FC<{ driver: Partial<Driver>; conn: Conn; onChange: (c: Conn) => void }> = ({ driver, conn, onChange }) => {
  const { state } = useStore();
  const bus = driver.bus || '';
  const p = state.board;
  const n = bus === 'i2c' ? p.i2c : bus === 'modbus' ? p.modbus : p.ports;
  if (isWireless(bus)) return <Text label={bus === 'lorawan' ? 'DevEUI' : bus === 'ble' ? 'Bluetooth address' : 'Device name'} value={conn.dev ?? ''} onChange={dev => onChange({ ...conn, dev: dev.trim() })} help={bus === 'push' ? 'Letters, digits, - and _. The device uses this name when it sends.' : 'Printed on the sensor or its box.'} />;
  const places = bus === 'i2c' ? p.i2cPlaces : bus === 'modbus' ? p.modbusPlaces : p.portPlaces;
  const addrs = driver.addresses ?? [];
  return <Row>
    <Pick label={bus === 'i2c' ? 'I2C port' : bus === 'modbus' ? 'RS-485 bus' : 'Sensor port'} value={String(conn.port ?? 0)} onChange={v => onChange({ ...conn, port: Number(v) })} options={Array.from({ length: n }, (_, i) => ({ value: String(i), label: `${bus === 'i2c' ? 'I2C port' : bus === 'modbus' ? 'RS-485 bus' : 'Sensor port'} ${i + 1}`, ...(places?.[i]?.plug ? { label: places[i].plug, note: places[i].pin } : {}) }))} />
    {bus === 'i2c' && (addrs.length ? <Pick label="Address" value={String(conn.addr || addrs[0])} onChange={v => onChange({ ...conn, addr: Number(v) })} options={addrs.map(a => ({ value: String(a), label: '0x' + a.toString(16).toUpperCase() }))} /> : null)}
    {bus === 'modbus' && <Num label="Address" value={conn.addr ?? addrs[0] ?? 1} onChange={v => onChange({ ...conn, addr: v ?? 1 })} min={1} max={247} />}
    {bus === 'modbus' && <Pick label="Speed" value={String(conn.baud ?? 0)} onChange={v => onChange({ ...conn, baud: Number(v) })} options={[{ value: '0', label: `Normal for this type (${driver.baud ?? 9600})` }, ...[2400, 4800, 9600, 19200, 38400, 115200].map(b => ({ value: String(b), label: b + ' baud' }))]} />}
    {bus === 'analog' && p.inputModes && <Pick label="Input" value={conn.input || driver.input || 'direct'} onChange={v => onChange({ ...conn, input: v })} options={INPUTS} help={JUMPER[conn.input || driver.input || 'direct']} />}
  </Row>;
};
