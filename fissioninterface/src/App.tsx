import React, { FC, useCallback, useEffect, useState } from 'react';
import { HashRouter, MemoryRouter, Navigate, NavLink, Route, Routes, useLocation, useNavigate } from 'react-router-dom';
import { SnackbarProvider } from 'notistack';
import { AppBar, Badge, Box, Button, CircularProgress, Drawer, IconButton, List, ListItemButton, ListItemIcon, ListItemText, Stack, Toolbar, Typography, useMediaQuery, useTheme } from '@mui/material';
import MenuIcon from '@mui/icons-material/Menu';
import HomeIcon from '@mui/icons-material/DashboardOutlined';
import SensorsIcon from '@mui/icons-material/Sensors';
import PowerIcon from '@mui/icons-material/PowerOutlined';
import RuleIcon from '@mui/icons-material/AutoModeOutlined';
import CropIcon from '@mui/icons-material/GrassOutlined';
import ChartIcon from '@mui/icons-material/ShowChart';
import BellIcon from '@mui/icons-material/NotificationsNone';
import GearIcon from '@mui/icons-material/SettingsOutlined';
import ThemeIcon from '@mui/icons-material/Brightness6Outlined';
import { ThemeProvider, useThemeMode } from './contexts/ThemeContext';
import CustomTheme from './CustomTheme';
import { call, get, setToken, whenSignedOut } from './lib/api';
import { StoreProvider, useStore } from './lib/store';
import { Note } from './components/ui';
import Login from './pages/Login';
import Overview from './pages/Overview';
import AreaPage from './pages/AreaPage';
import Sensors from './pages/Sensors';
import Outputs from './pages/Outputs';
import Rules from './pages/Rules';
import Crops from './pages/Crops';
import History from './pages/History';
import Activity from './pages/Activity';
import System from './pages/System';

const NAV: [string, string, JSX.Element][] = [
  ['/', 'Overview', <HomeIcon />], ['/sensors', 'Sensors', <SensorsIcon />], ['/outputs', 'Outputs', <PowerIcon />], ['/automations', 'Automations', <RuleIcon />],
  ['/crops', 'Crops', <CropIcon />], ['/history', 'History', <ChartIcon />], ['/activity', 'Alerts and log', <BellIcon />], ['/system', 'System', <GearIcon />],
];

