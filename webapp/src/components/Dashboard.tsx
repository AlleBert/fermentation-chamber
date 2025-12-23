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
    // Initialize based on whether setpoint is > 0
    const [tempEnabled, setTempEnabled] = useState((status?.setpoints.temperature ?? 0) > 0);
    const [humEnabled, setHumEnabled] = useState((status?.setpoints.humidity ?? 0) > 0);

    const [loading, setLoading] = useState(false);
    const { publish, isConfigured, disconnect } = useMqtt();
    const deviceId = 'chamber-001';

    // Track if we've just interacted to ignore external sync briefly
    const [lastInteraction, setLastInteraction] = useState(0);

    // Update local state when status becomes available
    useEffect(() => {
        // Skip sync if we just clicked something (give MQTT 2s to catch up)
        if (Date.now() - lastInteraction < 2000) return;

        if (status) {
            const isTempOn = status.setpoints.temperature > 0.1;
            const isHumOn = status.setpoints.humidity > 0.1;

            if (isTempOn !== tempEnabled) setTempEnabled(isTempOn);
            if (isHumOn !== humEnabled) setHumEnabled(isHumOn);

            // Also sync slider values if they are active and different
            if (isTempOn && status.setpoints.temperature !== tempTarget) {
                setTempTarget(status.setpoints.temperature);
            }
            if (isHumOn && status.setpoints.humidity !== humTarget) {
                setHumTarget(status.setpoints.humidity);
            }
        }
    }, [status?.setpoints.temperature, status?.setpoints.humidity, lastInteraction]);

    const commitSettings = async (type: 'temp' | 'hum' | 'both', forceTempEnabled?: boolean, forceHumEnabled?: boolean) => {
        setLoading(true);
        try {
            const payload: any = {};

            // Use provided overrides or fall back to state
            const tEnabled = forceTempEnabled ?? tempEnabled;
            const hEnabled = forceHumEnabled ?? humEnabled;

            if (type === 'temp' || type === 'both') {
                payload.temperature = tEnabled ? tempTarget : 0;
            }
            if (type === 'hum' || type === 'both') {
                payload.humidity = hEnabled ? humTarget : 0;
            }

            // Always ensure we are in Auto mode if we are setting targets
            payload.mode = 'auto';

            if (isConfigured) {
                publish(`chamber/${deviceId}/set`, JSON.stringify(payload));
            } else {
                if (payload.temperature !== undefined && payload.humidity !== undefined) {
                    await apiClient.setSetpoints(payload.temperature, payload.humidity);
                } else {
                    const t = payload.temperature ?? status?.setpoints.temperature ?? 0;
                    const h = payload.humidity ?? status?.setpoints.humidity ?? 0;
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
        const newState = !tempEnabled;
        setTempEnabled(newState);
        setLastInteraction(Date.now());
        // Immediately commit the state
        commitSettings('temp', newState, humEnabled);
    };

    const toggleHum = () => {
        const newState = !humEnabled;
        setHumEnabled(newState);
        setLastInteraction(Date.now());
        // Immediately commit the state
        commitSettings('hum', tempEnabled, newState);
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
                <div className={`card control-card ${status?.heater ? 'heating' : ''}`}>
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

                    <div className="card-body" style={{
                        transition: 'opacity 0.3s ease',
                        opacity: tempEnabled ? 1 : 0.5,
                        pointerEvents: tempEnabled ? 'auto' : 'none'
                    }}>
                        <SliderControl
                            label={tempEnabled && (status?.setpoints?.temperature ?? 0) > 0 ? `Target: ${tempTarget.toFixed(1)}°C` : 'Target: --'}
                            value={tempTarget}
                            onChange={(val) => {
                                setTempTarget(val);
                                setLastInteraction(Date.now());
                            }}
                            min={10}
                            max={40}
                            unit="°C"
                            step={0.5}
                        />
                        <button
                            className="btn btn-sm btn-primary"
                            style={{ marginTop: '12px', width: '100%' }}
                            onClick={() => {
                                setLastInteraction(Date.now());
                                commitSettings('temp');
                            }}
                            disabled={loading}
                        >
                            {loading ? '...' : 'Aggiorna Temperatura'}
                        </button>
                    </div>
                </div>

                {/* Humidity Card */}
                <div className={`card control-card ${status?.humidifier ? 'humidifying' : ''}`}>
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

                    <div className="card-body" style={{
                        transition: 'opacity 0.3s ease',
                        opacity: humEnabled ? 1 : 0.5,
                        pointerEvents: humEnabled ? 'auto' : 'none'
                    }}>
                        <SliderControl
                            label={humEnabled && (status?.setpoints?.humidity ?? 0) > 0 ? `Target: ${humTarget}%` : 'Target: --'}
                            value={humTarget}
                            onChange={(val) => {
                                setHumTarget(val);
                                setLastInteraction(Date.now());
                            }}
                            min={40}
                            max={90}
                            unit="%"
                            step={1}
                        />
                        <button
                            className="btn btn-sm btn-primary"
                            style={{ marginTop: '12px', width: '100%' }}
                            onClick={() => {
                                setLastInteraction(Date.now());
                                commitSettings('hum');
                            }}
                            disabled={loading}
                        >
                            {loading ? '...' : 'Aggiorna Umidità'}
                        </button>
                    </div>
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
