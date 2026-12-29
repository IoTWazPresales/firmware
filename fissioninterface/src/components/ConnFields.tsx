import React, { FC } from 'react';
import { Driver, Conn } from '../lib/types';
import { useStore } from '../lib/store';
import { Num, Pick, Row, Text } from './ui';

export const isWireless = (bus: string) => ['lorawan', 'ble', 'push'].includes(bus);
export const ConnFields: FC<{ driver: Partial<Driver>; conn: Conn; onChange: (c: Conn) => void }> = ({ driver, conn, onChange }) => {
  const { state } = useStore();
  const bus = driver.bus || '';
  const p = state.system?.ports ?? {};
  const n = bus === 'i2c' ? p.i2c ?? 4 : bus === 'modbus' ? p.modbus ?? 2 : p.sensor ?? 5;
  if (isWireless(bus)) return <Text label={bus === 'lorawan' ? 'DevEUI' : bus === 'ble' ? 'Bluetooth address' : 'Device name'} value={conn.dev ?? ''} onChange={dev => onChange({ ...conn, dev: dev.trim() })} help={bus === 'push' ? 'Letters, digits, - and _. The device uses this name when it sends.' : 'Printed on the sensor or its box.'} />;
  const addrs = driver.addresses ?? [];
  return <Row>
    <Pick label={bus === 'i2c' ? 'I2C port' : bus === 'modbus' ? 'RS-485 bus' : 'Sensor port'} value={String(conn.port ?? 0)} onChange={v => onChange({ ...conn, port: Number(v) })} options={Array.from({ length: n }, (_, i) => ({ value: String(i), label: `${bus === 'i2c' ? 'I2C port' : bus === 'modbus' ? 'RS-485 bus' : 'Sensor port'} ${i + 1}` }))} />
    {bus === 'i2c' && (addrs.length ? <Pick label="Address" value={String(conn.addr || addrs[0])} onChange={v => onChange({ ...conn, addr: Number(v) })} options={addrs.map(a => ({ value: String(a), label: '0x' + a.toString(16).toUpperCase() }))} /> : null)}
    {bus === 'modbus' && <Num label="Address" value={conn.addr ?? addrs[0] ?? 1} onChange={v => onChange({ ...conn, addr: v ?? 1 })} min={1} max={247} />}
    {bus === 'modbus' && <Pick label="Speed" value={String(conn.baud ?? 0)} onChange={v => onChange({ ...conn, baud: Number(v) })} options={[{ value: '0', label: `Normal for this type (${driver.baud ?? 9600})` }, ...[2400, 4800, 9600, 19200, 38400, 115200].map(b => ({ value: String(b), label: b + ' baud' }))]} />}
  </Row>;
};