const Shell: FC<{ signOut: () => void }> = ({ signOut }) => {
  const { state, offline, user, role } = useStore();
  const [open, setOpen] = useState(false);
  const wide = useMediaQuery(useTheme().breakpoints.up('md'));
  const { toggleTheme } = useThemeMode();
  const loc = useLocation();
  const go = useNavigate();
  useEffect(() => { if (window.neurogrowSim) window.neurogrowSim.go = go; }, [go]);
  useEffect(() => { setOpen(false); window.scrollTo(0, 0); }, [loc.pathname]);
  const waiting = state.alerts.filter(a => !a.acked && a.severity !== 'info').length;
  const menu = (
    <Box sx={{ width: 232, display: 'flex', flexDirection: 'column', height: '100%' }}>
      <Box sx={{ px: 2.5, py: 2 }}><Typography sx={{ fontWeight: 700, fontSize: 18 }} color="text.primary">NeuroGrow</Typography><Typography variant="body2" color="text.secondary" noWrap>{state.name}</Typography></Box>
      <List component="nav" sx={{ flex: 1 }}>
        {NAV.map(([to, label, icon]) => (
          <ListItemButton key={to} component={NavLink} to={to} end={to === '/'} sx={{ mx: 1, borderRadius: 1.5, color: 'text.secondary', '&.active': { bgcolor: 'action.selected', color: 'primary.main' }, '& .MuiListItemIcon-root': { color: 'inherit', minWidth: 40 } }}>
            <ListItemIcon>{to === '/activity' ? <Badge badgeContent={waiting} color="error">{icon}</Badge> : icon}</ListItemIcon><ListItemText primary={label} primaryTypographyProps={{ color: 'inherit' }} />
          </ListItemButton>))}
      </List>
      <Box sx={{ p: 2 }}><Typography variant="body2" color="text.secondary">Signed in as {user} ({role})</Typography><Button size="small" onClick={signOut} sx={{ ml: -0.5 }}>Sign out</Button></Box>
    </Box>
  );
  return (
    <Box sx={{ display: 'flex' }}>
      <Drawer variant={wide ? 'permanent' : 'temporary'} open={wide || open} onClose={() => setOpen(false)} sx={{ width: wide ? 232 : 0, flexShrink: 0 }}>{menu}</Drawer>
      <Box sx={{ flex: 1, minWidth: 0 }}>
        <AppBar position="sticky" color="default" elevation={0}><Toolbar variant="dense" sx={{ gap: 1 }}>
          {!wide && <IconButton onClick={() => setOpen(true)} aria-label="Open the menu" edge="start"><Badge variant="dot" color="error" invisible={!waiting}><MenuIcon /></Badge></IconButton>}
          <Typography variant="body2" color="text.secondary" sx={{ flex: 1 }}>{state.local ? 'Controller time ' + state.local.slice(11) : 'The clock is not set'}</Typography>
          <IconButton onClick={toggleTheme} aria-label="Change the colour theme"><ThemeIcon /></IconButton>
        </Toolbar></AppBar>
        <Box component="main" sx={{ p: { xs: 2, sm: 3 } }}>
          <Stack gap={1} sx={{ maxWidth: 1200, mx: 'auto', mb: offline || state.safeMode ? 2 : 0 }}>
            {offline && <Note severity="error">{offline} The numbers below may be old.</Note>}
            {state.safeMode && <Note severity="error">The controller restarted too often, so all automations are paused and outputs are off. Check the wiring, then resume from the System page.</Note>}
          </Stack>
          <Routes>
            <Route path="/" element={<Overview />} /><Route path="/areas/:id" element={<AreaPage />} /><Route path="/sensors" element={<Sensors />} /><Route path="/outputs" element={<Outputs />} />
            <Route path="/automations" element={<Rules />} /><Route path="/crops" element={<Crops />} /><Route path="/history" element={<History />} /><Route path="/activity" element={<Activity />} /><Route path="/system" element={<System />} />
            <Route path="*" element={<Navigate to="/" replace />} />
          </Routes>
        </Box>
      </Box>
    </Box>
  );
};

const Loading = () => <Box sx={{ display: 'grid', placeItems: 'center', minHeight: '100vh' }}><CircularProgress aria-label="Loading" /></Box>;

const Gate: FC = () => {
  const [hello, setHello] = useState<any>(null);
  const [error, setError] = useState('');
  const check = useCallback(async () => { try { setHello(await get('hello')); setError(''); } catch (e: any) { setError(e.message); } }, []);
  useEffect(() => { whenSignedOut(() => { setToken(''); check(); }); check(); }, [check]);
  useEffect(() => { if (!error) return; const t = setInterval(check, 3000); return () => clearInterval(t); }, [error, check]);
  if (error && !hello) return <Box sx={{ p: 3 }}><Note severity="error">{error} Trying again.</Note></Box>;
  if (!hello) return <Loading />;
  if (!hello.signedIn) return <Login name={hello.name} setup={hello.needsSetup} onDone={check} />;
  return <StoreProvider role={hello.role} user={hello.user} loading={<Loading />}><Shell signOut={async () => { await call('POST', 'logout').catch(() => {}); setToken(''); check(); }} /></StoreProvider>;
};

// The simulator page may not own the address bar
const Router = document.getElementById('sim-wait') ? MemoryRouter : HashRouter;
const App: FC = () => (
  <ThemeProvider><CustomTheme><SnackbarProvider maxSnack={3} anchorOrigin={{ vertical: 'bottom', horizontal: 'center' }}><Router><Gate /></Router></SnackbarProvider></CustomTheme></ThemeProvider>
);
export default App;
