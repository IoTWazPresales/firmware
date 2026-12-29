import { FC } from 'react';
import { Card, CardContent, Typography, Grid, Box, Divider } from '@mui/material';
import { Sparklines, SparklinesLine, SparklinesSpots } from 'react-sparklines-typescript';

export interface Trend { id: string; label: string; unit: string; series: number[] }

interface HistoricalTrendsProps {
  trends: Trend[];
}

const HistoricalTrends: FC<HistoricalTrendsProps> = ({ trends }) => {
  if (!trends.some((t) => t.series.length)) {
    return (
      <Card elevation={3}>
        <CardContent>
          <Typography variant="h6" gutterBottom>
            Historical Trends
          </Typography>
          <Typography variant="body2" color="text.secondary">
            No historical records available yet. The controller stores a value every 5 minutes and shows the last 24 hours here.
          </Typography>
        </CardContent>
      </Card>
    );
  }

  return (
    <Card elevation={3}>
      <CardContent>
        <Typography variant="h6" gutterBottom>
          Historical Trends
        </Typography>
        <Grid container spacing={2}>
          {trends.map(({ id: key, label, unit, series }) => {
            if (!series.length) {
              return (
                <Grid item xs={12} sm={6} md={4} key={key}>
                  <Box sx={{ p: 2, borderRadius: 2, bgcolor: 'background.default', border: '1px solid rgba(255,255,255,0.05)' }}>
                    <Typography variant="subtitle2" gutterBottom>
                      {label}
                    </Typography>
                    <Typography variant="caption" color="text.secondary">
                      Awaiting samples…
                    </Typography>
                  </Box>
                </Grid>
              );
            }

            const latestValue = series[series.length - 1];
            const delta = latestValue - series[0];
            const trend = delta > 0 ? '↑' : delta < 0 ? '↓' : '→';

            return (
              <Grid item xs={12} sm={6} md={4} key={key}>
                <Box sx={{ p: 2, borderRadius: 2, bgcolor: 'background.paper', border: '1px solid rgba(255,255,255,0.08)' }}>
                  <Typography variant="subtitle2">
                    {label}
                  </Typography>
                  <Typography variant="caption" color="text.secondary">
                    Last value: {latestValue.toFixed(2)} {unit} ({trend} {Math.abs(delta).toFixed(2)}{unit})
                  </Typography>
                  <Divider sx={{ my: 1, opacity: 0.2 }} />
                  <Box sx={{ height: 50 }}>
                    <Sparklines data={series} height={50} margin={6}>
                      <SparklinesLine color="#06b6d4" style={{ fill: 'none' }} />
                      <SparklinesSpots size={3} spotColors={['#6366f1']} />
                    </Sparklines>
                  </Box>
                </Box>
              </Grid>
            );
          })}
        </Grid>
      </CardContent>
    </Card>
  );
};

export default HistoricalTrends;

