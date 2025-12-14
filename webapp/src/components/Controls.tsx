// Controls Component
// Setpoint sliders and manual control buttons with elegant design

import { useState } from 'react';
import { apiClient } from '../api/client';
import { SliderControl } from './SliderControl';
import { ToggleButton } from './ToggleButton';
import { useMqtt } from '../context/MqttContext';

interface ControlsProps {
    tempSetpoint: number;
    humiditySetpoint: number;
    mode: 'auto' | 'manual';
    heaterState: boolean;
    humidifierState: boolean;
    onUpdate: () => void;
}

export function Controls({
    tempSetpoint,
    humiditySetpoint,
    mode,
    heaterState,
    humidifierState,
    onUpdate
}: ControlsProps) {
    const [localTemp, setLocalTemp] = useState(tempSetpoint);
    const [localHumidity, setLocalHumidity] = useState(humiditySetpoint);
    const [loading, setLoading] = useState(false);

    // MQTT hook
    const { publish, isAuthenticated } = useMqtt();
    const deviceId = 'chamber-001'; // Should be dynamic or from context/config

    const handleSetpointsUpdate = async () => {
        setLoading(true);
        try {
            if (isAuthenticated) {
                // Remote control via MQTT
                publish(`chamber/${deviceId}/set`, JSON.stringify({
                    setpoint_temp: localTemp,
                    setpoint_hum: localHumidity
                }));
                // We don't call onUpdate() because we wait for telemetry to update status
            } else {
                // Local control via API
                await apiClient.setSetpoints(localTemp, localHumidity);
                onUpdate();
            }
        } catch (error) {
            console.error('Failed to update setpoints:', error);
            alert('Impossibile aggiornare i setpoint');
        } finally {
            setLoading(false);
        }
    };

    const handleModeToggle = async () => {
        setLoading(true);
        try {
            const newMode = mode === 'auto' ? 'manual' : 'auto';

            if (isAuthenticated) {
                publish(`chamber/${deviceId}/set`, JSON.stringify({
                    mode: newMode
                }));
            } else {
                await apiClient.setMode(newMode);
                onUpdate();
            }
        } catch (error) {
            console.error('Failed to change mode:', error);
            alert('Impossibile cambiare modalità');
        } finally {
            setLoading(false);
        }
    };

    const handleHeaterToggle = async () => {
        if (mode !== 'manual') {
            alert('Passa prima alla modalità manuale');
            return;
        }
        setLoading(true);
        try {
            if (isAuthenticated) {
                // Need to implement support for this in Firmware MqttManager
                // For now sending raw command
                publish(`chamber/${deviceId}/set`, JSON.stringify({
                    heater: !heaterState
                }));
            } else {
                await apiClient.setHeater(!heaterState);
                onUpdate();
            }
        } catch (error) {
            console.error('Failed to toggle heater:', error);
            alert('Impossibile controllare il riscaldamento');
        } finally {
            setLoading(false);
        }
    };

    const handleHumidifierToggle = async () => {
        if (mode !== 'manual') {
            alert('Passa prima alla modalità manuale');
            return;
        }
        setLoading(true);
        try {
            if (isAuthenticated) {
                publish(`chamber/${deviceId}/set`, JSON.stringify({
                    humidifier: !humidifierState
                }));
            } else {
                await apiClient.setHumidifier(!humidifierState);
                onUpdate();
            }
        } catch (error) {
            console.error('Failed to toggle humidifier:', error);
            alert('Impossibile controllare l\'umidificatore');
        } finally {
            setLoading(false);
        }
    };

    return (
        <div className="controls">
            <h3 className="page-title" style={{ fontSize: 'var(--font-size-2xl)', marginBottom: 'var(--space-6)' }}>
                Controllo Manuale
            </h3>

            {/* Mode Toggle */}
            <div className="card" style={{ marginBottom: 'var(--space-4)' }}>
                <label className="form-label">Modalità di Controllo</label>
                <button
                    onClick={handleModeToggle}
                    disabled={loading}
                    className={`btn ${mode === 'auto' ? 'btn-primary' : 'btn-secondary'}`}
                    style={{ width: '100%' }}
                >
                    {mode === 'auto' ? '🤖 AUTOMATICO' : '🎮 MANUALE'}
                </button>
            </div>

            {/* Setpoint Sliders */}
            <div style={{ display: 'flex', flexDirection: 'column', gap: 'var(--space-4)' }}>
                <SliderControl
                    label="Temperatura Target"
                    value={localTemp}
                    onChange={setLocalTemp}
                    min={15}
                    max={40}
                    unit="°C"
                    step={0.5}
                />
                <SliderControl
                    label="Umidità Target"
                    value={localHumidity}
                    onChange={setLocalHumidity}
                    min={40}
                    max={90}
                    unit="%"
                    step={1}
                />
            </div>

            {/* Update Button */}
            <button
                onClick={handleSetpointsUpdate}
                disabled={loading || (localTemp === tempSetpoint && localHumidity === humiditySetpoint)}
                className="btn btn-primary"
                style={{ width: '100%', marginTop: 'var(--space-4)' }}
            >
                {loading ? 'Aggiornamento...' : 'Applica Impostazioni'}
            </button>

            {/* Manual Controls */}
            <div style={{
                marginTop: 'var(--space-6)',
                paddingTop: 'var(--space-6)',
                borderTop: '1px solid var(--color-gray-200)'
            }}>
                <h4 style={{
                    marginBottom: 'var(--space-4)',
                    color: 'var(--color-gray-700)',
                    fontSize: 'var(--font-size-lg)',
                    fontWeight: 'var(--font-weight-medium)'
                }}>
                    Controlli Manuali
                </h4>
                <div className="grid-3">
                    <ToggleButton
                        label="🔥 Riscaldamento"
                        value={heaterState}
                        onChange={handleHeaterToggle}
                        disabled={loading || mode !== 'manual'}
                    />
                    <ToggleButton
                        label="💨 Umidificatore"
                        value={humidifierState}
                        onChange={handleHumidifierToggle}
                        disabled={loading || mode !== 'manual'}
                    />
                    <ToggleButton
                        label="🌀 Ventola"
                        value={false}
                        onChange={() => { }}
                        disabled={true}
                    />
                </div>
                {mode === 'auto' && (
                    <p style={{
                        fontSize: 'var(--font-size-sm)',
                        color: 'var(--color-gray-400)',
                        fontStyle: 'italic',
                        textAlign: 'center',
                        marginTop: 'var(--space-4)'
                    }}>
                        Passa alla modalità MANUALE per controllare i dispositivi
                    </p>
                )}
            </div>
        </div>
    );
}
