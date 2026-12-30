import React, { FC, useState } from 'react';
import {
  Dialog,
  DialogTitle,
  DialogContent,
  DialogActions,
  Button,
  Stepper,
  Step,
  StepLabel,
  Box,
  Typography,
  TextField,
  Select,
  MenuItem,
  FormControl,
  InputLabel,
  RadioGroup,
  FormControlLabel,
  Radio,
  Alert,
  Slider,
} from '@mui/material';
import { activation, Assignment, DEVICE_TYPES, deviceLabel, Parameter, scale, Slot } from '../lib/control';

interface RelayWizardProps {
  open: boolean;
  onClose: () => void;
  onComplete: (config: { slot: string; name: string } & Assignment) => Promise<boolean>;
  slots: Slot[];
  parameters: Parameter[];
}

const steps = ['Select Connector', 'Choose Device', 'Set Parameter', 'Configure Thresholds', 'Confirm'];

const RelayWizard: FC<RelayWizardProps> = ({
  open,
  onClose,
  onComplete,
  slots,
  parameters,
}) => {
  const [activeStep, setActiveStep] = useState(0);
  const [selectedPin, setSelectedPin] = useState<string>('');
  const [deviceType, setDeviceType] = useState<string>('');
  const [name, setName] = useState('');
  const [saving, setSaving] = useState(false);
  const [parameter, setParameter] = useState<string>('');
  const [minThreshold, setMinThreshold] = useState<number>(0);
  const [maxThreshold, setMaxThreshold] = useState<number>(100);

  const handleNext = () => {
    if (activeStep === steps.length - 1) {
      handleComplete();
    } else {
      setActiveStep((prev) => (prev === 2 && byHand ? 4 : prev + 1));
    }
  };

  const handleBack = () => {
    setActiveStep((prev) => (prev === 4 && byHand ? 2 : prev - 1));
  };

  const byHand = parameter === '';
  const slot = slots.find((x) => x.key === selectedPin);
  const place = slot ? (slot.pin === slot.label ? slot.label : `${slot.label}, ${slot.pin}`) : '';

  const handleComplete = async () => {
    setSaving(true);
    const done = await onComplete({ slot: selectedPin, name: name.trim(), deviceType, parameter, min: minThreshold, max: maxThreshold });
    setSaving(false);
    if (done) handleClose();
  };

  const handleReset = () => {
    setActiveStep(0);
    setSelectedPin('');
    setDeviceType('');
    setName('');
    setParameter('');
    setMinThreshold(0);
    setMaxThreshold(100);
  };

  const handleClose = () => {
    handleReset();
    onClose();
  };

  const canProceed = () => {
    switch (activeStep) {
      case 0:
        return selectedPin !== '';
      case 1:
        return deviceType !== '';
      case 2:
        return true;
      case 3:
        return minThreshold < maxThreshold;
      case 4:
        return true;
      default:
        return false;
    }
  };

  const getParameterUnit = () => {
    const param = parameters.find((p) => p.id === parameter);
    return param?.unit || '';
  };

  const { max: parameterMax, step: parameterStep } = scale(parameters.find((p) => p.id === parameter)?.quantity ?? '');

  const renderStepContent = () => {
    switch (activeStep) {
      case 0:
        return (
          <Box sx={{ mt: 2 }}>
            <Typography variant="body1" gutterBottom>
              Which connector is your device plugged into?
            </Typography>
            <FormControl fullWidth sx={{ mt: 2 }}>
              <InputLabel>Connector</InputLabel>
              <Select
                value={selectedPin}
                onChange={(e) => setSelectedPin(e.target.value)}
                label="Connector"
              >
                {slots.map((x) => (
                  <MenuItem key={x.key} value={x.key}>
                    {x.pin === x.label ? x.label : `${x.label}, ${x.pin}`}
                  </MenuItem>
                ))}
              </Select>
            </FormControl>
            <Alert severity="info" sx={{ mt: 2 }}>
              <Typography variant="body2">
                {slots.length ? 'Only connectors that are still free are listed. Wireless relays appear here once they are added under System, Wireless.' : 'Every connector is in use. Remove a device first, or add a wireless relay under System, Wireless.'}
              </Typography>
            </Alert>
          </Box>
        );

      case 1:
        return (
          <Box sx={{ mt: 2 }}>
            <Typography variant="body1" gutterBottom>
              What device is controlled by this relay?
            </Typography>
            <FormControl component="fieldset" sx={{ mt: 2, width: '100%' }}>
              <RadioGroup
                value={deviceType}
                onChange={(e) => setDeviceType(e.target.value)}
              >
                {DEVICE_TYPES.map((device) => (
                  <FormControlLabel
                    key={device.value}
                    value={device.value}
                    control={<Radio />}
                    label={
                      <Box sx={{ display: 'flex', alignItems: 'center', gap: 1 }}>
                        <Typography variant="h6">{device.icon}</Typography>
                        <Typography variant="body1">{device.label}</Typography>
                      </Box>
                    }
                  />
                ))}
              </RadioGroup>
            </FormControl>
          </Box>
        );

      case 2:
        return (
          <Box sx={{ mt: 2 }}>
            <Typography variant="body1" gutterBottom>
              Which sensor parameter should control this device?
            </Typography>
            <FormControl fullWidth sx={{ mt: 2 }}>
              <InputLabel shrink>Sensor Parameter</InputLabel>
              <Select
                value={parameter}
                disabled={deviceType === 'doser'}
                onChange={(e) => {
                  setParameter(e.target.value);
                  const { max } = scale(parameters.find((p) => p.id === e.target.value)?.quantity ?? '');
                  setMinThreshold(Math.round(max * 4) / 10);
                  setMaxThreshold(Math.round(max * 6) / 10);
                }}
                label="Sensor Parameter"
                notched
                displayEmpty
              >
                <MenuItem value="">None, I switch it by hand or with an automation</MenuItem>
                {parameters.map((param) => (
                  <MenuItem key={param.id} value={param.id}>
                    {param.label} {param.unit ? `(${param.unit})` : ''}
                  </MenuItem>
                ))}
              </Select>
            </FormControl>
            {(parameter || deviceType === 'doser') && (
              <Alert severity="info" sx={{ mt: 2 }}>
                <Typography variant="body2">
                  {deviceType === 'doser' ? 'A dosing pump must wait for the liquid to mix, so set its dose under Automations.' : 'You set the switching points in the next step.'}
                </Typography>
              </Alert>
            )}
          </Box>
        );

      case 3:
        return (
          <Box sx={{ mt: 2 }}>
            <Typography variant="body1" gutterBottom>
              Set the activation thresholds for {parameters.find((p) => p.id === parameter)?.label}:
            </Typography>
            <Box sx={{ mt: 3, px: 2 }}>
              <Slider
                value={[minThreshold, maxThreshold]}
                onChange={(_, newValue) => {
                  if (Array.isArray(newValue)) {
                    setMinThreshold(newValue[0]);
                    setMaxThreshold(newValue[1]);
                  }
                }}
                valueLabelDisplay="auto"
                min={0}
                max={parameterMax}
                step={parameterStep}
                marks={[
                  { value: 0, label: '0' },
                  { value: parameterMax, label: String(parameterMax) },
                ]}
              />
              <Box sx={{ display: 'flex', justifyContent: 'space-between', mt: 2 }}>
                <TextField
                  label="Minimum"
                  type="number"
                  value={minThreshold}
                  onChange={(e) => setMinThreshold(Number(e.target.value))}
                  inputProps={{ min: 0, max: parameterMax, step: parameterStep }}
                  size="small"
                  sx={{ width: 120 }}
                />
                <TextField
                  label="Maximum"
                  type="number"
                  value={maxThreshold}
                  onChange={(e) => setMaxThreshold(Number(e.target.value))}
                  inputProps={{ min: 0, max: parameterMax, step: parameterStep }}
                  size="small"
                  sx={{ width: 120 }}
                />
              </Box>
              {minThreshold >= maxThreshold && (
                <Alert severity="error" sx={{ mt: 2 }}>
                  Minimum must be less than maximum
                </Alert>
              )}
              <Alert severity="info" sx={{ mt: 2 }}>
                <Typography variant="body2">
                  {activation(deviceType, { min: minThreshold, max: maxThreshold }, getParameterUnit())}. It stays as it is in between, so it does not flicker.
                </Typography>
              </Alert>
            </Box>
          </Box>
        );

      case 4:
        const selectedDevice = DEVICE_TYPES.find((d) => d.value === deviceType);
        const selectedParam = parameters.find((p) => p.id === parameter);
        return (
          <Box sx={{ mt: 2 }}>
            <Typography variant="h6" gutterBottom>
              Review Your Configuration
            </Typography>
            <Box sx={{ mt: 2, p: 2, bgcolor: 'background.paper', borderRadius: 1 }}>
              <Typography variant="body2" color="text.secondary">Connector</Typography>
              <Typography variant="body1" sx={{ mb: 2 }}>
                {place}
              </Typography>

              <Typography variant="body2" color="text.secondary">Device</Typography>
              <Typography variant="body1" sx={{ mb: 2 }}>
                {selectedDevice?.icon} {selectedDevice?.label}
              </Typography>

              <Typography variant="body2" color="text.secondary">Control Parameter</Typography>
              <Typography variant="body1" sx={{ mb: 2 }}>
                {selectedParam ? `${selectedParam.label} (${selectedParam.unit})` : 'None'}
              </Typography>

              <Typography variant="body2" color="text.secondary">Activation Thresholds</Typography>
              <Typography variant="body1">
                {byHand ? 'Switched by hand or by an automation' : activation(deviceType, { min: minThreshold, max: maxThreshold }, getParameterUnit())}
              </Typography>
            </Box>
            <TextField fullWidth label="Name (Optional)" value={name} onChange={(e) => setName(e.target.value)} placeholder={deviceLabel(deviceType)} sx={{ mt: 2 }} />
            <Alert severity="info" sx={{ mt: 2 }}>Careful safety limits for this kind of device are set for you. You can change them under Settings in its row.</Alert>
          </Box>
        );

      default:
        return null;
    }
  };

  return (
    <Dialog open={open} onClose={handleClose} maxWidth="sm" fullWidth>
      <DialogTitle>Add Relay Control</DialogTitle>
      <DialogContent>
        <Stepper activeStep={activeStep} alternativeLabel sx={{ mt: 2, mb: 4 }}>
          {steps.map((label) => (
            <Step key={label}>
              <StepLabel>{label}</StepLabel>
            </Step>
          ))}
        </Stepper>
        {renderStepContent()}
      </DialogContent>
      <DialogActions>
        <Button onClick={handleClose}>Cancel</Button>
        <Button onClick={handleBack} disabled={activeStep === 0}>
          Back
        </Button>
        <Button onClick={handleNext} variant="contained" disabled={saving || !canProceed()}>
          {activeStep === steps.length - 1 ? 'Add Relay' : 'Next'}
        </Button>
      </DialogActions>
    </Dialog>
  );
};

export default RelayWizard;

