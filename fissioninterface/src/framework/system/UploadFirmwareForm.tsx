import { FC, useState } from 'react';
import { Button, LinearProgress, Typography } from '@mui/material';
import CloudUploadIcon from '@mui/icons-material/CloudUpload';

import systemService from '../../api/system';
import { ButtonRow, MessageBox, SectionContent } from '../../components';
import { useStore } from '../../lib/store';
import FirmwareRestartMonitor from './FirmwareRestartMonitor';

const UploadFirmwareForm: FC = () => {
  const { state } = useStore();
  const [file, setFile] = useState<File | null>(null);
  const [progress, setProgress] = useState<number | null>(null);
  const [error, setError] = useState('');
  const [restarting, setRestarting] = useState(false);

  const upload = async () => {
    setError('');
    setProgress(0);
    try {
      await systemService.uploadFirmware(file!, setProgress);
      setRestarting(true);
    } catch (e: any) {
      setError(e.message);
      setProgress(null);
    }
  };

  if (restarting) return <FirmwareRestartMonitor />;

  return (
    <SectionContent title="Upload Firmware" titleGutter>
      <Typography gutterBottom>
        Version {state.system?.version ?? '?'} is running on {state.system?.board ?? 'this board'}. Choose the firmware.bin file of the new version. Your settings stay. If the new version does not start properly, the controller goes back to this one.
      </Typography>
      {error && <MessageBox level="error" message={error} my={2} />}
      {progress !== null && <LinearProgress variant="determinate" value={progress} sx={{ my: 2 }} />}
      <ButtonRow mt={1}>
        <Button component="label" variant="outlined" disabled={progress !== null}>
          {file ? file.name : 'Choose File'}
          <input hidden type="file" accept=".bin" onChange={(e) => setFile(e.target.files?.[0] ?? null)} />
        </Button>
        <Button sx={{ ml: 1 }} startIcon={<CloudUploadIcon />} variant="contained" disabled={!file || progress !== null} onClick={upload}>
          Upload
        </Button>
      </ButtonRow>
    </SectionContent>
  );
};

export default UploadFirmwareForm;
