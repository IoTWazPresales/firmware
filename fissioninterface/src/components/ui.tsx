import React, { FC, ReactNode } from 'react';
import { Alert, Box, Button, Checkbox, Dialog, DialogActions, DialogContent, DialogTitle, FormControlLabel, FormHelperText, ListItemText, MenuItem, Paper, Stack, TextField, Typography, useMediaQuery, useTheme } from '@mui/material';

import { useLayoutTitle } from './layout';

// The page name goes in the top bar, as on the other pages
export const Page: FC<{ title: string; action?: ReactNode; children: ReactNode; intro?: string }> = ({ title, action, intro, children }) => {
  useLayoutTitle(title);
  return (
    <Box sx={{ m: { xs: 0, sm: 2 } }}>
      {(action || intro) && (
        <Stack direction="row" alignItems="center" justifyContent="space-between" flexWrap="wrap" gap={1} sx={{ mb: 2 }}>
          <Typography color="text.secondary" sx={{ maxWidth: '65ch' }}>{intro}</Typography>{action}
        </Stack>
      )}
      {children}
    </Box>
  );
};
export const Head: FC<{ children: ReactNode }> = ({ children }) => <Typography variant="h6" component="h2" sx={{ fontWeight: 600, mt: 3, mb: 1 }}>{children}</Typography>;
export const Panel: FC<{ children: ReactNode; sx?: any; onClick?: () => void }> = ({ children, sx, onClick }) => (
  <Paper onClick={onClick} sx={{ p: 2, borderRadius: 2, boxShadow: 2, cursor: onClick ? 'pointer' : 'default', ...sx }}>{children}</Paper>
);
export const Grid: FC<{ min?: number; children: ReactNode }> = ({ min = 300, children }) => (
  <Box sx={{ display: 'grid', gap: 2, gridTemplateColumns: `repeat(auto-fill, minmax(min(100%, ${min}px), 1fr))` }}>{children}</Box>
);
export const Empty: FC<{ title: string; text: string; action?: ReactNode }> = ({ title, text, action }) => (
  <Panel sx={{ textAlign: 'center', py: 6 }}><Typography sx={{ fontWeight: 600 }} color="text.primary">{title}</Typography><Typography color="text.secondary" sx={{ mb: 2, mx: 'auto', maxWidth: '50ch' }}>{text}</Typography>{action}</Panel>
);
const tone: Record<string, string> = { good: 'success.main', warn: 'warning.main', bad: 'error.main', idle: 'text.disabled', info: 'primary.main' };
export const Dot: FC<{ tone: string; label: string }> = ({ tone: t, label }) => (
  <Stack direction="row" alignItems="center" gap={0.75} component="span" sx={{ display: 'inline-flex' }}>
    <Box component="span" sx={{ width: 9, height: 9, borderRadius: '50%', bgcolor: tone[t], flexShrink: 0 }} /><Typography component="span" variant="body2" color="text.secondary">{label}</Typography>
  </Stack>
);
export const Num: FC<{ label: string; value: number | null | undefined; onChange: (v: number | null) => void; unit?: string; help?: string; min?: number; max?: number; step?: number; disabled?: boolean }> = ({ label, value, onChange, unit, help, min, max, step, disabled }) => (
  <TextField label={unit ? `${label} (${unit})` : label} type="number" size="small" fullWidth disabled={disabled} value={value ?? ''} helperText={help} inputProps={{ min, max, step: step ?? 'any', inputMode: 'decimal' }}
    onChange={e => onChange(e.target.value === '' ? null : Number(e.target.value))} />
);
export const Text: FC<{ label: string; value: string; onChange: (v: string) => void; help?: string; placeholder?: string; multiline?: boolean; type?: string; mono?: boolean; autoComplete?: string }> = ({ label, value, onChange, help, multiline, mono, ...p }) => (
  <TextField label={label} size="small" fullWidth value={value} helperText={help} multiline={multiline} minRows={multiline ? 4 : undefined} maxRows={16} {...p} InputLabelProps={p.type === 'time' ? { shrink: true } : undefined}
    inputProps={mono ? { style: { fontFamily: 'ui-monospace, monospace', fontSize: 13 }, spellCheck: false } : undefined} onChange={e => onChange(e.target.value)} />
);
export type Opt = { value: string; label: string; note?: string };
export const Pick: FC<{ label: string; value: string; onChange: (v: string) => void; options: Opt[]; help?: string }> = ({ label, value, onChange, options, help }) => (
  <TextField select label={label} size="small" fullWidth value={options.some(o => o.value === value) ? value : ''} helperText={help} onChange={e => onChange(e.target.value)}
    SelectProps={{ renderValue: v => options.find(o => o.value === v)?.label }}>
    {options.map(o => <MenuItem key={o.value} value={o.value} sx={{ whiteSpace: 'normal' }}><ListItemText primary={o.label} secondary={o.note} /></MenuItem>)}
  </TextField>
);
export const PickMany: FC<{ label: string; value: string[]; onChange: (v: string[]) => void; options: Opt[]; help?: string }> = ({ label, value, onChange, options, help }) => (
  <Box><Typography variant="body2" color="text.secondary">{label}</Typography>
    {options.length ? options.map(o => <FormControlLabel key={o.value} label={o.label} control={<Checkbox size="small" checked={value.includes(o.value)} onChange={e => onChange(e.target.checked ? [...value, o.value] : value.filter(x => x !== o.value))} />} />) : <Typography variant="body2" color="text.disabled">None yet</Typography>}
    {help && <FormHelperText>{help}</FormHelperText>}</Box>
);
export const Choice: FC<{ title: string; text: string; onClick: () => void; selected?: boolean }> = ({ title, text, onClick, selected }) => (
  <Box component="button" type="button" onClick={onClick} sx={{ textAlign: 'left', font: 'inherit', color: 'text.primary', bgcolor: selected ? 'action.selected' : 'transparent', p: 1.5, borderRadius: 1.5, border: 1, borderColor: selected ? 'primary.main' : 'divider', cursor: 'pointer', width: '100%', '&:hover': { borderColor: 'primary.main' }, '&:focus-visible': { outline: '2px solid', outlineColor: 'primary.main', outlineOffset: 2 } }}>
    <Typography component="span" sx={{ display: 'block', fontWeight: 600 }} color="text.primary">{title}</Typography><Typography component="span" variant="body2" color="text.secondary">{text}</Typography>
  </Box>
);
export const Sheet: FC<{ open: boolean; title: string; onClose: () => void; children: ReactNode; actions?: ReactNode; wide?: boolean }> = ({ open, title, onClose, children, actions, wide }) => {
  const small = useMediaQuery(useTheme().breakpoints.down('sm'));
  return (
    <Dialog open={open} onClose={onClose} fullWidth maxWidth={wide ? 'md' : 'sm'} fullScreen={small}>
      <DialogTitle>{title}</DialogTitle>
      <DialogContent><Stack gap={2} sx={{ pt: 1 }}>{children}</Stack></DialogContent>
      <DialogActions sx={{ px: 3, pb: 2, flexWrap: 'wrap' }}>{actions}</DialogActions>
    </Dialog>
  );
};
export const Confirm: FC<{ open: boolean; title: string; text: string; yes: string; onYes: () => void; onClose: () => void }> = ({ open, title, text, yes, onYes, onClose }) => (
  <Dialog open={open} onClose={onClose}><DialogTitle>{title}</DialogTitle><DialogContent><Typography>{text}</Typography></DialogContent>
    <DialogActions><Button onClick={onClose}>Cancel</Button><Button color="error" variant="contained" onClick={() => { onClose(); onYes(); }}>{yes}</Button></DialogActions></Dialog>
);
export const Note: FC<{ children: ReactNode; severity?: 'info' | 'warning' | 'error' | 'success' }> = ({ children, severity = 'info' }) => <Alert severity={severity} variant="outlined">{children}</Alert>;
export const Row: FC<{ children: ReactNode }> = ({ children }) => <Stack direction={{ xs: 'column', sm: 'row' }} gap={2} alignItems="flex-start">{children}</Stack>;
