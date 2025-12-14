// Settings Component
// Advanced settings and PID tuning with elegant design

import { useState } from 'react';
import { apiClient } from '../api/client';
import { SliderControl } from './SliderControl';

export function Settings() {
    const [kp, setKp] = useState(2.0);
    const [ki, setKi] = useState(0.5);
    const [kd, setKd] = useState(1.0);
    const [loading, setLoading] = useState(false);

    const handlePIDUpdate = async () => {
        setLoading(true);
        try {
            await apiClient.setPID(kp, ki, kd);
            alert('Parametri PID aggiornati con successo');
        } catch (error) {
            console.error('Failed to update PID:', error);
            alert('Impossibile aggiornare i parametri PID');
        } finally {
            setLoading(false);
        }
    };

    return (
        <div className="settings">
            <h1 className="page-title">Impostazioni Avanzate</h1>
            <p className="page-subtitle">Configurazione sistema e parametri PID</p>

            {/* PID Tuning Section */}
            <div className="settings-section">
                <h2>Regolazione PID (Avanzato)</h2>
                <p style={{
                    fontSize: 'var(--font-size-sm)',
                    color: 'var(--color-gray-400)',
                    marginBottom: 'var(--space-5)'
                }}>
                    Regola i parametri PID per il controllo della temperatura. I valori predefiniti funzionano bene nella maggior parte dei casi.
                </p>

                <div style={{ display: 'flex', flexDirection: 'column', gap: 'var(--space-4)' }}>
                    <SliderControl
                        label="Proporzionale (Kp)"
                        value={kp}
                        onChange={setKp}
                        min={0}
                        max={10}
                        unit=""
                        step={0.1}
                    />
                    <SliderControl
                        label="Integrale (Ki)"
                        value={ki}
                        onChange={setKi}
                        min={0}
                        max={5}
                        unit=""
                        step={0.1}
                    />
                    <SliderControl
                        label="Derivativo (Kd)"
                        value={kd}
                        onChange={setKd}
                        min={0}
                        max={5}
                        unit=""
                        step={0.1}
                    />
                </div>

                <button
                    onClick={handlePIDUpdate}
                    disabled={loading}
                    className="btn btn-primary"
                    style={{ width: '100%', marginTop: 'var(--space-4)' }}
                >
                    {loading ? 'Aggiornamento...' : 'Aggiorna Parametri PID'}
                </button>
            </div>

            {/* System Information Section */}
            <div className="settings-section">
                <h2>Informazioni Sistema</h2>
                <div style={{
                    display: 'grid',
                    gridTemplateColumns: 'repeat(auto-fit, minmax(200px, 1fr))',
                    gap: 'var(--space-4)'
                }}>
                    <div>
                        <span style={{ color: 'var(--color-gray-400)', fontSize: 'var(--font-size-sm)' }}>
                            Firmware:
                        </span>
                        <br />
                        <span style={{ color: 'var(--color-gray-700)', fontWeight: 600 }}>
                            ESP32 v1.0
                        </span>
                    </div>
                    <div>
                        <span style={{ color: 'var(--color-gray-400)', fontSize: 'var(--font-size-sm)' }}>
                            Sensore:
                        </span>
                        <br />
                        <span style={{ color: 'var(--color-gray-700)', fontWeight: 600 }}>
                            SHT40
                        </span>
                    </div>
                    <div>
                        <span style={{ color: 'var(--color-gray-400)', fontSize: 'var(--font-size-sm)' }}>
                            Frequenza Aggiornamento:
                        </span>
                        <br />
                        <span style={{ color: 'var(--color-gray-700)', fontWeight: 600 }}>
                            1 secondo
                        </span>
                    </div>
                </div>
            </div>

            {/* Safety Limits Section */}
            <div className="settings-section">
                <h2>Limiti di Sicurezza</h2>
                <div style={{
                    display: 'grid',
                    gridTemplateColumns: 'repeat(auto-fit, minmax(200px, 1fr))',
                    gap: 'var(--space-4)'
                }}>
                    <div>
                        <span style={{ color: 'var(--color-gray-400)', fontSize: 'var(--font-size-sm)' }}>
                            Temperatura Massima:
                        </span>
                        <br />
                        <span style={{ color: 'var(--color-gray-700)', fontWeight: 600 }}>
                            45°C
                        </span>
                    </div>
                    <div>
                        <span style={{ color: 'var(--color-gray-400)', fontSize: 'var(--font-size-sm)' }}>
                            Temperatura Minima:
                        </span>
                        <br />
                        <span style={{ color: 'var(--color-gray-700)', fontWeight: 600 }}>
                            10°C
                        </span>
                    </div>
                    <div>
                        <span style={{ color: 'var(--color-gray-400)', fontSize: 'var(--font-size-sm)' }}>
                            Tempo Max Riscaldamento:
                        </span>
                        <br />
                        <span style={{ color: 'var(--color-gray-700)', fontWeight: 600 }}>
                            1 ora
                        </span>
                    </div>
                </div>
            </div>
        </div>
    );
}
