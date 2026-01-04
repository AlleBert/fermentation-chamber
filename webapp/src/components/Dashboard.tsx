// Dashboard Component
// Main dashboard with live data display and split controls for separate target management

import { useState, useEffect } from 'react';
import type { SystemStatus } from '../../../shared/types';
import { MetricCard } from './MetricCard';
import { SliderControl } from './SliderControl';
import { useMqtt } from '../context/MqttContext';
import { apiClient } from '../api/client';
import { Wifi, WifiOff, LogOut, Thermometer, Droplets, Flame, Wind, AlertTriangle, X, Clock } from 'lucide-react';
import type { FermentationPreset } from './Presets';

interface DashboardProps {
    status: SystemStatus | null;
    liveData: { temperature: number; humidity: number } | null;
    connected: boolean; // MQTT/Cloud
    apiConnected: boolean; // Local IP
    onUpdate: () => void;
}

export function Dashboard({ status, liveData, connected, apiConnected, onUpdate }: DashboardProps) {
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

    // Active program state
    const [activeProgram, setActiveProgram] = useState<(FermentationPreset & { startTime: number }) | null>(null);
    const [timeRemaining, setTimeRemaining] = useState(0);

    // Track if we've just interacted to ignore external sync briefly
    const [lastInteraction, setLastInteraction] = useState(0);

    // Load active program from localStorage
    useEffect(() => {
        const stored = localStorage.getItem('active_program');
        if (stored) {
            try {
                const program = JSON.parse(stored);
                setActiveProgram(program);

                // Apply program setpoints immediately
                if (program.temperature !== undefined) {
                    setTempTarget(program.temperature);
                    setTempEnabled(true);
                }
                if (program.humidity !== undefined) {
                    setHumTarget(program.humidity);
                    setHumEnabled(true);
                }

                // Auto-apply settings
                setTimeout(() => {
                    commitSettings('both',
                        program.temperature !== undefined,
                        program.humidity !== undefined
                    );
                }, 500);
            } catch (e) {
                console.error('Failed to load active program:', e);
            }
        }
    }, []);

    // Timer countdown
    useEffect(() => {
        if (!activeProgram) return;

        const interval = setInterval(() => {
            const elapsed = Date.now() - activeProgram.startTime;
            const remaining = (activeProgram.durationMinutes * 60 * 1000) - elapsed;

            if (remaining <= 0) {
                // Program completed - shutdown
                handleCancelProgram();
                clearInterval(interval);
            } else {
                setTimeRemaining(Math.floor(remaining / 1000));
            }
        }, 1000);

        return () => clearInterval(interval);
    }, [activeProgram]);

    // Update local state when status becomes available
    useEffect(() => {
        // Skip sync if we just clicked something (give MQTT 2s to catch up)
        if (Date.now() - lastInteraction < 2000) return;
        // Skip sync if active program is running
        if (activeProgram) return;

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
    }, [status?.setpoints.temperature, status?.setpoints.humidity, lastInteraction, activeProgram]);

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

    const handleCancelProgram = async () => {
        // Stop program
        localStorage.removeItem('active_program');
        setActiveProgram(null);

        // Turn off everything
        setTempEnabled(false);
        setHumEnabled(false);
        await commitSettings('both', false, false);
    };

    const formatTime = (seconds: number) => {
        const h = Math.floor(seconds / 3600);
        const m = Math.floor((seconds % 3600) / 60);
        if (h === 0) return `${m}m`;
        return `${h}h ${m}m`;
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
                    {/* Smart WiFi Icon with Tooltip */}
                    <div className="status-indicator-container">
                        <div
                            className={`status-icon ${connected && apiConnected ? 'status-online' : 'status-offline'}`}
                        >
                            {connected && apiConnected ? <Wifi size={24} /> : <WifiOff size={24} />}

                            {/* Tooltip */}
                            <div className="status-tooltip">
                                <div className="tooltip-item">
                                    <span className={`dot ${connected ? 'bg-success' : 'bg-error'}`}></span>
                                    <span>Cloud: {connected ? 'Connesso' : 'Disconnesso'}</span>
                                </div>
                                <div className="tooltip-item">
                                    <span className={`dot ${apiConnected ? 'bg-success' : 'bg-error'}`}></span>
                                    <span>Locale (IP): {apiConnected ? 'Connesso' : 'Disconnesso'}</span>
                                </div>
                                {status?.wifi?.rssi !== undefined && (
                                    <div className="tooltip-item">
                                        <span className="dot bg-info"></span>
                                        <span>Segnale: {status.wifi.rssi} dBm</span>
                                    </div>
                                )}
                            </div>
                        </div>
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
                        {activeProgram && (
                            <div style={{
                                marginBottom: 'var(--space-4)',
                                padding: 'var(--space-3)',
                                backgroundColor: 'var(--color-primary-light)',
                                borderRadius: 'var(--radius-md)',
                                border: '1px solid var(--color-primary)'
                            }}>
                                <div style={{ fontWeight: 600, marginBottom: 'var(--space-2)', color: 'var(--color-primary)' }}>
                                    Programma: {activeProgram.name}
                                </div>
                                <div style={{ display: 'flex', alignItems: 'center', gap: 'var(--space-2)', fontSize: 'var(--font-size-sm)' }}>
                                    <Clock size={16} />
                                    <span>Tempo rimanente: {formatTime(timeRemaining)}</span>
                                </div>
                            </div>
                        )}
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
                        {activeProgram ? (
                            <button
                                className="btn btn-sm"
                                style={{
                                    marginTop: '12px',
                                    width: '100%',
                                    backgroundColor: 'var(--color-error)',
                                    color: 'white',
                                    display: 'flex',
                                    alignItems: 'center',
                                    justifyContent: 'center',
                                    gap: 'var(--space-2)'
                                }}
                                onClick={handleCancelProgram}
                            >
                                <X size={16} />
                                Annulla Programma
                            </button>
                        ) : (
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
                        )}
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
                        {activeProgram && (
                            <div style={{
                                marginBottom: 'var(--space-4)',
                                padding: 'var(--space-3)',
                                backgroundColor: '#e0f2fe',
                                borderRadius: 'var(--radius-md)',
                                border: '1px solid var(--color-info)'
                            }}>
                                <div style={{ fontWeight: 600, marginBottom: 'var(--space-2)', color: 'var(--color-info)' }}>
                                    Programma: {activeProgram.name}
                                </div>
                                <div style={{ display: 'flex', alignItems: 'center', gap: 'var(--space-2)', fontSize: 'var(--font-size-sm)' }}>
                                    <Clock size={16} />
                                    <span>Tempo rimanente: {formatTime(timeRemaining)}</span>
                                </div>
                            </div>
                        )}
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
                        {activeProgram ? (
                            <button
                                className="btn btn-sm"
                                style={{
                                    marginTop: '12px',
                                    width: '100%',
                                    backgroundColor: 'var(--color-error)',
                                    color: 'white',
                                    display: 'flex',
                                    alignItems: 'center',
                                    justifyContent: 'center',
                                    gap: 'var(--space-2)'
                                }}
                                onClick={handleCancelProgram}
                            >
                                <X size={16} />
                                Annulla Programma
                            </button>
                        ) : (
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
                        )}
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
