import { FC } from 'react';

import { List } from '@mui/material';
import SensorsIcon from '@mui/icons-material/Sensors';
import { Dashboard } from '@mui/icons-material';
import SettingsInputAntennaIcon from '@mui/icons-material/SettingsInputAntenna';
import AccessTimeIcon from '@mui/icons-material/AccessTime';
import SpaIcon from '@mui/icons-material/Spa';
import AutoModeIcon from '@mui/icons-material/AutoMode';
import GrassIcon from '@mui/icons-material/Grass';
import TimelineIcon from '@mui/icons-material/Timeline';
import NotificationsIcon from '@mui/icons-material/Notifications';
import SettingsIcon from '@mui/icons-material/Settings';
import WifiIcon from '@mui/icons-material/Wifi';
import { Dataset } from '@mui/icons-material';
import LayoutMenuItem from './LayoutMenuItem';
import { useStore } from '../../lib/store';

const LayoutMenu: FC = () => {
  const { state } = useStore();
  const waiting = state.alerts.filter((a) => !a.acked && a.severity !== 'info').length;

  return (
    <>
      <List disablePadding component="nav">
        <LayoutMenuItem icon={Dashboard} label="Dashboard" to={`/dashboard`} />
        <LayoutMenuItem icon={Dataset} label="Control Panel" to={`/controlpanel`} />
        <LayoutMenuItem icon={SpaIcon} label="Grow Areas" to="/areas" />
        <LayoutMenuItem icon={AutoModeIcon} label="Automations" to="/automations" />
        <LayoutMenuItem icon={GrassIcon} label="Crop Templates" to="/crops" />
        <LayoutMenuItem icon={TimelineIcon} label="History" to="/history" />
        <LayoutMenuItem icon={NotificationsIcon} label="Alerts and Log" to="/activity" badge={waiting} />
        <LayoutMenuItem icon={WifiIcon} label="WiFi Connection" to="/wifi" />
        <LayoutMenuItem icon={SensorsIcon} label="Devices" to="/Devices" />
        <LayoutMenuItem icon={SettingsInputAntennaIcon} label="Access Point" to="/ap" />
        <LayoutMenuItem icon={AccessTimeIcon} label="Network Time" to="/ntp" />
        <LayoutMenuItem icon={SettingsIcon} label="System" to="/system" />
      </List>
    </>
  );
};

export default LayoutMenu;
