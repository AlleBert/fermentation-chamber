import { useState } from 'react';
import { apiClient } from '../api/client';
import { SliderControl } from './SliderControl';
import { TriangleAlert, Brain } from 'lucide-react';
import { useToast } from '../context/ToastContext';
import type { SystemStatus } from '../../../shared/types';

interface SettingsProps {
    status: SystemStatus | null;
}

export function Settings({ status }: SettingsProps) {
    const { showToast } = useToast();
    const [kp, setKp] = useState(2.0);
    const [ki, setKi] = useState(0.5);
    const [kd, setKd] = useState(1.0);
    const [loading, setLoading] = useState(false);

    const [guardianLevel, setGuardianLevel] = useState(0);

    const handleOTAUpdate = async (file: File) => {
        setLoading(true);
        const formData = new FormData();
        formData.append('update', file);

        try {
            // Using apiClient directly if it exports the axios instance, 
            // otherwise we'll need to adjust based on current client.ts
            const response = await apiClient.instance.post('/api/ota', formData, {
                headers: { 'Content-Type': 'multipart/form-data' },
                onUploadProgress: (progressEvent: any) => {
                    const percentCompleted = Math.round((progressEvent.loaded * 100) / (progressEvent.total || 1));
                    const progressBar = document.getElementById('ota-progress');
                    if (progressBar) progressBar.style.width = `${percentCompleted}%`;
                }
            });

            if (response.data.success) {
                showToast('Aggiornamento avviato. Sistema in riavvio...', 'success');
            } else {
                showToast(response.data.message || 'Errore durante l\'aggiornamento', 'error');
            }
        } catch (error) {
            console.error('OTA Update failed:', error);
            showToast('Connessione persa o errore durante l\'aggiornamento. Verifica lo stato tra un minuto.', 'warning');
        } finally {
            setLoading(false);
        }
    };

    const handlePIDUpdate = async () => {
        setLoading(true);
        try {
            await apiClient.setPID(kp, ki, kd);
            showToast('Parametri PID aggiornati con successo', 'success');
        } catch (error) {
            console.error('Failed to update PID:', error);
            showToast('Impossibile aggiornare i parametri PID', 'error');
        } finally {
            setLoading(false);
        }
    };

    const handleGuardianToggle1 = () => {
        if (guardianLevel === 0) setGuardianLevel(1);
        else setGuardianLevel(0);
    };

    const handleGuardianToggle2 = () => {
        if (guardianLevel === 1) setGuardianLevel(2);
        else if (guardianLevel === 2) setGuardianLevel(1);
    };

    return (
        <div className="settings">
            <h1 className="page-title">Impostazioni Avanzate</h1>
            <p className="page-subtitle">Configurazione sistema</p>

            {/* GUARDIAN SECTION */}
            {guardianLevel < 2 && (
                <div className="guardian-container" style={{ padding: '24px', textAlign: 'center' }}>
                    {/* Banner 1 */}
                    <div className="card" style={{ border: '2px solid var(--color-rose)', backgroundColor: '#fff5f5' }}>
                        <div style={{ display: 'flex', alignItems: 'center', justifyContent: 'center', gap: '8px', marginBottom: '16px', color: 'var(--color-rose)' }}>
                            <TriangleAlert size={28} />
                            <h3>ATTENZIONE</h3>
                            <TriangleAlert size={28} />
                        </div>
                        <p style={{ fontSize: '18px', marginBottom: '24px', lineHeight: '1.5' }}>
                            Elli sei sicura di voler modificare le impostazioni di sistema senza aver consultato Alle?
                        </p>

                        <div style={{ display: 'flex', justifyContent: 'center', alignItems: 'center', gap: '12px' }}>
                            <span style={{ fontWeight: 600 }}>SBLOCCA 1</span>
                            <label className="switch">
                                <input
                                    type="checkbox"
                                    checked={guardianLevel > 0}
                                    onChange={handleGuardianToggle1}
                                />
                                <span className={`slider round ${guardianLevel > 0 ? 'bg-green' : 'bg-red'}`}></span>
                            </label>
                        </div>
                    </div>

                    {/* Banner 2 - Appears if Level >= 1 */}
                    {guardianLevel >= 1 && (
                        <div className="card" style={{ marginTop: '24px', border: '2px solid var(--color-warning)', backgroundColor: '#fffbeb' }}>
                            <div style={{ display: 'flex', alignItems: 'center', justifyContent: 'center', gap: '8px', marginBottom: '16px', color: 'var(--color-warning)' }}>
                                <Brain size={28} />
                                <h3>PENSACI BENE...</h3>
                            </div>
                            <p style={{ fontSize: '18px', marginBottom: '24px' }}>
                                Sei proprio sicura?
                            </p>

                            <div style={{ display: 'flex', justifyContent: 'center', alignItems: 'center', gap: '12px' }}>
                                <span style={{ fontWeight: 600 }}>CONFERMA</span>
                                <label className="switch">
                                    <input
                                        type="checkbox"
                                        checked={guardianLevel === 2}
                                        onChange={handleGuardianToggle2}
                                    />
                                    <span className="slider round bg-red"></span>
                                </label>
                            </div>
                        </div>
                    )}
                </div>
            )}


            {/* UNLOCKED CONTENT */}
            {guardianLevel === 2 && (
                <div className="animate-fade-in" style={{ display: 'flex', flexDirection: 'column', gap: 'var(--space-8)' }}>
                    {/* PID Tuning Section */}
                    <div className="settings-section">
                        <h2>Regolazione PID (Avanzato)</h2>
                        <p style={{
                            fontSize: 'var(--font-size-sm)',
                            color: 'var(--color-gray-400)',
                            marginBottom: 'var(--space-5)',
                            lineHeight: '1.6'
                        }}>
                            Regola i parametri PID per il controllo della temperatura.
                        </p>

                        <div style={{ display: 'flex', flexDirection: 'column', gap: 'var(--space-6)' }}>
                            <div className="pid-control-block">
                                <SliderControl
                                    label="Proporzionale (Kp)"
                                    value={kp}
                                    onChange={setKp}
                                    min={0}
                                    max={10}
                                    unit=""
                                    step={0.1}
                                />
                                <p className="helper-text">
                                    Determina la "forza" della reazione all'errore attuale.
                                    <br />
                                    <i>Alto: Reazione rapida ma possibili oscillazioni. Basso: Lento ma stabile.</i>
                                </p>
                            </div>

                            <div className="pid-control-block">
                                <SliderControl
                                    label="Integrale (Ki)"
                                    value={ki}
                                    onChange={setKi}
                                    min={0}
                                    max={5}
                                    unit=""
                                    step={0.1}
                                />
                                <p className="helper-text">
                                    Corregge l'errore accumulato nel tempo (offset).
                                    <br />
                                    <i>Fondamentale per raggiungere esattamente il target. Troppo alto può causare overshoot.</i>
                                </p>
                            </div>

                            <div className="pid-control-block">
                                <SliderControl
                                    label="Derivativo (Kd)"
                                    value={kd}
                                    onChange={setKd}
                                    min={0}
                                    max={5}
                                    unit=""
                                    step={0.1}
                                />
                                <p className="helper-text">
                                    Predice l'errore futuro basandosi sulla velocità di cambiamento.
                                    <br />
                                    <i>Smorza le oscillazioni e stabilizza la temperatura mentre si avvicina al target.</i>
                                </p>
                            </div>
                        </div>

                        <button
                            onClick={handlePIDUpdate}
                            disabled={loading}
                            className="btn btn-primary"
                            style={{ width: '100%', marginTop: 'var(--space-6)' }}
                        >
                            {loading ? 'Aggiornamento...' : 'Salva Parametri PID'}
                        </button>
                    </div>

                    {/* System Information Section (Keep logic but maybe style) */}


                    {/* Firmware Update Section */}
                    <div className="settings-section">
                        <h2>Aggiornamento Firmware</h2>
                        <p style={{
                            fontSize: 'var(--font-size-sm)',
                            color: 'var(--color-gray-400)',
                            marginBottom: 'var(--space-5)',
                            lineHeight: '1.6'
                        }}>
                            Carica un nuovo file <code>firmware.bin</code> per aggiornare il sistema via WiFi.
                        </p>

                        <div className="ota-upload-area" style={{
                            padding: 'var(--space-5)',
                            border: '2px dashed var(--color-gray-200)',
                            borderRadius: 'var(--radius-lg)',
                            backgroundColor: 'white',
                            textAlign: 'center'
                        }}>
                            <input
                                type="file"
                                id="ota-file"
                                accept=".bin"
                                style={{ display: 'none' }}
                                onChange={(e) => {
                                    const file = e.target.files?.[0];
                                    if (file) handleOTAUpdate(file);
                                }}
                            />

                            {loading && (
                                <div style={{ marginBottom: 'var(--space-4)' }}>
                                    <div className="progress-bg" style={{
                                        height: '8px',
                                        backgroundColor: 'var(--color-gray-100)',
                                        borderRadius: '4px',
                                        overflow: 'hidden'
                                    }}>
                                        <div className="progress-bar" id="ota-progress" style={{
                                            height: '100%',
                                            width: '0%',
                                            backgroundColor: 'var(--color-primary)',
                                            transition: 'width 0.3s'
                                        }}></div>
                                    </div>
                                    <p style={{ fontSize: '12px', marginTop: '8px', color: 'var(--color-gray-500)' }}>
                                        Caricamento in corso...
                                    </p>
                                </div>
                            )}

                            <label
                                htmlFor="ota-file"
                                className={`btn ${loading ? 'btn-disabled' : 'btn-primary'}`}
                                style={{
                                    cursor: loading ? 'not-allowed' : 'pointer',
                                    display: 'inline-block',
                                    padding: '12px 24px'
                                }}
                            >
                                {loading ? 'Aggiornamento in corso...' : 'Seleziona Firmware (.bin)'}
                            </label>
                        </div>
                    </div>

                    {/* Safety Limits Section */}
                    <div className="settings-section">
                        <h2>Limiti di Sicurezza</h2>
                        <div style={{ display: 'flex', flexDirection: 'column', gap: 'var(--space-5)' }}>
                            <div className="info-row">
                                <span className="label">Temp. Massima Assoluta</span>
                                <span className="value" style={{ color: 'var(--color-error)' }}>{status?.limits?.tempMax ?? '-'}°C</span>
                            </div>
                            <div className="info-row">
                                <span className="label">Temp. Minima Assoluta</span>
                                <span className="value" style={{ color: 'var(--color-info)' }}>{status?.limits?.tempMin ?? '-'}°C</span>
                            </div>
                            <div className="info-row">
                                <span className="label">Timeout Riscaldatore</span>
                                <span className="value">{status?.limits?.heaterTimeout ?? '-'} min</span>
                            </div>
                            <p className="helper-text" style={{ marginTop: 'var(--space-2)' }}>
                                <i>Questi limiti sono hard-coded nel firmware per sicurezza.</i>
                            </p>
                        </div>
                    </div>

                    {/* System Information Section */}
                    <div className="settings-section">
                        <h2>Informazioni Sistema</h2>
                        <div style={{ display: 'flex', flexDirection: 'column', gap: 'var(--space-5)' }}>
                            <div className="info-row">
                                <span className="label">Firmware</span>
                                <span className="value">{status?.version ? `ESP32 v${status.version}` : 'Sconosciuto'}</span>
                            </div>
                            <div className="info-row">
                                <span className="label">Sensore</span>
                                <span className="value">{status?.sensor ?? 'Sconosciuto'} (I2C 0x44)</span>
                            </div>
                            <div className="info-row">
                                <span className="label">Indirizzo IP</span>
                                <span className="value">{status?.ip ?? 'Non connesso'}</span>
                            </div>
                            <div className="info-row">
                                <span className="label">Uptime</span>
                                <span className="value">{status?.uptime ? `${Math.floor(status.uptime / 3600)}h ${Math.floor((status.uptime % 3600) / 60)}m` : '-'}</span>
                            </div>
                        </div>
                    </div>
                </div>
            )}
        </div >
    );
}
