import React, { createContext, FC, ReactNode, useCallback, useContext, useEffect, useRef, useState } from 'react';
import { useSnackbar } from 'notistack';
import { get } from './api';
import { Crop, Driver, State } from './types';

interface Store { state: State; offline: string; refresh: () => Promise<void>; crops: Crop[]; drivers: Driver[]; reloadLibrary: () => Promise<void>; role: string; user: string; live: boolean; setLive: (on: boolean) => void }
const Ctx = createContext<Store | null>(null);
export const useStore = () => useContext(Ctx)!;

export const StoreProvider: FC<{ children: ReactNode; role: string; user: string; loading: ReactNode }> = ({ children, role, user, loading }) => {
  const [state, setState] = useState<State | null>(null);
  const [offline, setOffline] = useState('');
  const [crops, setCrops] = useState<Crop[]>([]);
  const [drivers, setDrivers] = useState<Driver[]>([]);
  const [live, setLive] = useState(true);
  const busy = useRef(false);
  const refresh = useCallback(async () => {
    try { setState(await get<State>('state')); setOffline(''); } catch (e: any) { if (e.code !== 401) setOffline(e.message); }
  }, []);
  const reloadLibrary = useCallback(async () => { setDrivers(await get<Driver[]>('drivers')); setCrops(await get<Crop[]>('crops')); }, []);
  useEffect(() => {
    refresh(); reloadLibrary().catch(() => {});
  }, [refresh, reloadLibrary]);
  useEffect(() => {
    if (!live) return;
    const t = setInterval(async () => { if (busy.current || document.hidden) return; busy.current = true; await refresh(); busy.current = false; }, 2000);
    return () => clearInterval(t);
  }, [refresh, live]);
  if (!state) return <>{offline ? <p style={{ padding: 24 }}>{offline}</p> : loading}</>;
  return <Ctx.Provider value={{ state, offline, refresh, crops, drivers, reloadLibrary, role, user, live, setLive }}>{children}</Ctx.Provider>;
};

// Runs an action, shows the controller's own error text, refreshes afterwards
export const useAction = () => {
  const { enqueueSnackbar } = useSnackbar();
  const { refresh } = useStore();
  const [busy, setBusy] = useState(false);
  const run = useCallback(async (f: () => Promise<any>, ok?: string) => {
    setBusy(true);
    try { await f(); if (ok) enqueueSnackbar(ok, { variant: 'success' }); await refresh(); return true; }
    catch (e: any) { enqueueSnackbar(e.message, { variant: 'error' }); return false; }
    finally { setBusy(false); }
  }, [enqueueSnackbar, refresh]);
  return { run, busy };
};
