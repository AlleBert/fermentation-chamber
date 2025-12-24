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
            <div style={{ width: '100%', height: 350, marginTop: '20px' }}>
                <ResponsiveContainer>
                    <LineChart data={data} margin={{ top: 20, right: -10, left: -10, bottom: 10 }}>
                        <CartesianGrid strokeDasharray="3 3" stroke="var(--color-cream-dark)" vertical={false} />
                        <XAxis
                            dataKey="time"
                            stroke="var(--color-gray-400)"
                            tick={{ fill: 'var(--color-gray-400)', fontSize: 12 }}
                            tickMargin={10}
                        />
                        <YAxis
                            yAxisId="temp"
                            stroke="var(--color-rose)"
                            tick={{ fill: 'var(--color-gray-400)', fontSize: 12 }}
                            domain={['auto', 'auto']}
                            width={40}
                            tickFormatter={(val) => `${val.toFixed(0)}°`}
                        />
                        <YAxis
                            yAxisId="humidity"
                            orientation="right"
                            stroke="var(--color-sand)"
                            tick={{ fill: 'var(--color-gray-400)', fontSize: 12 }}
                            domain={['auto', 'auto']}
                            width={40}
                            tickFormatter={(val) => `${val.toFixed(0)}%`}
                        />
                        <Tooltip
                            contentStyle={{
                                backgroundColor: 'rgba(255, 255, 255, 0.9)',
                                border: 'none',
                                borderRadius: '12px',
                                boxShadow: '0 4px 6px -1px rgba(0, 0, 0, 0.1)'
                            }}
                            formatter={(value: number, name: string) => [
                                `${value.toFixed(1).replace('.', ',')}${name === 'Temp' ? '°C' : '%'}`,
                                name
                            ]}
                        />
                        <Legend verticalAlign="top" height={36} />
                        <Line
                            yAxisId="temp"
                            type="monotone"
                            dataKey="temperature"
                            stroke="var(--color-rose)"
                            strokeWidth={3}
                            dot={false}
                            activeDot={{ r: 6 }}
                            name="Temp"
                        />
                        <Line
                            yAxisId="humidity"
                            type="monotone"
                            dataKey="humidity"
                            stroke="var(--color-sand)"
                            strokeWidth={3}
                            dot={false}
                            activeDot={{ r: 6 }}
                            name="Umidità"
                        />
                    </LineChart>
                </ResponsiveContainer>
            </div>
        </div>
    );
}
