import React, { FC, useEffect, useRef, useState } from 'react';
import { Box, Typography, useTheme } from '@mui/material';
import { Range } from '../lib/types';
import { num, withUnit } from '../lib/format';

type P = [number, number | null];
const niceStep = (span: number) => { const p = Math.pow(10, Math.floor(Math.log10(span))); const f = span / p; return (f > 5 ? 2 : f > 2 ? 1 : f > 1 ? 0.5 : 0.2) * p; };

// One quantity per chart. The band is the crop target.
export const LineChart: FC<{ quantity: string; points: P[]; from: number; to: number; band?: Range; gapS: number; height?: number }> = ({ quantity, points, from, to, band, gapS, height = 180 }) => {
  const box = useRef<HTMLDivElement>(null);
  const [w, setW] = useState(600);
  const [hover, setHover] = useState<number | null>(null);
  const t = useTheme();
  useEffect(() => { const el = box.current; if (!el) return; const ro = new ResizeObserver(e => setW(e[0].contentRect.width)); ro.observe(el); return () => ro.disconnect(); }, []);
  const vals = points.filter(p => p[1] !== null) as [number, number][];
  if (!vals.length) return <Box ref={box} sx={{ height, display: 'grid', placeItems: 'center' }}><Typography variant="body2" color="text.secondary">No measurements in this period yet</Typography></Box>;
  let lo = Math.min(...vals.map(p => p[1])), hi = Math.max(...vals.map(p => p[1]));
  if (band) { if (band[0] !== null) lo = Math.min(lo, band[0]!); if (band[1] !== null) hi = Math.max(hi, band[1]!); }
  if (hi - lo < 1e-6) { hi += 1; lo -= 1; }
  const step = niceStep((hi - lo) / 3 * 1.2); lo = Math.floor(lo / step) * step; hi = Math.ceil(hi / step) * step;
  const L = 44, R = 8, T = 8, B = 22;
  const x = (s: number) => L + (s - from) / (to - from) * (w - L - R), y = (v: number) => T + (hi - v) / (hi - lo) * (height - T - B);
  let d = '', prev = 0;
  for (const p of vals) { d += (prev && p[0] - prev <= gapS ? 'L' : 'M') + x(p[0]).toFixed(1) + ' ' + y(p[1]).toFixed(1); prev = p[0]; }
  const ticks: number[] = []; for (let v = lo; v <= hi + step / 2; v += step) ticks.push(v);
  const days = (to - from) > 2 * 86400;
  const n = Math.max(2, Math.min(6, Math.floor(w / 110)));
  const times = Array.from({ length: n }, (_, i) => from + (to - from) * (i + 0.5) / n);
  const tl = (s: number) => new Date(s * 1000).toLocaleString([], days ? { month: 'short', day: 'numeric' } : { hour: '2-digit', minute: '2-digit' });
  const h = hover === null ? null : vals[hover];
  const move = (cx: number) => { const r = box.current!.getBoundingClientRect(); const s = from + (cx - r.left - L) / (w - L - R) * (to - from); let b = 0; vals.forEach((p, i) => { if (Math.abs(p[0] - s) < Math.abs(vals[b][0] - s)) b = i; }); setHover(b); };
  const ink = t.palette.text.secondary, line = t.palette.primary.main;
  return (
    <Box ref={box} sx={{ position: 'relative', touchAction: 'pan-y' }} onPointerMove={e => move(e.clientX)} onPointerDown={e => move(e.clientX)} onPointerLeave={() => setHover(null)}>
      <svg width={w} height={height} role="img" aria-label={`${quantity} from ${num(Math.min(...vals.map(p => p[1])))} to ${num(Math.max(...vals.map(p => p[1])))}`} style={{ display: 'block' }}>
        {band && <rect x={L} width={Math.max(0, w - L - R)} y={y(band[1] ?? hi)} height={Math.max(0, y(band[0] ?? lo) - y(band[1] ?? hi))} fill={t.palette.success.main} opacity={0.12} />}
        {ticks.map(v => <g key={v}><line x1={L} x2={w - R} y1={y(v)} y2={y(v)} stroke={t.palette.divider} /><text x={L - 6} y={y(v) + 4} textAnchor="end" fontSize={11} fill={ink}>{num(v)}</text></g>)}
        {times.map(s => <text key={s} x={x(s)} y={height - 5} textAnchor="middle" fontSize={11} fill={ink}>{tl(s)}</text>)}
        <path d={d} fill="none" stroke={line} strokeWidth={2} strokeLinejoin="round" strokeLinecap="round" />
        {h && <g><line x1={x(h[0])} x2={x(h[0])} y1={T} y2={height - B} stroke={ink} strokeWidth={1} /><circle cx={x(h[0])} cy={y(h[1])} r={5} fill={line} stroke={t.palette.background.paper} strokeWidth={2} /></g>}
      </svg>
      {h && <Box sx={{ position: 'absolute', top: 4, left: x(h[0]) > w / 2 ? undefined : x(h[0]) + 10, right: x(h[0]) > w / 2 ? w - x(h[0]) + 10 : undefined, bgcolor: 'background.paper', border: 1, borderColor: 'divider', borderRadius: 1, px: 1, py: 0.5, pointerEvents: 'none' }}>
        <Typography sx={{ fontSize: 14, fontWeight: 600 }} color="text.primary">{withUnit(quantity, h[1])}</Typography><Typography sx={{ fontSize: 12 }} color="text.secondary">{new Date(h[0] * 1000).toLocaleString([], { month: 'short', day: 'numeric', hour: '2-digit', minute: '2-digit' })}</Typography></Box>}
    </Box>
  );
};
