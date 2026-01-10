import { useState, useEffect, useRef } from 'react';
import { SliderControl } from './SliderControl';
import { TriangleAlert, Zap, Flame, Droplets, RotateCcw } from 'lucide-react';
import { apiClient } from '../api/client';
import { useMqtt } from '../context/MqttContext';
import { useToast } from '../context/ToastContext';
import { logger } from '../utils/logger';
import { SystemStatus } from '../../../shared/types';

interface PIDControlCardProps {
    status: SystemStatus | null;
}

export function PIDControlCard({ status }: PIDControlCardProps) {
    const { showToast } = useToast();
    const { publish, pidParams } = useMqtt();
    const [activeTab, setActiveTab] = useState<'temp' | 'hum'>('temp');
    const [loading, setLoading] = useState(false);

    // --- THERMAL PID STATE ---
    const [localPid, setLocalPid] = useState({
        kp: pidParams?.kp ?? status?.pid?.kp ?? 2.0,
        ki: pidParams?.ki ?? status?.pid?.ki ?? 0.5,
        kd: pidParams?.kd ?? status?.pid?.kd ?? 1.0
    });
    const [showResetModal, setShowResetModal] = useState(false);

    // --- HUMIDITY PI STATE ---
    const [localHumPid, setLocalHumPid] = useState({
        kp: pidParams?.humidity_pid?.kp ?? status?.humidity_pid?.kp ?? 5.0,
        ki: pidParams?.humidity_pid?.ki ?? status?.humidity_pid?.ki ?? 0.1
    });
    const [showHumResetModal, setShowHumResetModal] = useState(false);

    // --- AUTOTUNE STATE ---
    const [autotuneRunning, setAutotuneRunning] = useState(false);
    const [autotuneState, setAutotuneState] = useState('Idle');
    const [autotuneProgress, setAutotuneProgress] = useState(0);
    const [autotuneResults, setAutotuneResults] = useState<any>(null);

    const [humAutotuneRunning, setHumAutotuneRunning] = useState(false);
    const [humAutotuneState, setHumAutotuneState] = useState(0);
    const [humAutotuneProgress, setHumAutotuneProgress] = useState(0);
    const [humAutotuneResults, setHumAutotuneResults] = useState<any>(null);

    // --- LOCKING & SYNC ---
    const [isLockActive, setIsLockActive] = useState(false);
    const lockTimeoutRef = useRef<NodeJS.Timeout | null>(null);
    const pendingVersion = useRef<number>(0);

    // 1. Sync local sliders with incoming data (unless User is editing)
    useEffect(() => {
        const sourcePid = pidParams || status?.pid;
        if (sourcePid && !isLockActive) {
            setLocalPid({
                kp: sourcePid.kp,
                ki: sourcePid.ki,
                kd: sourcePid.kd
            });
            if (sourcePid.humidity_pid) {
                setLocalHumPid({
                    kp: sourcePid.humidity_pid.kp,
                    ki: sourcePid.humidity_pid.ki
                });
            }
        }
    }, [pidParams, status?.pid, isLockActive]);

    // 2. Feedback Confirmation Logic
    useEffect(() => {
        if (pidParams?.ver) {
            if (pendingVersion.current && pidParams.ver === pendingVersion.current) {
                showToast('Parametri modificati con successo', 'success');
                pendingVersion.current = 0;
                setIsLockActive(false);
            }
        }
    }, [pidParams?.ver, showToast]);

    // 3. Autotune Pollers
    // Thermal
    useEffect(() => {
        if (!autotuneRunning) return;
        const interval = setInterval(async () => {
            try {
                const response = await apiClient.instance.get('/api/autotune/status');
                setAutotuneState(response.data.state);
                setAutotuneProgress(response.data.progress);
                setAutotuneRunning(response.data.running);
                if (!response.data.running && response.data.progress === 100) {
                    const res = await apiClient.instance.get('/api/autotune/results');
                    setAutotuneResults(res.data);
                }
            } catch (error) {
                console.error('Autotune poll error', error);
            }
        }, 3000);
        return () => clearInterval(interval);
    }, [autotuneRunning]);

    // Humidity
    useEffect(() => {
        if (!humAutotuneRunning) return;
        const interval = setInterval(async () => {
            try {
                const response = await apiClient.instance.get('/api/autotune/humidity/status');
                setHumAutotuneState(response.data.state);
                setHumAutotuneProgress(response.data.progress);
                setHumAutotuneRunning(response.data.running);
                if (!response.data.running && response.data.progress === 100) {
                    const res = await apiClient.instance.get('/api/autotune/humidity/results');
                    setHumAutotuneResults(res.data);
                }
            } catch (error) {
                console.error('Hum Autotune poll error', error);
            }
        }, 2000);
        return () => clearInterval(interval);
    }, [humAutotuneRunning]);


    // --- HANDLERS ---
    const activateLock = () => {
        setIsLockActive(true);
        if (lockTimeoutRef.current) clearTimeout(lockTimeoutRef.current);
        lockTimeoutRef.current = setTimeout(() => setIsLockActive(false), 3000);
    };

    const handleSliderChange = (type: 'temp' | 'hum', key: string, value: number) => {
        if (type === 'temp') {
            setLocalPid(prev => ({ ...prev, [key]: value }));
        } else {
            setLocalHumPid(prev => ({ ...prev, [key]: value }));
        }
        activateLock();
    };

    const handleUpdate = async (type: 'temp' | 'hum') => {
        setLoading(true);
        activateLock();
        const version = Date.now();
        pendingVersion.current = version;

        try {
            let topic, payload;
            if (type === 'temp') {
                topic = `chamber/${status?.device_id}/pid/set`;
                payload = { ...localPid, ver: version };
                logger.pid('UPDATING THERMAL PID', payload);
            } else {
                topic = `chamber/${status?.device_id}/pid/humidity/set`;
                payload = { ...localHumPid, ver: version };
                logger.pid('UPDATING HUMIDITY PID', payload);
            }

            publish(topic, JSON.stringify(payload));
            showToast(`Richiesta aggiornamento ${type === 'temp' ? 'Temperatura' : 'Umidità'} inviata`, 'success');
        } catch (e) {
            showToast('Errore durante aggiornamento', 'error');
        } finally {
            setLoading(false);
        }
    };

    const handleReset = async (type: 'temp' | 'hum') => {
        if (type === 'temp') setShowResetModal(false);
        else setShowHumResetModal(false);
        setLoading(true);
        activateLock();

        try {
            const version = Date.now();
            let topic, payload;

            if (type === 'temp') {
                setLocalPid({ kp: 2.0, ki: 0.5, kd: 1.0 });
                topic = `chamber/${status?.device_id}/pid/set`;
                payload = { reset: true, ver: version };
            } else {
                setLocalHumPid({ kp: 5.0, ki: 0.1 });
                topic = `chamber/${status?.device_id}/pid/humidity/set`;
                payload = { reset: true, ver: version };
            }

            publish(topic, JSON.stringify(payload));
            showToast('Richiesta ripristino inviata', 'success');
        } catch (e) {
            showToast('Errore ripristino', 'error');
        } finally {
            setLoading(false);
        }
    };

    const handleAutotuneStart = async (type: 'temp' | 'hum') => {
        try {
            const endpoint = type === 'temp' ? '/api/autotune/start' : '/api/autotune/humidity/start';
            const res = await apiClient.instance.post(endpoint, {}); // Empty body for default setpoint
            if (res.data.success) {
                if (type === 'temp') setAutotuneRunning(true);
                else setHumAutotuneRunning(true);
                showToast('Calibrazione avviata', 'success');
            } else {
                showToast(res.data.message || 'Errore avvio', 'error');
            }
        } catch (e) {
            showToast('Errore API', 'error');
        }
    };

    const handleCancelAutotune = async (type: 'temp' | 'hum') => {
        setLoading(true);
        try {
            if (type === 'hum') {
                await apiClient.abortHumidityAutotune();
                setHumAutotuneRunning(false);
            } else {
                await apiClient.abortAutotune();
                setAutotuneRunning(false);
            }
            showToast('Calibrazione interrotta', 'info');
        } catch (error) {
            console.error('Failed to cancel autotune', error);
            showToast('Errore interruzione', 'error');
        } finally {
            setLoading(false);
        }
    };


    return (
        <div className="settings-section" style={{ minHeight: '600px' }}>
            {/* --- HEADER WITH TOGGLE --- */}
            <div style={{
                display: 'flex',
                justifyContent: 'center',
                marginBottom: 'var(--space-6)',
                borderBottom: '1px solid var(--color-gray-100)',
                paddingBottom: 'var(--space-4)'
            }}>
                <div style={{
                    display: 'flex',
                    backgroundColor: 'var(--color-gray-100)',
                    padding: '4px',
                    borderRadius: 'var(--radius-full)',
                    gap: '4px'
                }}>
                    <button
                        onClick={() => setActiveTab('temp')}
                        style={{
                            display: 'flex', alignItems: 'center', gap: '8px',
                            padding: '8px 24px',
                            borderRadius: 'var(--radius-full)',
                            border: 'none',
                            cursor: 'pointer',
                            backgroundColor: activeTab === 'temp' ? 'white' : 'transparent',
                            color: activeTab === 'temp' ? 'var(--color-primary)' : 'var(--color-gray-500)',
                            boxShadow: activeTab === 'temp' ? 'var(--shadow-sm)' : 'none',
                            fontWeight: 600,
                            transition: 'all 0.2s ease'
                        }}
                    >
                        <Flame size={18} />
                        Termico
                    </button>
                    <button
                        onClick={() => setActiveTab('hum')}
                        style={{
                            display: 'flex', alignItems: 'center', gap: '8px',
                            padding: '8px 24px',
                            borderRadius: 'var(--radius-full)',
                            border: 'none',
                            cursor: 'pointer',
                            backgroundColor: activeTab === 'hum' ? 'white' : 'transparent',
                            color: activeTab === 'hum' ? '#0ea5e9' : 'var(--color-gray-500)',
                            boxShadow: activeTab === 'hum' ? 'var(--shadow-sm)' : 'none',
                            fontWeight: 600,
                            transition: 'all 0.2s ease'
                        }}
                    >
                        <Droplets size={18} />
                        Umidità
                    </button>
                </div>
            </div>

            {/* --- THERMAL PID VIEW --- */}
            {activeTab === 'temp' && (
                <div className="animate-fade-in">
                    <div style={{ marginBottom: 'var(--space-6)' }}>
                        <h2 style={{ marginBottom: 'var(--space-2)' }}>Controllo Temperatura (PID)</h2>
                        <p className="section-desc">Regolazione fine del loop di controllo termico per una stabilità ottimale.</p>

                        <div className="pid-control-block" style={{ marginBottom: '32px' }}>
                            <SliderControl
                                label="Proporzionale (Kp)"
                                value={localPid.kp}
                                onChange={(val) => handleSliderChange('temp', 'kp', val)}
                                min={0} max={20} step={0.1} unit=""
                            />
                            <p className="helper-text" style={{ marginTop: '12px' }}>
                                Reattività del sistema all'errore attuale.<br />
                                <i>Determina quanto velocemente il riscaldatore risponde alle variazioni di temperatura.</i>
                            </p>
                        </div>

                        <div className="pid-control-block" style={{ marginBottom: '32px' }}>
                            <SliderControl
                                label="Integrale (Ki)"
                                value={localPid.ki}
                                onChange={(val) => handleSliderChange('temp', 'ki', val)}
                                min={0} max={5} step={0.01} unit=""
                            />
                            <p className="helper-text" style={{ marginTop: '12px' }}>
                                Corregge l'errore accumulato nel tempo (offset).<br />
                                <i>Fondamentale per raggiungere esattamente il target. Troppo alto può causare overshoot.</i>
                            </p>
                        </div>

                        <div className="pid-control-block" style={{ marginBottom: '32px' }}>
                            <SliderControl
                                label="Derivativo (Kd)"
                                value={localPid.kd}
                                onChange={(val) => handleSliderChange('temp', 'kd', val)}
                                min={0} max={5} step={0.1} unit=""
                            />
                            <p className="helper-text" style={{ marginTop: '12px' }}>
                                Predice l'errore futuro basandosi sulla velocità di cambiamento.<br />
                                <i>Smorza le oscillazioni.</i>
                            </p>
                        </div>

                        <div style={{ display: 'flex', gap: '12px', marginTop: '24px' }}>
                            <button
                                onClick={() => setShowResetModal(true)}
                                className="btn btn-secondary"
                                style={{ flex: 1 }}
                            >
                                Ripristina Originali
                            </button>
                            <button
                                onClick={() => handleUpdate('temp')}
                                className="btn btn-primary"
                                style={{ flex: 2 }}
                                disabled={loading}
                            >
                                {loading ? 'Salvataggio...' : 'Salva Parametri PID'}
                            </button>
                        </div>
                    </div>

                    <div style={{
                        borderTop: '1px solid var(--color-gray-200)',
                        paddingTop: '32px',
                        marginTop: '32px'
                    }}>
                        <div style={{ display: 'flex', alignItems: 'center', gap: '8px', marginBottom: '16px' }}>
                            <Zap size={22} className="text-amber-500" />
                            <h3 style={{ margin: 0, fontSize: '18px' }}>Calibrazione Automatica PID</h3>
                        </div>
                        <p style={{ fontSize: '14px', color: 'var(--color-gray-500)', marginBottom: '20px' }}>
                            Il sistema analizzerà la risposta termica della camera per calcolare i parametri ottimali.
                        </p>

                        <div className="warning-box" style={{
                            backgroundColor: '#fff7ed',
                            border: '1px solid #fdba74',
                            borderRadius: '8px',
                            padding: '16px',
                            marginBottom: '24px'
                        }}>
                            <div style={{ display: 'flex', alignItems: 'center', gap: '8px', marginBottom: '8px', color: '#ea580c', fontWeight: 600 }}>
                                <TriangleAlert size={18} />
                                Requisiti Importanti
                            </div>
                            <ul style={{ margin: 0, paddingLeft: '24px', fontSize: '13px', color: '#9a3412' }}>
                                <li>La camera deve essere completamente <strong>vuota</strong></li>
                                <li>Durata stimata: <strong>30-45 minuti</strong></li>
                                <li>Non aprire la camera durante il processo</li>
                            </ul>
                        </div>

                        {autotuneRunning && (
                            <div className="status-box running" style={{ marginBottom: '16px' }}>
                                <div style={{ display: 'flex', justifyContent: 'space-between', alignItems: 'center' }}>
                                    <strong>Stato: {autotuneState} ({autotuneProgress}%)</strong>
                                    <button
                                        onClick={() => handleCancelAutotune('temp')}
                                        className="btn btn-sm"
                                        style={{ backgroundColor: 'var(--color-error)', color: 'white', padding: '2px 8px', fontSize: '12px' }}
                                    >
                                        Annulla
                                    </button>
                                </div>
                                <div className="progress-bar-bg" style={{ marginTop: '8px' }}>
                                    <div className="progress-bar-fill" style={{ width: `${autotuneProgress}%` }}></div>
                                </div>
                            </div>
                        )}

                        {autotuneResults && (
                            <div className={`status-box ${autotuneResults.success ? 'success' : 'error'}`} style={{ marginBottom: '16px' }}>
                                {autotuneResults.success ? (
                                    <span>Successo! Kp: {autotuneResults.kp.toFixed(2)}, Ki: {autotuneResults.ki.toFixed(2)}, Kd: {autotuneResults.kd.toFixed(2)}</span>
                                ) : (
                                    <span>Errore: {autotuneResults.error}</span>
                                )}
                            </div>
                        )}

                        <button
                            className="btn btn-primary"
                            style={{ width: '100%', backgroundColor: '#ea580c', borderColor: '#ea580c' }}
                            onClick={() => handleAutotuneStart('temp')}
                            disabled={autotuneRunning}
                        >
                            {autotuneRunning ? 'Calibrazione in Corso...' : 'Avvia Calibrazione'}
                        </button>
                    </div>
                </div>
            )}

            {/* --- HUMIDITY PI VIEW --- */}
            {activeTab === 'hum' && (
                <div className="animate-fade-in">
                    <div style={{ marginBottom: 'var(--space-6)' }}>
                        <h2 style={{ marginBottom: 'var(--space-2)' }}>Controllo Umidità (PI)</h2>
                        <p className="section-desc">Regolazione del loop Temporale PI per l'umidificatore.</p>

                        <div className="pid-control-block" style={{ marginBottom: '32px' }}>
                            <SliderControl
                                label="Proporzionale (Kp)"
                                value={localHumPid.kp}
                                onChange={(val) => handleSliderChange('hum', 'kp', val)}
                                min={0} max={20} step={0.1} unit=""
                            />
                            <p className="helper-text" style={{ marginTop: '12px' }}>
                                Reattività dell'umidificatore all'errore attuale.<br />
                                <i>Determina l'intensità della vaporizzazione in base alla distanza dal setpoint.</i>
                            </p>
                        </div>

                        <div className="pid-control-block" style={{ marginBottom: '32px' }}>
                            <SliderControl
                                label="Integrale (Ki)"
                                value={localHumPid.ki}
                                onChange={(val) => handleSliderChange('hum', 'ki', val)}
                                min={0} max={5} step={0.01} unit=""
                            />
                            <p className="helper-text" style={{ marginTop: '12px' }}>
                                Correzione dell'errore nel tempo.<br />
                                <i>Compensa le perdite costanti di umidità della camera.</i>
                            </p>
                        </div>

                        <div style={{ display: 'flex', gap: '12px', marginTop: '24px' }}>
                            <button
                                onClick={() => setShowHumResetModal(true)}
                                className="btn btn-secondary"
                                style={{ flex: 1 }}
                            >
                                Ripristina Originali
                            </button>
                            <button
                                onClick={() => handleUpdate('hum')}
                                className="btn btn-primary"
                                style={{ flex: 2 }}
                                disabled={loading}
                            >
                                {loading ? 'Salvataggio...' : 'Salva Parametri Umidità'}
                            </button>
                        </div>
                    </div>

                    <div style={{
                        borderTop: '1px solid var(--color-gray-200)',
                        paddingTop: '32px',
                        marginTop: '32px'
                    }}>
                        <div style={{ display: 'flex', alignItems: 'center', gap: '8px', marginBottom: '16px' }}>
                            <Zap size={22} className="text-sky-500" />
                            <h3 style={{ margin: 0, fontSize: '18px' }}>Calibrazione Umidità</h3>
                        </div>
                        <p style={{ fontSize: '14px', color: 'var(--color-gray-500)', marginBottom: '20px' }}>
                            Esegue uno step-test sul piezo per calcolare i parametri. Assicurarsi che il serbatoio sia pieno.
                        </p>

                        <div className="warning-box" style={{
                            backgroundColor: '#f0f9ff', // sky-50
                            border: '1px solid #7dd3fc', // sky-300
                            borderRadius: '8px',
                            padding: '16px',
                            marginBottom: '24px'
                        }}>
                            <div style={{ display: 'flex', alignItems: 'center', gap: '8px', marginBottom: '8px', color: '#0284c7', fontWeight: 600 }}> {/* sky-600 */}
                                <TriangleAlert size={18} />
                                Requisiti Importanti
                            </div>
                            <ul style={{ margin: 0, paddingLeft: '24px', fontSize: '13px', color: '#0369a1' }}> {/* sky-700 */}
                                <li>La camera deve essere completamente <strong>vuota</strong></li>
                                <li>Durata stimata: <strong>5-10 minuti</strong></li>
                                <li>Non aprire la camera durante il processo</li>
                            </ul>
                        </div>

                        {humAutotuneRunning && (
                            <div className="status-box running" style={{ marginBottom: '16px' }}>
                                <div style={{ display: 'flex', justifyContent: 'space-between', alignItems: 'center' }}>
                                    <strong>Stato: {humAutotuneState} ({humAutotuneProgress}%)</strong>
                                    <button
                                        onClick={() => handleCancelAutotune('hum')}
                                        className="btn btn-sm"
                                        style={{ backgroundColor: 'var(--color-error)', color: 'white', padding: '2px 8px', fontSize: '12px' }}
                                    >
                                        Annulla
                                    </button>
                                </div>
                                <div className="progress-bar-bg" style={{ marginTop: '8px' }}>
                                    <div className="progress-bar-fill" style={{ width: `${humAutotuneProgress}%` }}></div>
                                </div>
                            </div>
                        )}

                        {humAutotuneResults && (
                            <div className={`status-box ${humAutotuneResults.success ? 'success' : 'error'}`} style={{ marginBottom: '16px' }}>
                                {humAutotuneResults.success ? (
                                    <span>Successo! Kp: {humAutotuneResults.kp.toFixed(2)}, Ki: {humAutotuneResults.ki.toFixed(2)}</span>
                                ) : (
                                    <span>Errore: {humAutotuneResults.error}</span>
                                )}
                            </div>
                        )}

                        <button
                            className="btn btn-primary"
                            style={{ width: '100%', backgroundColor: '#0ea5e9', borderColor: '#0ea5e9' }}
                            onClick={() => handleAutotuneStart('hum')}
                            disabled={humAutotuneRunning}
                        >
                            {humAutotuneRunning ? 'Calibrazione in Corso...' : 'Avvia Calibrazione'}
                        </button>
                    </div>
                </div>
            )}

            {/* MODALS */}
            {/* MODALS */}
            {showResetModal && (
                <div style={{ position: 'fixed', top: 0, left: 0, right: 0, bottom: 0, backgroundColor: 'rgba(0, 0, 0, 0.6)', display: 'flex', alignItems: 'center', justifyContent: 'center', zIndex: 1100, backdropFilter: 'blur(4px)' }}>
                    <div className="animate-scale-up" style={{ backgroundColor: 'white', borderRadius: 'var(--radius-xl)', padding: 'var(--space-8)', maxWidth: '400px', width: '90%', textAlign: 'center', boxShadow: 'var(--shadow-lg)' }}>
                        <div style={{ width: '60px', height: '60px', borderRadius: '50%', backgroundColor: '#fee2e2', display: 'flex', alignItems: 'center', justifyContent: 'center', margin: '0 auto var(--space-4)' }}>
                            <RotateCcw size={30} style={{ color: 'var(--color-error)' }} />
                        </div>
                        <h3 style={{ margin: '0 0 var(--space-2)', fontSize: 'var(--font-size-xl)' }}>Ripristina PID Termico?</h3>
                        <p style={{ margin: '0 0 var(--space-8)', color: 'var(--color-gray-500)', fontSize: 'var(--font-size-base)' }}>
                            Sei sicuro di voler ripristinare i valori predefiniti?
                            <br /><strong style={{ color: 'var(--color-gray-900)' }}>(Kp: 2.0, Ki: 0.5, Kd: 1.0)</strong>
                        </p>
                        <div style={{ display: 'flex', gap: 'var(--space-4)', justifyContent: 'center' }}>
                            <button onClick={() => setShowResetModal(false)} className="btn btn-secondary" style={{ padding: 'var(--space-3) var(--space-6)', borderRadius: 'var(--radius-lg)', flex: 1 }}>Annulla</button>
                            <button onClick={() => handleReset('temp')} className="btn btn-primary" style={{ padding: 'var(--space-3) var(--space-6)', borderRadius: 'var(--radius-lg)', backgroundColor: 'var(--color-error)', borderColor: 'var(--color-error)', flex: 1 }}>Ripristina</button>
                        </div>
                    </div>
                </div>
            )}
            {showHumResetModal && (
                <div style={{ position: 'fixed', top: 0, left: 0, right: 0, bottom: 0, backgroundColor: 'rgba(0, 0, 0, 0.6)', display: 'flex', alignItems: 'center', justifyContent: 'center', zIndex: 1100, backdropFilter: 'blur(4px)' }}>
                    <div className="animate-scale-up" style={{ backgroundColor: 'white', borderRadius: 'var(--radius-xl)', padding: 'var(--space-8)', maxWidth: '400px', width: '90%', textAlign: 'center', boxShadow: 'var(--shadow-lg)' }}>
                        <div style={{ width: '60px', height: '60px', borderRadius: '50%', backgroundColor: '#fee2e2', display: 'flex', alignItems: 'center', justifyContent: 'center', margin: '0 auto var(--space-4)' }}>
                            <RotateCcw size={30} style={{ color: 'var(--color-error)' }} />
                        </div>
                        <h3 style={{ margin: '0 0 var(--space-2)', fontSize: 'var(--font-size-xl)' }}>Ripristina PI Umidità?</h3>
                        <p style={{ margin: '0 0 var(--space-8)', color: 'var(--color-gray-500)', fontSize: 'var(--font-size-base)' }}>
                            Sei sicuro di voler ripristinare i valori predefiniti?
                            <br /><strong style={{ color: 'var(--color-gray-900)' }}>(Kp: 5.0, Ki: 0.1)</strong>
                        </p>
                        <div style={{ display: 'flex', gap: 'var(--space-4)', justifyContent: 'center' }}>
                            <button onClick={() => setShowHumResetModal(false)} className="btn btn-secondary" style={{ padding: 'var(--space-3) var(--space-6)', borderRadius: 'var(--radius-lg)', flex: 1 }}>Annulla</button>
                            <button onClick={() => handleReset('hum')} className="btn btn-primary" style={{ padding: 'var(--space-3) var(--space-6)', borderRadius: 'var(--radius-lg)', backgroundColor: 'var(--color-error)', borderColor: 'var(--color-error)', flex: 1 }}>Ripristina</button>
                        </div>
                    </div>
                </div>
            )}
        </div>
    );
}
