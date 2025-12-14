// Dashboard Component
// Main dashboard with live data display and elegant design

import type { SystemStatus } from '../../../shared/types';
import { MetricCard } from './MetricCard';
import { CircularProgress } from './CircularProgress';

interface DashboardProps {
    status: SystemStatus | null;
    liveData: { temperature: number; humidity: number } | null;
    connected: boolean;
}

export function Dashboard({ status, liveData, connected }: DashboardProps) {
    const currentTemp = liveData?.temperature ?? status?.temperature ?? 0;
    const currentHumidity = liveData?.humidity ?? status?.humidity ?? 0;

    return (
        <div className="dashboard">
            {/* Header with Title and Connection Status */}
            <div className="dashboard-header">
                <div>
                    <h1 className="page-title">Cella di lievitazione - Elli's Bakery</h1>
                    <p className="page-subtitle">Monitoraggio in tempo reale</p>
                </div>
                <div style={{ display: 'flex', alignItems: 'center', gap: '24px' }}>
                    <CircularProgress
                        value={currentTemp}
                        max={40}
                        label="Temperatura"
                    />
                    <div className={`status-indicator ${connected ? 'connected' : 'disconnected'}`}>
                        <span className="dot"></span>
                        {connected ? 'Connesso' : 'Disconnesso'}
                    </div>
                </div>
            </div>

            {/* Metrics Grid */}
            <div className="readings-grid">
                <MetricCard
                    title="Temperatura"
                    value={currentTemp.toFixed(1)}
                    unit="°C"
                    icon="🌡️"
                    trend={0.5}
                />
                <MetricCard
                    title="Umidità"
                    value={currentHumidity.toFixed(1)}
                    unit="%"
                    icon="💧"
                    trend={-0.3}
                />
                {status && (
                    <>
                        <MetricCard
                            title="Target Temp"
                            value={status.setpoints.temperature.toFixed(1)}
                            unit="°C"
                            icon="🎯"
                        />
                        <MetricCard
                            title="Target Umidità"
                            value={status.setpoints.humidity.toFixed(1)}
                            unit="%"
                            icon="🎯"
                        />
                    </>
                )}
            </div>

            {/* Status Cards */}
            <div className="grid-3" style={{ marginTop: '16px' }}>
                <div className={`card ${status?.heater ? 'bg-rose-light' : ''}`}
                    style={{
                        borderColor: status?.heater ? 'var(--color-rose)' : 'var(--color-gray-100)',
                        borderWidth: '2px'
                    }}>
                    <div style={{
                        display: 'flex',
                        alignItems: 'center',
                        justifyContent: 'space-between'
                    }}>
                        <span style={{
                            fontWeight: 500,
                            color: status?.heater ? 'var(--color-rose)' : 'var(--color-gray-700)'
                        }}>
                            🔥 Riscaldamento
                        </span>
                        <span style={{
                            fontSize: '14px',
                            fontWeight: 600,
                            color: status?.heater ? 'var(--color-rose)' : 'var(--color-gray-400)'
                        }}>
                            {status?.heater ? 'ON' : 'OFF'}
                        </span>
                    </div>
                </div>

                <div className={`card ${status?.humidifier ? 'bg-rose-light' : ''}`}
                    style={{
                        borderColor: status?.humidifier ? 'var(--color-rose)' : 'var(--color-gray-100)',
                        borderWidth: '2px'
                    }}>
                    <div style={{
                        display: 'flex',
                        alignItems: 'center',
                        justifyContent: 'space-between'
                    }}>
                        <span style={{
                            fontWeight: 500,
                            color: status?.humidifier ? 'var(--color-rose)' : 'var(--color-gray-700)'
                        }}>
                            💨 Umidificatore
                        </span>
                        <span style={{
                            fontSize: '14px',
                            fontWeight: 600,
                            color: status?.humidifier ? 'var(--color-rose)' : 'var(--color-gray-400)'
                        }}>
                            {status?.humidifier ? 'ON' : 'OFF'}
                        </span>
                    </div>
                </div>

                <div className="card">
                    <div style={{
                        display: 'flex',
                        alignItems: 'center',
                        justifyContent: 'space-between'
                    }}>
                        <span style={{ fontWeight: 500, color: 'var(--color-gray-700)' }}>
                            ⚙️ Modalità
                        </span>
                        <span style={{
                            fontSize: '14px',
                            fontWeight: 600,
                            color: 'var(--color-sand)'
                        }}>
                            {status?.mode.toUpperCase() || 'AUTO'}
                        </span>
                    </div>
                </div>
            </div>

            {/* Errors Display */}
            {status?.errors && status.errors.length > 0 && (
                <div style={{
                    background: 'rgba(239, 68, 68, 0.1)',
                    border: '1px solid var(--color-error)',
                    padding: '16px',
                    borderRadius: 'var(--radius-xl)',
                    marginTop: '16px'
                }}>
                    <h4 style={{ color: 'var(--color-error)', marginBottom: '8px' }}>
                        ⚠️ Avvisi
                    </h4>
                    {status.errors.map((error, idx) => (
                        <div key={idx} style={{
                            color: 'var(--color-error)',
                            fontSize: '14px',
                            padding: '4px 0'
                        }}>
                            {error}
                        </div>
                    ))}
                </div>
            )}

            {/* System Info */}
            {status && (
                <div className="card" style={{ marginTop: '16px' }}>
                    <div style={{
                        display: 'flex',
                        gap: '24px',
                        fontSize: '14px'
                    }}>
                        <div>
                            <span style={{ color: 'var(--color-gray-400)' }}>Uptime: </span>
                            <span style={{
                                color: 'var(--color-gray-700)',
                                fontWeight: 600
                            }}>
                                {formatUptime(status.uptime)}
                            </span>
                        </div>
                    </div>
                </div>
            )}
        </div>
    );
}

function formatUptime(seconds: number): string {
    const hours = Math.floor(seconds / 3600);
    const minutes = Math.floor((seconds % 3600) / 60);
    const secs = seconds % 60;
    return `${hours}h ${minutes}m ${secs}s`;
}
