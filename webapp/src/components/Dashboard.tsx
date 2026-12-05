// Dashboard Component
// Main dashboard with live data display and split controls for separate target management

import { useState, useEffect } from 'react';
import type { SystemStatus } from '../../../shared/types';
import { MetricCard } from './MetricCard';
import { SliderControl } from './SliderControl';
import { useMqtt } from '../context/MqttContext';
import { apiClient } from '../api/client';
import { TEMP_MAX, TEMP_MIN, HUMIDITY_MAX, HUMIDITY_MIN } from '../lib/ranges';
import { isDeviceHosted } from '../api/mode';
import { Wifi, WifiOff, LogOut, Thermometer, Droplets, Flame, Wind, AlertTriangle, X, Clock } from 'lucide-react';
import PowerMonitor from './PowerMonitor';
import { logger } from '../utils/logger';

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
    const { publish, disconnect, telemetry, requestRearm, rearmAck} = useMqtt();
    const deviceId = telemetry?.device_id || 'chamber-001';

    // Track if we've just interacted to ignore external sync briefly
    const [lastInteraction, setLastInteraction] = useState(0);

    // Logic: Derive active program from status
    const activeProgram = status?.active_program?.active ? status.active_program : null;
    const timeRemaining = status?.active_program?.remaining ?? 0;
    const autotuneActive = status?.autotune?.running ?? false;


    // Update local state when status becomes available
    useEffect(() => {
        // Skip sync if we just clicked something (give MQTT 2s to catch up)
        if (Date.now() - lastInteraction < 2000) return;

        if (status) {
            const isProgActive = !!status.active_program?.active;
            const targetT = status.setpoints?.temperature ?? 0;
            const targetH = status.setpoints?.humidity ?? 0;

            // If program is active, we force enabled states to true
            const isTempOn = isProgActive || targetT > 0.1;
            const isHumOn = isProgActive || targetH > 0.1;

            if (isTempOn !== tempEnabled) {
                setTempEnabled(isTempOn);
            }
            if (isHumOn !== humEnabled) {
                setHumEnabled(isHumOn);
            }

            // Sync targets if active and different
            if (isTempOn && Math.abs(targetT - tempTarget) > 0.1) {
                setTempTarget(targetT);
            }
            if (isHumOn && Math.abs(targetH - humTarget) > 0.1) {
                setHumTarget(targetH);
            }
        }
    }, [status?.setpoints?.temperature, status?.setpoints?.humidity, status?.active_program?.active, lastInteraction]);

    useEffect(() => {
        if (status?.pid_debug) {
            logger.pidDebug({
                P: status.pid_debug.p.toFixed(2),
                I: status.pid_debug.i.toFixed(2),
                D: status.pid_debug.d.toFixed(2),
                Total: status.pid_debug.output.toFixed(2),
                Target: status.setpoints.temperature,
                Current: status.temperature
            });
        }
    }, [status?.pid_debug]);

    const commitSettings = async (
        type: 'temp' | 'hum' | 'both',
        forceTempEnabled?: boolean,
        forceHumEnabled?: boolean,
        overrideTemp?: number,
        overrideHum?: number
    ) => {
        logger.info('Updating Dashboard Setpoints', { type, forceTempEnabled, forceHumEnabled, overrideTemp, overrideHum });
        setLoading(true);
        try {
            const payload: any = {};

            // Use provided overrides or fall back to state
            const tEnabled = forceTempEnabled ?? tempEnabled;
            const hEnabled = forceHumEnabled ?? humEnabled;
            const tTarget = overrideTemp ?? tempTarget;
            const hTarget = overrideHum ?? humTarget;

            if (type === 'temp' || type === 'both') {
                payload.temperature = tEnabled ? tTarget : 0;
            }
            if (type === 'hum' || type === 'both') {
                payload.humidity = hEnabled ? hTarget : 0;
            }

            // Always ensure we are in Auto mode if we are setting targets
            payload.mode = 'auto';

            if (!isDeviceHosted) {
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
        setLoading(true);
        try {
            if (!isDeviceHosted) {
                publish(`chamber/${deviceId}/set`, JSON.stringify({ action: 'stop_program' }));
            } else {
                await apiClient.stopProgram();
            }
            onUpdate();
        } catch (error) {
            console.error('Failed to stop program', error);
        } finally {
            setLoading(false);
        }
    };

    const handleCancelAutotune = async () => {
        if (!status?.autotune?.running) return;
        setLoading(true);
        try {
            const autotuneType = status.autotune.type === 'humidity' ? 'humidity' : 'thermal';
            if (isDeviceHosted) {
                await apiClient.abortAutotune(autotuneType);
            } else {
                publish(`chamber/${deviceId}/autotune/set`, JSON.stringify({
                    action: 'abort',
                    type: autotuneType
                }));
            }
        } catch (error) {
            console.error('Failed to cancel autotune', error);
        } finally {
            setLoading(false);
        }
    };

    const handleResetSafety = async () => {
        setLoading(true);
        try {
            await apiClient.resetSafety();
            onUpdate();
        } catch (error) {
            console.error('Failed to reset safety', error);
        } finally {
            setLoading(false);
        }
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
            {status?.pending_rearm && (
                // A reboot restores the targets but never the outputs: 230 V is
                // only closed by a human, from here or from the panel's 3 s hold.
                <div
                    style={{
                        margin: '0 16px 12px',
                        padding: '14px 16px',
                        borderRadius: 'var(--radius-lg)',
                        borderLeft: '4px solid var(--color-warning, #F59E0B)',
                        background: 'rgba(245, 158, 11, 0.12)',
                        display: 'flex',
                        justifyContent: 'space-between',
                        alignItems: 'center',
                        gap: '12px',
                    }}
                >
                    <span style={{ fontSize: '14px' }}>
                        Riavvio rilevato: target ripristinati, uscite disattivate
                    </span>
                    <button
                        className="btn btn-sm btn-primary"
                        onClick={() => {
                            // From the Vercel page the device's HTTP port is
                            // unreachable by design, so the re-arm goes through
                            // the broker instead. Same deliberate action, same
                            // effect: nothing moves until a human confirms.
                            if (isDeviceHosted) {
                                void apiClient.rearm().then(() => setTimeout(onUpdate, 400));
                            } else {
                                requestRearm(`web-${Date.now()}`);
                                setTimeout(onUpdate, 1200);
                            }
                        }}
                    >
                        Riattiva
                    </button>
                    {!isDeviceHosted && rearmAck && (
                        <span style={{ fontSize: 12, opacity: 0.75 }}>
                            {rearmAck.applied
                                ? 'riarmo applicato dal dispositivo'
                                : `riarmo non applicato: ${rearmAck.reason ?? 'motivo sconosciuto'}`}
                        </span>
                    )}
                </div>
            )}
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
                    {/* Power Consumption Monitor */}
                    <PowerMonitor
                        heaterActive={status?.heater ?? false}
                        heaterPower={status?.heater_power ?? 0}
                        cycleEnergy={status?.cycle_energy ?? 0}
                        cycleCost={status?.cycle_cost ?? 0}
                    />

                    {/* WiFi Icon (Simple MQTT Status) */}
                    <div style={{
                        color: connected ? 'var(--color-success)' : 'var(--color-error)',
                        display: 'flex',
                        alignItems: 'center'
                    }}
                        title={connected ? "Controller raggiungibile" : "Controller non raggiungibile"}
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
            <div className="controls-section" style={{ display: 'flex', flexDirection: 'column', gap: 'var(--space-5)' }}>

                {/* Minimal Active Program Banner */}
                {activeProgram && (
                    <div className="glass" style={{
                        padding: 'var(--space-3) var(--space-4)',
                        borderRadius: 'var(--radius-lg)',
                        display: 'flex',
                        alignItems: 'center',
                        justifyContent: 'space-between',
                        borderLeft: '4px solid var(--color-primary)',
                        marginBottom: 'var(--space-1)'
                    }}>
                        <div style={{ display: 'flex', alignItems: 'center', gap: 'var(--space-3)' }}>
                            <div style={{
                                width: '32px',
                                height: '32px',
                                borderRadius: '50%',
                                backgroundColor: 'var(--color-primary-light)',
                                display: 'flex',
                                alignItems: 'center',
                                justifyContent: 'center'
                            }}>
                                <Clock size={16} style={{ color: 'var(--color-primary)' }} />
                            </div>
                            <div>
                                <div style={{ fontSize: 'var(--font-size-xs)', fontWeight: 700, color: 'var(--color-gray-500)', textTransform: 'uppercase', letterSpacing: '0.05em', lineHeight: 1 }}>In Corso</div>
                                <div style={{ fontSize: 'var(--font-size-sm)', fontWeight: 600, color: 'var(--color-gray-900)' }}>{activeProgram.name}</div>
                            </div>
                        </div>
                        <div style={{ textAlign: 'right', display: 'flex', alignItems: 'center', gap: 'var(--space-4)' }}>
                            <div>
                                <div style={{ fontSize: 'var(--font-size-xs)', fontWeight: 700, color: 'var(--color-gray-500)', textTransform: 'uppercase', letterSpacing: '0.05em', lineHeight: 1 }}>Rimanente</div>
                                <div style={{ fontSize: 'var(--font-size-sm)', fontWeight: 700, color: 'var(--color-primary)' }}>{formatTime(timeRemaining)}</div>
                            </div>
                            <button
                                onClick={handleCancelProgram}
                                className="btn btn-sm"
                                style={{
                                    backgroundColor: 'var(--color-error)',
                                    color: 'white',
                                    padding: 'var(--space-2) var(--space-4)',
                                    borderRadius: 'var(--radius-md)',
                                    fontSize: 'var(--font-size-xs)',
                                    fontWeight: 700,
                                    border: 'none',
                                    display: 'flex',
                                    alignItems: 'center',
                                    gap: 'var(--space-2)'
                                }}
                            >
                                <X size={14} />
                                Annulla
                            </button>
                        </div>
                    </div>
                )}

                {/* Autotune Banner */}
                {autotuneActive && (
                    <div className="glass" style={{
                        padding: 'var(--space-3) var(--space-4)',
                        borderRadius: 'var(--radius-lg)',
                        display: 'flex',
                        alignItems: 'center',
                        justifyContent: 'space-between',
                        borderLeft: '4px solid var(--color-warning)',
                        marginBottom: 'var(--space-1)'
                    }}>
                        <div style={{ display: 'flex', alignItems: 'center', gap: 'var(--space-3)' }}>
                            <div style={{
                                width: '32px',
                                height: '32px',
                                borderRadius: '50%',
                                backgroundColor: 'var(--color-warning-light)',
                                display: 'flex',
                                alignItems: 'center',
                                justifyContent: 'center'
                            }}>
                                <AlertTriangle size={16} style={{ color: 'var(--color-warning)' }} />
                            </div>
                            <div>
                                <div style={{ fontSize: 'var(--font-size-xs)', fontWeight: 700, color: 'var(--color-gray-500)', textTransform: 'uppercase', letterSpacing: '0.05em', lineHeight: 1 }}>Calibrazione</div>
                                <div style={{ fontSize: 'var(--font-size-sm)', fontWeight: 600, color: 'var(--color-gray-900)' }}>
                                    {status?.autotune?.type === 'humidity' ? 'Controllo Umidità' : 'Controllo Termico'} in corso ({status?.autotune?.progress}%)
                                </div>
                            </div>
                        </div>
                        <button
                            onClick={handleCancelAutotune}
                            className="btn btn-sm"
                            style={{
                                backgroundColor: 'var(--color-error)',
                                color: 'white',
                                padding: 'var(--space-2) var(--space-4)',
                                borderRadius: 'var(--radius-md)',
                                fontSize: 'var(--font-size-xs)',
                                fontWeight: 700,
                                border: 'none',
                                display: 'flex',
                                alignItems: 'center',
                                gap: 'var(--space-2)'
                            }}
                        >
                            <X size={14} />
                            Stop
                        </button>
                    </div>
                )}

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
                        opacity: (tempEnabled && !autotuneActive) ? 1 : 0.5,
                        pointerEvents: (tempEnabled && !autotuneActive) ? 'auto' : 'none'
                    }}>
                        <SliderControl
                            label={tempEnabled && (status?.setpoints?.temperature ?? 0) > 0 ? `Target: ${tempTarget.toFixed(1)}°C` : 'Target: --'}
                            value={tempTarget}
                            onChange={(val) => {
                                setTempTarget(val);
                                setLastInteraction(Date.now());
                            }}
                            min={TEMP_MIN}
                            max={TEMP_MAX}
                            unit="°C"
                            step={0.5}
                        />
                        <button
                            className="btn btn-sm btn-primary"
                            style={{
                                marginTop: '12px',
                                width: '100%',
                                opacity: activeProgram ? 0.6 : 1,
                                cursor: activeProgram ? 'not-allowed' : 'pointer'
                            }}
                            onClick={() => {
                                if (activeProgram) return;
                                setLastInteraction(Date.now());
                                commitSettings('temp');
                            }}
                            disabled={loading || !!activeProgram}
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
                        opacity: (humEnabled && !autotuneActive) ? 1 : 0.5,
                        pointerEvents: (humEnabled && !autotuneActive) ? 'auto' : 'none'
                    }}>
                        <SliderControl
                            label={humEnabled && (status?.setpoints?.humidity ?? 0) > 0 ? `Target: ${humTarget}%` : 'Target: --'}
                            value={humTarget}
                            onChange={(val) => {
                                setHumTarget(val);
                                setLastInteraction(Date.now());
                            }}
                            min={HUMIDITY_MIN}
                            max={HUMIDITY_MAX}
                            unit="%"
                            step={1}
                        />
                        <button
                            className="btn btn-sm btn-primary"
                            style={{
                                marginTop: '12px',
                                width: '100%',
                                opacity: activeProgram ? 0.6 : 1,
                                cursor: activeProgram ? 'not-allowed' : 'pointer'
                            }}
                            onClick={() => {
                                if (activeProgram) return;
                                setLastInteraction(Date.now());
                                commitSettings('hum');
                            }}
                            disabled={loading || !!activeProgram}
                        >
                            {loading ? '...' : 'Aggiorna Umidità'}
                        </button>
                    </div>
                </div>

            </div>

            {/* Errors Display */}
            {
                status?.errors && status.errors.length > 0 && (
                    <div className="error-banner">
                        <div style={{ display: 'flex', alignItems: 'center', gap: '8px', marginBottom: '8px' }}>
                            <AlertTriangle size={20} color="var(--color-error)" />
                            <h4 style={{ margin: 0 }}>Avvisi</h4>
                            <button
                                className="btn btn-sm"
                                style={{ marginLeft: 'auto' }}
                                onClick={handleResetSafety}
                                disabled={loading}
                                title="Azzera un blocco di emergenza rimasto attivo"
                            >
                                Reset emergenza
                            </button>
                        </div>
                        {status.errors.map((error, idx) => (
                            <div key={idx}>{error}</div>
                        ))}
                    </div>
                )
            }
        </div >
    );
}
