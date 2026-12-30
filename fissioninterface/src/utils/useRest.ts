import { useCallback, useEffect, useState } from "react";
import { useSnackbar } from 'notistack';



export interface RestRequestOptions<D> {
  read: () => Promise<{ data: D }>;
  update?: (value: D) => Promise<{ data: D }>;
}

export const useRest = <D>({ read, update }: RestRequestOptions<D>) => {
  const { enqueueSnackbar } = useSnackbar();

  const [saving, setSaving] = useState<boolean>(false);
  const [data, setData] = useState<D>();
  const [errorMessage, setErrorMessage] = useState<string>();

  const loadData = useCallback(async () => {
    setData(undefined);
    setErrorMessage(undefined);
    try {
      setData((await read()).data);
    } catch (error: any) {
      const message = error?.message || 'Problem loading data';
      enqueueSnackbar(message, { variant: 'error' });
      setErrorMessage(message);
    }
  }, [read, enqueueSnackbar]);

  const save = useCallback(async (toSave: D) => {
    if (!update) {
      return;
    }
    setSaving(true);
    setErrorMessage(undefined);
    try {
      setData((await update(toSave)).data);
      enqueueSnackbar("Update successful", { variant: 'success' });
    } catch (error: any) {
      enqueueSnackbar(error?.message || 'Problem saving data', { variant: 'error' });
    } finally {
      setSaving(false);
    }
  }, [update, enqueueSnackbar]);

  const saveData = () => data && save(data);

  useEffect(() => {
    loadData();
  }, [loadData]);

  return { loadData, saveData, saving, setData, data, errorMessage } as const;
};
