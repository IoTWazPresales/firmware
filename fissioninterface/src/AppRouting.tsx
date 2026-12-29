import { FC } from 'react';
import { Navigate, Routes, Route, useLocation } from 'react-router-dom';
import Dashboard from './project/Dashboard';
import ControlPanel from './project/ControlPanel';
import Devices from './project/Devices';
import GrowAreas from './pages/GrowAreas';
import AreaPage from './pages/AreaPage';
import Rules from './pages/Rules';
import Crops from './pages/Crops';
import History from './pages/History';
import Activity from './pages/Activity';
import WiFiConnection from './framework/wifi/WiFiConnection';
import AccessPoint from './framework/ap/AccessPoint';
import NetworkTime from './framework/ntp/NetworkTime';
import System from './framework/system/System';
import { Layout } from './components';

export const RemoveTrailingSlashes = () => {
  const location = useLocation();
  return location.pathname.match('/.*/$') && (
    <Navigate
      to={{
        pathname: location.pathname.replace(/\/+$/, ""),
        search: location.search
      }}
    />
  );
};

const AppRouting: FC<{ onSignOut: () => void }> = ({ onSignOut }) => (
  <Layout onSignOut={onSignOut}>
    <RemoveTrailingSlashes />
    <Routes>
      <Route path="/" element={<Navigate to="/dashboard" />} />
      <Route path="/dashboard/*" element={<Dashboard />} />
      <Route path="/controlpanel/*" element={<ControlPanel />} />
      <Route path="/areas" element={<GrowAreas />} />
      <Route path="/areas/:id" element={<AreaPage />} />
      <Route path="/automations" element={<Rules />} />
      <Route path="/crops" element={<Crops />} />
      <Route path="/history" element={<History />} />
      <Route path="/activity" element={<Activity />} />
      <Route path="/wifi/*" element={<WiFiConnection />} />
      <Route path="/devices/*" element={<Devices />} />
      <Route path="/ap/*" element={<AccessPoint />} />
      <Route path="/ntp/*" element={<NetworkTime />} />
      <Route path="/system/*" element={<System />} />
      <Route path="*" element={<Navigate to="/dashboard" />} />
    </Routes>
  </Layout>
);

export default AppRouting;
