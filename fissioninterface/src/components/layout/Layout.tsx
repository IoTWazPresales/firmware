// src/layout/Layout.tsx

import React, { FC, useState, useEffect } from 'react';
import { useLocation } from 'react-router-dom';
import { Alert, Box, Button, Toolbar } from '@mui/material';

import { post } from '../../lib/api';
import { useAction, useStore } from '../../lib/store';
import LayoutDrawer from './LayoutDrawer';
import LayoutAppBar from './LayoutAppBar';
import { LayoutContext } from './context';

export const DRAWER_WIDTH = 280;

interface Props {
  children: React.ReactNode;
  onSignOut: () => void;
}

const Layout: FC<Props> = ({ children, onSignOut }) => {
  const [mobileOpen, setMobileOpen]         = useState(false);
  const [title, setTitle]                   = useState('NeuroGrow Control');
  const { pathname }                        = useLocation();
  const { state, offline, role }            = useStore();
  const { run }                             = useAction();

  // Close drawer on every route change
  useEffect(() => setMobileOpen(false), [pathname]);

  return (
    <LayoutContext.Provider value={{ title, setTitle }}>
      {/* Top AppBar */}
      <LayoutAppBar
        title={title}
        onToggleDrawer={() => setMobileOpen(o => !o)}
        onSignOut={onSignOut}
      />

      {/* Side Drawer */}
      <LayoutDrawer
        mobileOpen={mobileOpen}
        onClose={() => setMobileOpen(false)}
      />

      {/* Main Content */}
      <Box
        component="main"
        sx={{
          ml: { xs: 0, md: `${DRAWER_WIDTH}px` },
          p: 2,
        }}
      >
        <Toolbar />
        {offline && <Alert severity="error" sx={{ mb: 2 }}>{offline} The numbers below may be old.</Alert>}
        {state.safeMode && (
          <Alert severity="error" sx={{ mb: 2 }} action={role === 'admin' ? <Button color="inherit" size="small" onClick={() => run(() => post('resume'), 'Automations are running again')}>Resume</Button> : undefined}>
            The controller restarted too often, so all automations are paused and outputs are off. Check the wiring before you resume.
          </Alert>
        )}
        {children}
      </Box>

    </LayoutContext.Provider>
  );
};

export default Layout;
