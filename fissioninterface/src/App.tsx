import React, { FC, RefObject, useCallback, useEffect, useState } from 'react';
import { SnackbarProvider } from 'notistack';
import { Box, IconButton } from '@mui/material';
import CloseIcon from '@mui/icons-material/Close';
import { ThemeProvider } from './contexts/ThemeContext';
import { ConnectionProvider } from './contexts/ConnectionContext';
import CustomTheme from './CustomTheme';
import AppRouting from './AppRouting';
import { FormLoader, LoadingSpinner } from './components';
import Login from './pages/Login';
import { get, post, setToken, whenSignedOut } from './lib/api';
import { StoreProvider } from './lib/store';

// Asks the controller who is signed in, then shows the interface or the sign-in form
const Gate: FC = () => {
  const [hello, setHello] = useState<any>(null);
  const [error, setError] = useState('');

  const check = useCallback(async () => {
    try {
      setHello(await get('hello'));
      setError('');
    } catch (e: any) {
      setError(e.message);
    }
  }, []);

  useEffect(() => {
    whenSignedOut(() => { setToken(''); check(); });
    check();
  }, [check]);

  useEffect(() => {
    if (!error) return;
    const timer = setInterval(check, 3000);
    return () => clearInterval(timer);
  }, [error, check]);

  const signOut = async () => {
    await post('logout').catch(() => {});
    setToken('');
    check();
  };

  if (error && !hello) return <Box p={2}><FormLoader errorMessage={error} onRetry={check} /></Box>;
  if (!hello) return <LoadingSpinner height="100vh" />;
  if (!hello.signedIn) return <Login name={hello.name} setup={hello.needsSetup} onDone={check} />;
  return (
    <StoreProvider role={hello.role} user={hello.user} loading={<LoadingSpinner height="100vh" />}>
      <AppRouting onSignOut={signOut} />
    </StoreProvider>
  );
};

const App: FC = () => {
  const notistackRef: RefObject<any> = React.createRef();

  const onClickDismiss = (key: string | number | undefined) => () => {
    notistackRef.current?.closeSnackbar(key);
  };

  return (
    <ThemeProvider>
      <ConnectionProvider>
        <CustomTheme>
          <SnackbarProvider
            maxSnack={3}
            anchorOrigin={{ vertical: 'bottom', horizontal: 'left' }}
            ref={notistackRef}
            action={(key) => (
              <IconButton onClick={onClickDismiss(key)} size="small">
                <CloseIcon />
              </IconButton>
            )}
          >
            <Gate />
          </SnackbarProvider>
        </CustomTheme>
      </ConnectionProvider>
    </ThemeProvider>
  );
};

export default App;
