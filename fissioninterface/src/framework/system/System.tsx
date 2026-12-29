import React, { FC } from 'react';
import { Navigate, Routes, Route } from 'react-router-dom';

import { Tab } from '@mui/material';
import { useRouterTab, RouterTabs, useLayoutTitle } from '../../components';
import { useStore } from '../../lib/store';
import SystemStatusForm from './SystemStatusForm';
import OTASettingsForm from './OTASettingsForm';
import UploadFirmwareForm from './UploadFirmwareForm';
import { Backup, General, Password, Users, Wireless } from './SystemSections';

const System: FC = () => {
  useLayoutTitle("System");

  const { role } = useStore();
  const admin = role === 'admin';
  const { routerTab } = useRouterTab();

  return (
    <>
      <RouterTabs value={routerTab}>
        <Tab value="status" label="System Status" />
        {admin && <Tab value="ota" label="OTA Settings" />}
        {admin && <Tab value="upload" label="Upload Firmware" />}
        <Tab value="wireless" label="Wireless" />
        {admin && <Tab value="general" label="General" />}
        <Tab value="users" label="Users" />
        {admin && <Tab value="backup" label="Backup" />}
      </RouterTabs>
      <Routes>
        <Route path="status" element={<SystemStatusForm />} />
        {admin && <Route path="ota" element={<OTASettingsForm />} />}
        {admin && <Route path="upload" element={<UploadFirmwareForm />} />}
        <Route path="wireless" element={<Wireless can={role !== 'viewer'} />} />
        {admin && <Route path="general" element={<General />} />}
        <Route path="users" element={<>{admin && <Users />}<Password /></>} />
        {admin && <Route path="backup" element={<Backup />} />}
        <Route path="/*" element={<Navigate replace to="status" />} />
      </Routes>
    </>
  );

};

export default System;
