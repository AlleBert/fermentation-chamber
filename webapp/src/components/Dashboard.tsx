// Dashboard Component
// Main dashboard with live data display and split controls for separate target management

import { useState, useEffect } from 'react';
import type { SystemStatus } from '../../../shared/types';
import { MetricCard } from './MetricCard';
import { SliderControl } from './SliderControl';
import { useMqtt } from '../context/MqttContext';
import { apiClient } from '../api/client';
import { Wifi, WifiOff, LogOut, Thermometer, Droplets, Flame, Wind, AlertTriangle } from 'lucide-react';

interface DashboardProps {
    status: SystemStatus | null;
    liveData: { temperature: number; humidity: number } | null;
    connected: boolean;
    onUpdate: () => void;
}

export function Dashboard({ status, liveData, connected, onUpdate }: DashboardProps) {
    const currentTemp = liveData?.temperature ?? status?.temperature ?? 0;
    const currentHumidity = liveData?.humidity ?? status?.humidity ?? 0;

    // Local state for controls
    const [tempTarget, setTempTarget] = useState(status?.setpoints.temperature ?? 25);
    const [humTarget, setHumTarget] = useState(status?.setpoints.humidity ?? 60);

    // "Enabled" state mimics whether we are effectively controlling it.
    const [tempEnabled, setTempEnabled] = useState(true);
    const [humEnabled, setHumEnabled] = useState(true);

    const [loading, setLoading] = useState(false);
    const { publish, isAuthenticated, disconnect } = useMqtt();
    const deviceId = 'chamber-001';

    // Update local setpoints when status changes (optional, keeps UI in sync if changed remotely)
    useEffect(() => {
        if (status) {
            // Could sync here if desired, but might interfere with user dragging
        }
    }, [status]);

    const commitSettings = async (type: 'temp' | 'hum' | 'both') => {
        setLoading(true);
        try {
            const payload: any = {};

            if (type === 'temp' || type === 'both') {
                payload.setpoint_temp = tempEnabled ? tempTarget : 0;
            }
            if (type === 'hum' || type === 'both') {
                payload.setpoint_hum = humEnabled ? humTarget : 0;
            }

            // Always ensure we are in Auto mode if we are setting targets
            payload.mode = 'auto';

            if (isAuthenticated) {
                publish(`chamber/${deviceId}/set`, JSON.stringify(payload));
            } else {
                if (payload.setpoint_temp !== undefined && payload.setpoint_hum !== undefined) {
                    await apiClient.setSetpoints(payload.setpoint_temp, payload.setpoint_hum);
                } else {
                    const t = payload.setpoint_temp ?? status?.setpoints.temperature ?? 0;
                    const h = payload.setpoint_hum ?? status?.setpoints.humidity ?? 0;
                    await apiClient.setSetpoints(t, h);
                }
                await apiClient.setMode('auto');
                onUpdate();
            }
        } catch (error) {
            console.error('Update failed', error);
        } finally {
            setLoading(false);
        }
    };

    // Toggle Handlers
    const toggleTemp = () => {
        setTempEnabled(!tempEnabled);
    };

    const toggleHum = () => {
        setHumEnabled(!humEnabled);
    };

    const handleLogout = () => {
        disconnect();
    };

    return (
        <div className="dashboard">
            {/* Header */}
            <div className="dashboard-header" style={{ flexDirection: 'row', alignItems: 'center' }}>
                <div style={{ display: 'flex', alignItems: 'center', gap: '12px' }}>
                    <img src="/logo.svg" alt="Logo" style={{ height: '40px', width: 'auto' }} />
                    <div>
                        <h1 className="page-title" style={{ fontSize: '18px', marginBottom: '0' }}>Cella di lievitazione</h1>
                        <p className="page-subtitle" style={{ fontSize: '12px', marginBottom: '0' }}>Monitoraggio</p>
                    </div>
                </div>
                <div style={{ display: 'flex', alignItems: 'center', gap: '16px' }}>
                    {/* WiFi Icon */}
                    <div style={{
                        color: connected ? 'var(--color-success)' : 'var(--color-error)',
                        display: 'flex',
                        alignItems: 'center'
                    }}
                        title={connected ? "Connesso" : "Disconnesso"}
                    >
                        {connected ? <Wifi size={24} /> : <WifiOff size={24} />}
                    </div>

                    {/* Logout Icon */}
                    <button
                        onClick={handleLogout}
                        style={{
                            background: 'none',
                            border: 'none',
                            cursor: 'pointer',
                            color: 'var(--color-gray-600)',
                            padding: '4px',
                            display: 'flex',
                            alignItems: 'center'
                        }}
                        aria-label="Logout"
                        title="Logout"
                    >
                        <LogOut size={24} />
                    </button>
                </div>
            </div>

            {/* Main Status Cards - Force 2 columns on mobile */}
            <div className="readings-grid" style={{ gridTemplateColumns: '1fr 1fr' }}>
                <MetricCard
                    title="Temperatura"
                    value={currentTemp.toFixed(1)}
                    unit="°C"
                    icon={<Thermometer size={20} />}
                />
                <MetricCard
                    title="Umidità"
                    value={currentHumidity.toFixed(1)}
                    unit="%"
                    icon={<Droplets size={20} />}
                />
            </div>

            {/* Split Controls */}
            <div className="controls-section" style={{ display: 'flex', flexDirection: 'column', gap: '24px' }}>

                {/* Temperature Card */}
                <div className="card control-card">
                    <div className="card-header-toggle">
                        <div className="label-group">
                            <span className="icon-box md primary"><Flame size={20} /></span>
                            <span className="label">Controllo Temperatura</span>
                        </div>
                        <label className="switch">
                            <input type="checkbox" checked={tempEnabled} onChange={toggleTemp} />
                            <span className="slider round"></span>
                        </label>
                    </div>

                    {tempEnabled && (
                        <div className="card-body">
                            <SliderControl
                                label={`Target: ${tempTarget.toFixed(1)}°C`}
                                value={tempTarget}
                                onChange={setTempTarget}
                                min={10}
                                max={40}
                                unit="°C"
                                step={0.5}
                            />
                            <button
                                className="btn btn-sm btn-primary"
                                style={{ marginTop: '12px', width: '100%' }}
                                onClick={() => commitSettings('temp')}
                                disabled={loading}
                            >
                                {loading ? '...' : 'Aggiorna Temperatura'}
                            </button>
                        </div>
                    )}
                    {!tempEnabled && <div className="card-body-disabled">Monitoraggio Attivo</div>}
                </div>

                {/* Humidity Card */}
                <div className="card control-card">
                    <div className="card-header-toggle">
                        <div className="label-group">
                            <span className="icon-box md secondary"><Wind size={20} /></span>
                            <span className="label">Controllo Umidità</span>
                        </div>
                        <label className="switch">
                            <input type="checkbox" checked={humEnabled} onChange={toggleHum} />
                            <span className="slider round"></span>
                        </label>
                    </div>

                    {humEnabled && (
                        <div className="card-body">
                            <SliderControl
                                label={`Target: ${humTarget}%`}
                                value={humTarget}
                                onChange={setHumTarget}
                                min={40}
                                max={90}
                                unit="%"
                                step={1}
                            />
                            <button
                                className="btn btn-sm btn-primary"
                                style={{ marginTop: '12px', width: '100%' }}
                                onClick={() => commitSettings('hum')}
                                disabled={loading}
                            >
                                {loading ? '...' : 'Aggiorna Umidità'}
                            </button>
                        </div>
                    )}
                    {!humEnabled && <div className="card-body-disabled">Monitoraggio Attivo</div>}
                </div>

            </div>

            {/* Errors Display */}
            {status?.errors && status.errors.length > 0 && (
                <div className="error-banner">
                    <div style={{ display: 'flex', alignItems: 'center', gap: '8px', marginBottom: '8px' }}>
                        <AlertTriangle size={20} color="var(--color-error)" />
                        <h4 style={{ margin: 0 }}>Avvisi</h4>
                    </div>
                    {status.errors.map((error, idx) => (
                        <div key={idx}>{error}</div>
                    ))}
                </div>
            )}
        </div>
    );
}
