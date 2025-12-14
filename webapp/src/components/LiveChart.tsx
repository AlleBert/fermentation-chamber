// Live Chart Component
// Displays real-time temperature and humidity data with elegant styling

import { LineChart, Line, XAxis, YAxis, CartesianGrid, Tooltip, Legend, ResponsiveContainer } from 'recharts';

interface DataPoint {
    time: string;
    temperature: number;
    humidity: number;
}

interface LiveChartProps {
    data: DataPoint[];
}

export function LiveChart({ data }: LiveChartProps) {
    return (
        <div className="chart-container">
            <h3>Trend Ultimi 60 Minuti</h3>
            <ResponsiveContainer width="100%" height={300}>
                <LineChart data={data}>
                    <CartesianGrid strokeDasharray="3 3" stroke="var(--color-cream-dark)" />
                    <XAxis
                        dataKey="time"
                        stroke="var(--color-gray-400)"
                        tick={{ fill: 'var(--color-gray-400)' }}
                    />
                    <YAxis
                        yAxisId="temp"
                        stroke="var(--color-rose)"
                        tick={{ fill: 'var(--color-gray-400)' }}
                        label={{ value: '°C', angle: -90, position: 'insideLeft', fill: 'var(--color-rose)' }}
                    />
                    <YAxis
                        yAxisId="humidity"
                        orientation="right"
                        stroke="var(--color-sand)"
                        tick={{ fill: 'var(--color-gray-400)' }}
                        label={{ value: '%', angle: 90, position: 'insideRight', fill: 'var(--color-sand)' }}
                    />
                    <Tooltip
                        contentStyle={{
                            backgroundColor: 'var(--color-white)',
                            border: '1px solid var(--color-gray-100)',
                            borderRadius: 'var(--radius-xl)'
                        }}
                    />
                    <Legend />
                    <Line
                        yAxisId="temp"
                        type="monotone"
                        dataKey="temperature"
                        stroke="var(--color-rose)"
                        strokeWidth={2}
                        dot={false}
                        name="Temperatura (°C)"
                    />
                    <Line
                        yAxisId="humidity"
                        type="monotone"
                        dataKey="humidity"
                        stroke="var(--color-sand)"
                        strokeWidth={2}
                        dot={false}
                        name="Umidità (%)"
                    />
                </LineChart>
            </ResponsiveContainer>
        </div>
    );
}
