import { useState, useEffect, useRef } from 'react';
import { apiClient } from '../api/client';
import { SliderControl } from './SliderControl';
import { TriangleAlert, Brain, Zap, Download } from 'lucide-react';
import { useToast } from '../context/ToastContext';
import { useMqtt } from '../context/MqttContext';
import { logger } from '../utils/logger';
import type { SystemStatus } from '../../../shared/types';

interface SettingsProps {
    status: SystemStatus | null;
}

export function Settings({ status }: SettingsProps) {
    const { showToast } = useToast();
    const { publish, pidParams } = useMqtt();
    const [loading, setLoading] = useState(false);
    const [showResetModal, setShowResetModal] = useState(false);
    const pendingVersion = useRef<number>(0);

    // Optimistic UI & synchronization lock
    const [isLockActive, setIsLockActive] = useState(false);
    const [localPid, setLocalPid] = useState({
        kp: pidParams?.kp ?? status?.pid?.kp ?? 2.0,
        ki: pidParams?.ki ?? status?.pid?.ki ?? 0.5,
        kd: pidParams?.kd ?? status?.pid?.kd ?? 1.0
    });

    const lockTimeoutRef = useRef<NodeJS.Timeout | null>(null);

    const [guardianLevel, setGuardianLevel] = useState(0);

    // Sync with external updates (MQTT status)
    useEffect(() => {
        const sourcePid = pidParams || status?.pid;
        if (sourcePid && !isLockActive) {
            logger.state('Settings', 'Updating local sliders from context', sourcePid);
            setLocalPid({
                kp: sourcePid.kp,
                ki: sourcePid.ki,
                kd: sourcePid.kd
            });
        }
    }, [pidParams, status?.pid, isLockActive]);

    useEffect(() => {
        if (pidParams) {
            logger.state('Settings', 'Received NEW pidParams from Context', pidParams);
        }
    }, [pidParams]);

    // Confirmation Toast Logic
    useEffect(() => {
        if (pidParams?.ver) {
            logger.pid(`Device Feedback: RECEIVED ver=${pidParams.ver} (Pending: ${pendingVersion.current})`);

            if (pendingVersion.current && pidParams.ver === pendingVersion.current) {
                logger.pid(`SUCCESS: Versions match. Showing confirmation toast.`);
                showToast('I parametri PID sono stati correttamente modificati', 'success');
                pendingVersion.current = 0; // Reset
                setIsLockActive(false);     // Fast-release lock
            } else if (pendingVersion.current) {
                logger.pid(`WAIT: Received version doesn't match pending. Data might be from another client or old.`);
            }
        }
    }, [pidParams?.ver, showToast]);

    // Autotune state
    const [autotuneRunning, setAutotuneRunning] = useState(false);
    const [autotuneState, setAutotuneState] = useState('Idle');
    const [autotuneProgress, setAutotuneProgress] = useState(0);
    const [autotuneResults, setAutotuneResults] = useState<any>(null);

    // Poll autotune status when running
    useEffect(() => {
        if (!autotuneRunning) return;

        const interval = setInterval(async () => {
            try {
                const response = await apiClient.instance.get('/api/autotune/status');
                setAutotuneState(response.data.state);
                setAutotuneProgress(response.data.progress);
                setAutotuneRunning(response.data.running);

                // If completed, fetch results
                if (!response.data.running && response.data.progress === 100) {
                    const resultsResponse = await apiClient.instance.get('/api/autotune/results');
                    setAutotuneResults(resultsResponse.data);
                }
            } catch (error) {
                console.error('Failed to fetch autotune status:', error);
            }
        }, 2000); // Poll every 2 seconds

        return () => clearInterval(interval);
    }, [autotuneRunning]);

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

    const handlePIDUpdate = async (overriddenPid?: typeof localPid) => {
        const targetPid = overriddenPid || localPid;
        setLoading(true);
        logger.pid('ACTION: User clicked SAVE. Publishing values:', targetPid);

        // UX Lock: prevent incoming stats from overwriting while saving
        setIsLockActive(true);
        if (lockTimeoutRef.current) clearTimeout(lockTimeoutRef.current);
        lockTimeoutRef.current = setTimeout(() => setIsLockActive(false), 3000);

        try {
            const topic = `chamber/${status?.device_id}/pid/set`;
            const version = Date.now();
            pendingVersion.current = version;

            // MqttContext.publish will inject this version if we don't, 
            // but we want to control it here to match with pendingVersion.
            const payload = { ...targetPid, ver: version };
            logger.pid('SENDING PAYLOAD:', payload);
            const message = JSON.stringify(payload);

            publish(topic, message);
            showToast('Richiesta aggiornamento PID inviata', 'success');
        } catch (error) {
            console.error('[PID SYNC] ERROR: Failed to publish update:', error);
            showToast('Impossibile aggiornare i parametri PID', 'error');
        } finally {
            setLoading(false);
        }
    };

    // Slider specific update with lock - NO AUTO PUBLISH
    const handleSliderChange = (key: keyof typeof localPid, value: number) => {
        // 1. Update local state for instant feedback
        const nextPid = { ...localPid, [key]: value };
        setLocalPid(nextPid);

        // 2. Activate UX lock to prevent "bouncing" when firmware sends its (maybe old) status
        setIsLockActive(true);
        if (lockTimeoutRef.current) clearTimeout(lockTimeoutRef.current);
        lockTimeoutRef.current = setTimeout(() => {
            setIsLockActive(false);
        }, 3000);

        // AUTO-SAVE REMOVED per richiesta utente
    };

    const handlePIDReset = async () => {
        setShowResetModal(false);
        setLoading(true);
        try {
            // Optimistic reset
            const defaultPid = { kp: 2.0, ki: 0.5, kd: 1.0 };
            setLocalPid(defaultPid);
            setIsLockActive(true);

            const topic = `chamber/${status?.device_id}/pid/set`;
            const message = JSON.stringify({ reset: true });
            publish(topic, message);
            showToast('Richiesta ripristino PID inviata', 'success');
        } catch (error) {
            console.error('Failed to reset PID:', error);
            showToast('Impossibile ripristinare i parametri PID', 'error');
        } finally {
            setLoading(false);
        }
    };

    const handleAutotuneStart = async () => {
        try {
            const response = await apiClient.instance.post('/api/autotune/start');
            if (response.data.success) {
                setAutotuneRunning(true);
                showToast('Calibrazione PID avviata', 'success');
            } else {
                showToast(response.data.message || 'Impossibile avviare la calibrazione', 'error');
            }
        } catch (error) {
            console.error('Failed to start autotune:', error);
            showToast('Errore durante l\'avvio della calibrazione', 'error');
        }
    };

    const handleAutotuneAbort = async () => {
        try {
            const response = await apiClient.instance.post('/api/autotune/abort');
            if (response.data.success) {
                setAutotuneRunning(false);
                showToast('Calibrazione interrotta', 'warning');
            } else {
                showToast(response.data.message || 'Impossibile interrompere la calibrazione', 'error');
            }
        } catch (error) {
            console.error('Failed to abort autotune:', error);
            showToast('Errore durante l\'interruzione', 'error');
        }
    };

    const handleDownloadLog = async () => {
        try {
            const response = await apiClient.instance.get('/api/autotune/log');
            const blob = new Blob([response.data], { type: 'text/csv' });
            const url = window.URL.createObjectURL(blob);
            const a = document.createElement('a');
            a.href = url;
            a.download = 'autotune_log.csv';
            document.body.appendChild(a);
            a.click();
            window.URL.revokeObjectURL(url);
            document.body.removeChild(a);
            showToast('Log scaricato con successo', 'success');
        } catch (error) {
            console.error('Failed to download log:', error);
            showToast('Impossibile scaricare il log', 'error');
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
                                    value={localPid.kp}
                                    onChange={(val) => handleSliderChange('kp', val)}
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
                                    value={localPid.ki}
                                    onChange={(val) => handleSliderChange('ki', val)}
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
                                    value={localPid.kd}
                                    onChange={(val) => handleSliderChange('kd', val)}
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

                        <div style={{ display: 'flex', gap: 'var(--space-3)', marginTop: 'var(--space-6)' }}>
                            <button
                                onClick={() => setShowResetModal(true)}
                                disabled={loading}
                                className="btn btn-secondary"
                                style={{ flex: 1 }}
                                title="Ripristina valori di fabbrica (2.0, 0.5, 1.0)"
                            >
                                Ripristina Originali
                            </button>
                            <button
                                onClick={() => handlePIDUpdate()}
                                disabled={loading}
                                className="btn btn-primary"
                                style={{ flex: 2 }}
                            >
                                {loading ? 'Aggiornamento...' : 'Salva Parametri PID'}
                            </button>
                        </div>
                    </div>

                    {/* PID Autotune Section */}
                    <div className="settings-section">
                        <div style={{ display: 'flex', alignItems: 'center', gap: 'var(--space-3)', marginBottom: 'var(--space-4)' }}>
                            <Zap size={24} style={{ color: 'var(--color-primary)' }} />
                            <h2 style={{ margin: 0 }}>Calibrazione Automatica PID</h2>
                        </div>
                        <p style={{
                            fontSize: 'var(--font-size-sm)',
                            color: 'var(--color-gray-400)',
                            marginBottom: 'var(--space-5)',
                            lineHeight: '1.6'
                        }}>
                            Il sistema analizzerà la risposta termica della camera e calcolerà automaticamente i parametri PID ottimali.
                        </p>

                        {/* Warning Box */}
                        <div style={{
                            padding: 'var(--space-4)',
                            backgroundColor: '#fff5f5',
                            border: '1px solid var(--color-rose)',
                            borderRadius: 'var(--radius-md)',
                            marginBottom: 'var(--space-5)'
                        }}>
                            <div style={{ display: 'flex', alignItems: 'center', gap: 'var(--space-2)', marginBottom: 'var(--space-2)' }}>
                                <TriangleAlert size={20} style={{ color: 'var(--color-rose)' }} />
                                <strong style={{ color: 'var(--color-rose)' }}>Requisiti Importanti</strong>
                            </div>
                            <ul style={{ margin: 0, paddingLeft: 'var(--space-5)', fontSize: 'var(--font-size-sm)', color: 'var(--color-gray-600)' }}>
                                <li>La camera deve essere completamente <strong>vuota</strong></li>
                                <li>Durata stimata: <strong>30-45 minuti</strong></li>
                                <li>Non aprire la camera durante il processo</li>
                                <li>L'umidificatore sarà automaticamente disattivato</li>
                            </ul>
                        </div>

                        {/* Status Display */}
                        {autotuneRunning && (
                            <div style={{
                                padding: 'var(--space-4)',
                                backgroundColor: 'var(--color-gray-50)',
                                borderRadius: 'var(--radius-md)',
                                marginBottom: 'var(--space-5)'
                            }}>
                                <div style={{ marginBottom: 'var(--space-3)' }}>
                                    <div style={{ display: 'flex', justifyContent: 'space-between', marginBottom: 'var(--space-2)' }}>
                                        <span style={{ fontWeight: 600 }}>Stato: {autotuneState}</span>
                                        <span style={{ color: 'var(--color-primary)' }}>{autotuneProgress}%</span>
                                    </div>
                                    <div style={{
                                        height: '8px',
                                        backgroundColor: 'var(--color-gray-200)',
                                        borderRadius: '4px',
                                        overflow: 'hidden'
                                    }}>
                                        <div style={{
                                            height: '100%',
                                            width: `${autotuneProgress}%`,
                                            backgroundColor: 'var(--color-primary)',
                                            transition: 'width 0.3s ease'
                                        }}></div>
                                    </div>
                                </div>
                                <p style={{ fontSize: 'var(--font-size-sm)', color: 'var(--color-gray-500)', margin: 0 }}>
                                    Il processo è in corso. Non interrompere l'alimentazione.
                                </p>
                            </div>
                        )}

                        {/* Results Display */}
                        {autotuneResults && autotuneResults.success && (
                            <div style={{
                                padding: 'var(--space-4)',
                                backgroundColor: '#f0fdf4',
                                border: '1px solid var(--color-success)',
                                borderRadius: 'var(--radius-md)',
                                marginBottom: 'var(--space-5)'
                            }}>
                                <h3 style={{ marginTop: 0, marginBottom: 'var(--space-3)', color: 'var(--color-success)' }}>
                                    ✓ Calibrazione Completata
                                </h3>
                                <div style={{ display: 'grid', gridTemplateColumns: '1fr 1fr 1fr', gap: 'var(--space-4)' }}>
                                    <div>
                                        <div style={{ fontSize: 'var(--font-size-sm)', color: 'var(--color-gray-500)' }}>Kp</div>
                                        <div style={{ fontSize: 'var(--font-size-lg)', fontWeight: 600 }}>{autotuneResults.pid.Kp.toFixed(2)}</div>
                                    </div>
                                    <div>
                                        <div style={{ fontSize: 'var(--font-size-sm)', color: 'var(--color-gray-500)' }}>Ki</div>
                                        <div style={{ fontSize: 'var(--font-size-lg)', fontWeight: 600 }}>{autotuneResults.pid.Ki.toFixed(2)}</div>
                                    </div>
                                    <div>
                                        <div style={{ fontSize: 'var(--font-size-sm)', color: 'var(--color-gray-500)' }}>Kd</div>
                                        <div style={{ fontSize: 'var(--font-size-lg)', fontWeight: 600 }}>{autotuneResults.pid.Kd.toFixed(2)}</div>
                                    </div>
                                </div>
                                {autotuneResults.model && (
                                    <div style={{ marginTop: 'var(--space-3)', paddingTop: 'var(--space-3)', borderTop: '1px solid var(--color-gray-200)' }}>
                                        <div style={{ fontSize: 'var(--font-size-sm)', color: 'var(--color-gray-600)' }}>
                                            Dead Time: {autotuneResults.model.deadTime.toFixed(1)}s |
                                            Time Constant: {autotuneResults.model.timeConstant.toFixed(1)}s |
                                            Process Gain: {autotuneResults.model.processGain.toFixed(3)}
                                        </div>
                                    </div>
                                )}
                                <button
                                    onClick={handleDownloadLog}
                                    className="btn btn-secondary"
                                    style={{ marginTop: 'var(--space-3)', display: 'flex', alignItems: 'center', gap: 'var(--space-2)' }}
                                >
                                    <Download size={16} />
                                    Scarica Log Dati (CSV)
                                </button>
                            </div>
                        )}

                        {/* Error Display */}
                        {autotuneResults && !autotuneResults.success && (
                            <div style={{
                                padding: 'var(--space-4)',
                                backgroundColor: '#fef2f2',
                                border: '1px solid var(--color-error)',
                                borderRadius: 'var(--radius-md)',
                                marginBottom: 'var(--space-5)'
                            }}>
                                <h3 style={{ marginTop: 0, marginBottom: 'var(--space-2)', color: 'var(--color-error)' }}>
                                    ✗ Calibrazione Fallita
                                </h3>
                                <p style={{ margin: 0, fontSize: 'var(--font-size-sm)' }}>
                                    {autotuneResults.error || 'Errore sconosciuto'}
                                </p>
                            </div>
                        )}

                        {/* Control Buttons */}
                        <div style={{ display: 'flex', gap: 'var(--space-3)' }}>
                            <button
                                onClick={handleAutotuneStart}
                                disabled={autotuneRunning}
                                className={`btn ${autotuneRunning ? 'btn-disabled' : 'btn-primary'}`}
                                style={{ flex: 1 }}
                            >
                                {autotuneRunning ? 'Calibrazione in Corso...' : 'Avvia Calibrazione'}
                            </button>
                            {autotuneRunning && (
                                <button
                                    onClick={handleAutotuneAbort}
                                    className="btn btn-secondary"
                                    style={{ flex: 1 }}
                                >
                                    Interrompi
                                </button>
                            )}
                        </div>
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
                            <br />
                            <span style={{ color: 'var(--color-warning)', fontWeight: 600 }}>
                                Nota: L'aggiornamento è possibile solo se collegati direttamente all'IP:
                                {status?.ip ? (
                                    <a href={`http://${status.ip}`} target="_blank" rel="noopener noreferrer" style={{ color: 'var(--color-primary)', marginLeft: '4px', textDecoration: 'underline' }}>
                                        {status.ip}
                                    </a>
                                ) : ' (non rilevato)'}
                            </span>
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
                                <span className="value">
                                    {status?.ip ? (
                                        <a href={`http://${status.ip}`} target="_blank" rel="noopener noreferrer" style={{ color: 'var(--color-primary)', textDecoration: 'underline' }}>
                                            {status.ip}
                                        </a>
                                    ) : 'Non connesso'}
                                </span>
                            </div>
                            <div className="info-row">
                                <span className="label">Uptime</span>
                                <span className="value">{status?.uptime ? `${Math.floor(status.uptime / 3600)}h ${Math.floor((status.uptime % 3600) / 60)}m` : '-'}</span>
                            </div>
                        </div>
                    </div>
                </div>
            )}

            {/* RESET CONFIRMATION MODAL */}
            {showResetModal && (
                <div className="modal-overlay animate-fade-in" style={{
                    position: 'fixed',
                    top: 0,
                    left: 0,
                    right: 0,
                    bottom: 0,
                    backgroundColor: 'rgba(0, 0, 0, 0.6)',
                    backdropFilter: 'blur(4px)',
                    display: 'flex',
                    alignItems: 'center',
                    justifyContent: 'center',
                    zIndex: 2000,
                    padding: 'var(--space-4)'
                }}>
                    <div className="animate-scale-up" style={{
                        backgroundColor: 'white',
                        maxWidth: '400px',
                        width: '90%',
                        padding: 'var(--space-8)',
                        textAlign: 'center',
                        borderRadius: 'var(--radius-xl)',
                        boxShadow: 'var(--shadow-lg)'
                    }}>
                        <div style={{
                            width: '60px',
                            height: '60px',
                            borderRadius: '50%',
                            backgroundColor: '#fee2e2',
                            display: 'flex',
                            alignItems: 'center',
                            justifyContent: 'center',
                            margin: '0 auto var(--space-4)'
                        }}>
                            <TriangleAlert size={30} style={{ color: 'var(--color-error)' }} />
                        </div>

                        <h3 style={{ margin: '0 0 var(--space-2)', fontSize: 'var(--font-size-xl)', color: 'var(--color-gray-900)' }}>
                            Ripristina Parametri
                        </h3>
                        <p style={{
                            color: 'var(--color-gray-500)',
                            fontSize: 'var(--font-size-base)',
                            lineHeight: '1.5',
                            margin: '0 0 var(--space-8)'
                        }}>
                            Sei sicuro di voler ripristinare i parametri PID ai valori di fabbrica? <br />
                            <strong style={{ color: 'var(--color-gray-900)' }}>
                                (Kp: 2.0, Ki: 0.5, Kd: 1.0)
                            </strong>
                        </p>

                        <div style={{ display: 'flex', gap: 'var(--space-4)', justifyContent: 'center' }}>
                            <button
                                onClick={() => setShowResetModal(false)}
                                className="btn btn-secondary"
                                style={{ flex: 1, padding: 'var(--space-3) var(--space-6)', borderRadius: 'var(--radius-lg)' }}
                            >
                                Annulla
                            </button>
                            <button
                                onClick={handlePIDReset}
                                className="btn btn-primary"
                                style={{
                                    flex: 1,
                                    padding: 'var(--space-3) var(--space-6)',
                                    borderRadius: 'var(--radius-lg)',
                                    backgroundColor: 'var(--color-error)',
                                    borderColor: 'var(--color-error)'
                                }}
                            >
                                Sì, Ripristina
                            </button>
                        </div>
                    </div>
                </div>
            )}
        </div >
    );
}
