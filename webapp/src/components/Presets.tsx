import { useState, useEffect } from 'react';
import { Plus, Edit2, Trash2, Play, Thermometer, Droplets, Clock, X } from 'lucide-react';
import { useToast } from '../context/ToastContext';
import { apiClient } from '../api/client';
import { isDeviceHosted } from '../api/mode';
import { useMqtt } from '../context/MqttContext';
import { logger } from '../utils/logger';

export interface FermentationPreset {
    id: string;
    name: string;
    temperature?: number;
    humidity?: number;
    durationMinutes: number;
}

interface PresetModalProps {
    isOpen: boolean;
    onClose: () => void;
    onSave: (preset: Omit<FermentationPreset, 'id'>) => void;
    editPreset?: FermentationPreset;
}

function PresetModal({ isOpen, onClose, onSave, editPreset }: PresetModalProps) {
    const [name, setName] = useState('');
    const [enableTemp, setEnableTemp] = useState(true);
    const [temperature, setTemperature] = useState(26);
    const [enableHumidity, setEnableHumidity] = useState(true);
    const [humidity, setHumidity] = useState(75);
    const [hours, setHours] = useState(8);
    const [minutes, setMinutes] = useState(0);

    useEffect(() => {
        if (editPreset) {
            setName(editPreset.name);
            setEnableTemp(editPreset.temperature !== undefined);
            setTemperature(editPreset.temperature || 26);
            setEnableHumidity(editPreset.humidity !== undefined);
            setHumidity(editPreset.humidity || 75);
            setHours(Math.floor(editPreset.durationMinutes / 60));
            setMinutes(editPreset.durationMinutes % 60);
        } else {
            setName('');
            setEnableTemp(true);
            setTemperature(26);
            setEnableHumidity(true);
            setHumidity(75);
            setHours(8);
            setMinutes(0);
        }
    }, [editPreset, isOpen]);

    const handleSave = () => {
        if (!name.trim()) {
            alert('Inserisci un nome per il programma');
            return;
        }
        if (!enableTemp && !enableHumidity) {
            alert('Seleziona almeno un parametro (temperatura o umidità)');
            return;
        }
        const durationMinutes = hours * 60 + minutes;
        if (durationMinutes === 0) {
            alert('La durata deve essere maggiore di 0');
            return;
        }
        onSave({
            name: name.trim(),
            temperature: enableTemp ? temperature : undefined,
            humidity: enableHumidity ? humidity : undefined,
            durationMinutes
        });
        onClose();
    };

    if (!isOpen) return null;

    return (
        <div style={{
            position: 'fixed', top: 0, left: 0, right: 0, bottom: 0,
            backgroundColor: 'rgba(0, 0, 0, 0.5)', display: 'flex',
            alignItems: 'center', justifyContent: 'center', zIndex: 1000
        }}>
            <div style={{
                backgroundColor: 'white', borderRadius: 'var(--radius-lg)', padding: 'var(--space-6)',
                maxWidth: '500px', width: '90%', maxHeight: '90vh', overflow: 'auto'
            }}>
                <div style={{ textAlign: 'center', marginBottom: 'var(--space-8)' }}>
                    <h2 style={{ marginTop: 0, marginBottom: 'var(--space-1)', fontSize: 'var(--font-size-2xl)', color: 'var(--color-gray-900)' }}>
                        {editPreset ? 'Modifica Programma' : 'Nuovo Programma'}
                    </h2>
                    <p style={{ margin: 0, fontSize: 'var(--font-size-sm)', color: 'var(--color-gray-500)' }}>
                        Configura i parametri della tua lievitazione
                    </p>
                </div>

                <div style={{ marginBottom: 'var(--space-6)' }}>
                    <div style={{
                        display: 'flex', alignItems: 'center', gap: 'var(--space-4)', padding: 'var(--space-4)',
                        backgroundColor: 'var(--color-gray-50)', borderRadius: 'var(--radius-lg)',
                        border: '2px solid var(--color-gray-100)'
                    }}>
                        <div style={{
                            width: '40px', height: '40px', borderRadius: 'var(--radius-md)',
                            backgroundColor: 'rgba(59, 130, 246, 0.1)', display: 'flex',
                            alignItems: 'center', justifyContent: 'center'
                        }}>
                            <Edit2 size={20} style={{ color: 'var(--color-primary)' }} />
                        </div>
                        <div style={{ flex: 1 }}>
                            <div style={{ fontSize: 'var(--font-size-xs)', fontWeight: 700, color: 'var(--color-gray-500)', textTransform: 'uppercase' }}>Nome del Programma</div>
                            <input
                                type="text" value={name} onChange={(e) => setName(e.target.value)}
                                placeholder="es. Lievitazione Croissant" className="program-name-input"
                                style={{ background: 'none', border: 'none', fontSize: 'var(--font-size-base)', fontWeight: 600, width: '100%', color: 'var(--color-gray-900)', outline: 'none', padding: 0 }}
                            />
                        </div>
                    </div>
                </div>

                <div style={{ marginBottom: 'var(--space-6)', display: 'flex', flexDirection: 'column', gap: 'var(--space-3)' }}>
                    <label style={{ fontWeight: 600, color: 'var(--color-gray-700)', fontSize: 'var(--font-size-sm)', textTransform: 'uppercase', letterSpacing: '0.05em' }}>
                        Parametri di Controllo
                    </label>

                    <div style={{
                        display: 'flex', alignItems: 'center', gap: 'var(--space-4)', padding: 'var(--space-4)',
                        backgroundColor: 'var(--color-gray-50)', borderRadius: 'var(--radius-lg)',
                        opacity: enableTemp ? 1 : 0.6, border: enableTemp ? '2px solid var(--color-gray-100)' : '2px solid transparent'
                    }}>
                        <div style={{
                            width: '40px', height: '40px', borderRadius: 'var(--radius-md)',
                            backgroundColor: enableTemp ? 'rgba(239, 68, 68, 0.1)' : 'var(--color-gray-200)',
                            display: 'flex', alignItems: 'center', justifyContent: 'center'
                        }}>
                            <Thermometer size={20} style={{ color: enableTemp ? 'var(--color-error)' : 'var(--color-gray-400)' }} />
                        </div>
                        <div style={{ flex: 1 }}>
                            <div style={{ fontSize: 'var(--font-size-xs)', fontWeight: 700, color: 'var(--color-gray-500)', textTransform: 'uppercase' }}>Temperatura</div>
                            <div style={{ display: 'flex', alignItems: 'center', gap: 'var(--space-1)' }}>
                                <input
                                    type="number" value={temperature} onChange={(e) => setTemperature(Number(e.target.value))}
                                    disabled={!enableTemp} min="10" max="45" step="0.5"
                                    style={{ background: 'none', border: 'none', fontSize: 'var(--font-size-xl)', fontWeight: 700, width: '60px', color: 'var(--color-gray-900)', outline: 'none', padding: 0 }}
                                />
                                <span style={{ fontWeight: 600, color: 'var(--color-gray-500)' }}>°C</span>
                            </div>
                        </div>
                        <label className="switch">
                            <input type="checkbox" checked={enableTemp} onChange={(e) => setEnableTemp(e.target.checked)} />
                            <span className={`slider round ${enableTemp ? 'bg-green' : 'bg-red'}`}></span>
                        </label>
                    </div>

                    <div style={{
                        display: 'flex', alignItems: 'center', gap: 'var(--space-4)', padding: 'var(--space-4)',
                        backgroundColor: 'var(--color-gray-50)', borderRadius: 'var(--radius-lg)',
                        opacity: enableHumidity ? 1 : 0.6, border: enableHumidity ? '2px solid var(--color-gray-100)' : '2px solid transparent'
                    }}>
                        <div style={{
                            width: '40px', height: '40px', borderRadius: 'var(--radius-md)',
                            backgroundColor: enableHumidity ? 'rgba(14, 165, 233, 0.1)' : 'var(--color-gray-200)',
                            display: 'flex', alignItems: 'center', justifyContent: 'center'
                        }}>
                            <Droplets size={20} style={{ color: enableHumidity ? 'var(--color-info)' : 'var(--color-gray-400)' }} />
                        </div>
                        <div style={{ flex: 1 }}>
                            <div style={{ fontSize: 'var(--font-size-xs)', fontWeight: 700, color: 'var(--color-gray-500)', textTransform: 'uppercase' }}>Umidità</div>
                            <div style={{ display: 'flex', alignItems: 'center', gap: 'var(--space-1)' }}>
                                <input
                                    type="number" value={humidity} onChange={(e) => setHumidity(Number(e.target.value))}
                                    disabled={!enableHumidity} min="30" max="95" step="5"
                                    style={{ background: 'none', border: 'none', fontSize: 'var(--font-size-xl)', fontWeight: 700, width: '60px', color: 'var(--color-gray-900)', outline: 'none', padding: 0 }}
                                />
                                <span style={{ fontWeight: 600, color: 'var(--color-gray-500)' }}>%</span>
                            </div>
                        </div>
                        <label className="switch">
                            <input type="checkbox" checked={enableHumidity} onChange={(e) => setEnableHumidity(e.target.checked)} />
                            <span className={`slider round ${enableHumidity ? 'bg-green' : 'bg-red'}`}></span>
                        </label>
                    </div>

                    <div style={{
                        display: 'flex', alignItems: 'center', gap: 'var(--space-4)', padding: 'var(--space-4)',
                        backgroundColor: 'var(--color-gray-50)', borderRadius: 'var(--radius-lg)', border: '2px solid var(--color-gray-100)'
                    }}>
                        <div style={{
                            width: '40px', height: '40px', borderRadius: 'var(--radius-md)',
                            backgroundColor: 'rgba(139, 92, 246, 0.1)', display: 'flex',
                            alignItems: 'center', justifyContent: 'center'
                        }}>
                            <Clock size={20} style={{ color: 'var(--color-primary)' }} />
                        </div>
                        <div style={{ flex: 1 }}>
                            <div style={{ fontSize: 'var(--font-size-xs)', fontWeight: 700, color: 'var(--color-gray-500)', textTransform: 'uppercase' }}>Durata Totale</div>
                            <div style={{ display: 'flex', alignItems: 'center', gap: 'var(--space-3)' }}>
                                <input
                                    type="number" value={hours} onChange={(e) => setHours(Math.max(0, Number(e.target.value)))}
                                    min="0" max="72" style={{ background: 'none', border: 'none', fontSize: 'var(--font-size-xl)', fontWeight: 700, width: '45px', color: 'var(--color-gray-900)', outline: 'none', padding: 0, textAlign: 'right' }}
                                />
                                <span style={{ color: 'var(--color-gray-400)', fontWeight: 700 }}>h</span>
                                <input
                                    type="number" value={minutes} onChange={(e) => setMinutes(Math.max(0, Math.min(59, Number(e.target.value))))}
                                    min="0" max="59" style={{ background: 'none', border: 'none', fontSize: 'var(--font-size-xl)', fontWeight: 700, width: '45px', color: 'var(--color-gray-900)', outline: 'none', padding: 0, textAlign: 'right' }}
                                />
                                <span style={{ color: 'var(--color-gray-400)', fontWeight: 700 }}>m</span>
                            </div>
                        </div>
                    </div>
                </div>

                <div style={{ display: 'flex', gap: 'var(--space-4)', justifyContent: 'center', marginTop: 'var(--space-4)' }}>
                    <button onClick={onClose} className="btn btn-secondary" style={{ padding: 'var(--space-3) var(--space-8)', borderRadius: 'var(--radius-lg)' }}>Annulla</button>
                    <button onClick={handleSave} className="btn btn-primary" style={{ padding: 'var(--space-3) var(--space-10)', borderRadius: 'var(--radius-lg)', boxShadow: '0 4px 12px rgba(var(--color-primary-rgb), 0.3)' }}>Salva</button>
                </div>
            </div>
        </div>
    );
}

function ConfirmDeleteModal({ isOpen, onClose, onConfirm, presetName }: { isOpen: boolean, onClose: () => void, onConfirm: () => void, presetName: string }) {
    if (!isOpen) return null;
    return (
        <div style={{ position: 'fixed', top: 0, left: 0, right: 0, bottom: 0, backgroundColor: 'rgba(0, 0, 0, 0.6)', display: 'flex', alignItems: 'center', justifyContent: 'center', zIndex: 1100, backdropFilter: 'blur(4px)' }}>
            <div style={{ backgroundColor: 'white', borderRadius: 'var(--radius-xl)', padding: 'var(--space-8)', maxWidth: '400px', width: '90%', textAlign: 'center', boxShadow: 'var(--shadow-lg)' }}>
                <div style={{ width: '60px', height: '60px', borderRadius: '50%', backgroundColor: '#fee2e2', display: 'flex', alignItems: 'center', justifyContent: 'center', margin: '0 auto var(--space-4)' }}>
                    <Trash2 size={30} style={{ color: 'var(--color-error)' }} />
                </div>
                <h3 style={{ margin: '0 0 var(--space-2)', fontSize: 'var(--font-size-xl)' }}>Elimina Programma</h3>
                <p style={{ margin: '0 0 var(--space-8)', color: 'var(--color-gray-500)', fontSize: 'var(--font-size-base)' }}>Sei sicura di voler eliminare il programma <strong style={{ color: 'var(--color-gray-900)' }}>"{presetName}"</strong>? Questa azione non può essere annullata.</p>
                <div style={{ display: 'flex', gap: 'var(--space-4)', justifyContent: 'center' }}>
                    <button onClick={onClose} className="btn btn-secondary" style={{ padding: 'var(--space-3) var(--space-6)', borderRadius: 'var(--radius-lg)', flex: 1 }}>Annulla</button>
                    <button onClick={onConfirm} className="btn btn-primary" style={{ padding: 'var(--space-3) var(--space-6)', borderRadius: 'var(--radius-lg)', backgroundColor: 'var(--color-error)', borderColor: 'var(--color-error)', flex: 1 }}>Elimina</button>
                </div>
            </div>
        </div>
    );
}

export function Presets({ status, onNavigate }: { status: any, onNavigate: () => void }) {
    const { showToast } = useToast();
    const { publish, telemetry, presets } = useMqtt();
    const [isModalOpen, setIsModalOpen] = useState(false);
    const [isConfirmOpen, setIsConfirmOpen] = useState(false);
    const [presetToDelete, setPresetToDelete] = useState<FermentationPreset | null>(null);
    const [editingPreset, setEditingPreset] = useState<FermentationPreset | undefined>();
    const [loading, setLoading] = useState(false);

    const activeProgram = status?.active_program?.active ? status.active_program : null;
    const timeRemaining = status?.active_program?.remaining ?? 0;

    // We now use global presets from MqttContext

    const handleAddPreset = () => {
        setEditingPreset(undefined);
        setIsModalOpen(true);
    };

    const handleEditPreset = (preset: FermentationPreset) => {
        setEditingPreset(preset);
        setIsModalOpen(true);
    };

    const handleSavePreset = async (newPreset: Omit<FermentationPreset, 'id'>) => {
        logger.info('Save preset clicked. Payload prepared:', newPreset);
        setLoading(true);
        const deviceId = telemetry?.device_id || 'chamber-001';
        try {
            if (isDeviceHosted) {
                // Same-origin REST: the device owns the preset store.
                if (editingPreset) {
                    await apiClient.updatePreset(editingPreset.id, { ...newPreset });
                } else {
                    await apiClient.createPreset({ ...newPreset });
                }
            } else if (editingPreset) {
                const payload = {
                    action: 'update_preset',
                    id: editingPreset.id,
                    ...newPreset
                };
                const jsonString = JSON.stringify(payload);
                logger.info(`Publishing update_preset (Size: ${new Blob([jsonString]).size} bytes):`, payload);
                publish(`chamber/${deviceId}/preset/set`, jsonString);
            } else {
                const id = Date.now().toString();
                const payload = {
                    action: 'create_preset',
                    id,
                    ...newPreset
                };
                const jsonString = JSON.stringify(payload);
                logger.info(`Publishing create_preset (Size: ${new Blob([jsonString]).size} bytes):`, payload);
                publish(`chamber/${deviceId}/preset/set`, jsonString);
            }
            setIsModalOpen(false);
            showToast(editingPreset ? 'Richiesta aggiornamento inviata' : 'Richiesta creazione inviata', 'success');
        } catch (error) {
            logger.mqtt.error('Error during handleSavePreset:', error);
            showToast('Errore invio comando', 'error');
        } finally {
            setLoading(false);
        }
    };

    const handleDeletePreset = (preset: FermentationPreset) => {
        setPresetToDelete(preset);
        setIsConfirmOpen(true);
    };

    const confirmDelete = async () => {
        if (!presetToDelete) return;
        const deviceId = telemetry?.device_id || 'chamber-001';
        try {
            if (isDeviceHosted) {
                await apiClient.deletePreset(presetToDelete.id);
            } else {
                publish(`chamber/${deviceId}/preset/set`, JSON.stringify({
                    action: 'delete_preset',
                    id: presetToDelete.id
                }));
            }
            showToast('Richiesta eliminazione inviata', 'success');
        } catch (e) {
            console.error('Failed to delete preset:', e);
            showToast('Errore invio comando', 'error');
        } finally {
            setIsConfirmOpen(false);
            setPresetToDelete(null);
        }
    };

    const handleStartProgram = async (preset: FermentationPreset) => {
        setLoading(true);
        const deviceId = telemetry?.device_id || 'chamber-001';
        try {
            if (!isDeviceHosted) {
                publish(`chamber/${deviceId}/set`, JSON.stringify({
                    action: 'start_program', name: preset.name,
                    temperature: preset.temperature ?? 0, humidity: preset.humidity ?? 0,
                    durationMinutes: preset.durationMinutes
                }));
            } else {
                await apiClient.startProgram({
                    name: preset.name, temperature: preset.temperature ?? 0,
                    humidity: preset.humidity ?? 0, durationMinutes: preset.durationMinutes
                });
            }
            showToast(`Programma "${preset.name}" avviato`, 'success');
            onNavigate();
        } catch (error) {
            console.error('Failed to start program', error);
            showToast('Errore avvio programma', 'error');
        } finally {
            setLoading(false);
        }
    };

    const handleCancelProgram = async () => {
        setLoading(true);
        const deviceId = telemetry?.device_id || 'chamber-001';
        try {
            if (!isDeviceHosted) {
                publish(`chamber/${deviceId}/set`, JSON.stringify({ action: 'stop_program' }));
            } else {
                await apiClient.stopProgram();
            }
            showToast('Programma annullato', 'success');
        } catch (e) {
            console.error('Failed to cancel program', e);
            showToast('Errore durante l\'interruzione', 'error');
        } finally {
            setLoading(false);
        }
    };

    const formatDuration = (minutes: number) => {
        const h = Math.floor(minutes / 60);
        const m = minutes % 60;
        if (h === 0) return `${m}m`;
        if (m === 0) return `${h}h`;
        return `${h}h ${m}m`;
    };

    const formatTime = (seconds: number) => {
        const h = Math.floor(seconds / 3600);
        const m = Math.floor((seconds % 3600) / 60);
        if (h === 0) return `${m}m`;
        return `${h}h ${m}m`;
    };

    return (
        <div className="presets">
            <div style={{ display: 'flex', justifyContent: 'space-between', alignItems: 'center', marginBottom: 'var(--space-6)' }}>
                <div>
                    <h1 className="page-title">Programmi di Lievitazione</h1>
                    <p className="page-subtitle">Crea e gestisci i tuoi programmi personalizzati</p>
                    {/* Storage Indicator */}
                    <div style={{ marginTop: 'var(--space-3)', width: '200px' }}>
                        <div style={{ display: 'flex', justifyContent: 'space-between', marginBottom: '4px' }}>
                            <span style={{ fontSize: '10px', fontWeight: 700, color: 'var(--color-gray-500)', textTransform: 'uppercase' }}>Memoria Archivio</span>
                            <span style={{ fontSize: '10px', fontWeight: 700, color: (JSON.stringify(presets).length > 3500) ? 'var(--color-error)' : 'var(--color-gray-500)' }}>
                                {(JSON.stringify(presets).length / 1024).toFixed(1)} / 4.0 KB
                            </span>
                        </div>
                        <div style={{
                            width: '100%', height: '6px', backgroundColor: 'var(--color-gray-200)',
                            borderRadius: '3px', overflow: 'hidden'
                        }}>
                            <div style={{
                                width: `${Math.min((JSON.stringify(presets).length / 4096) * 100, 100)}%`,
                                height: '100%',
                                backgroundColor: (JSON.stringify(presets).length > 3200) ? 'var(--color-error)' : 'var(--color-primary)',
                                transition: 'width 0.5s ease-out'
                            }} />
                        </div>
                    </div>
                </div>
                <button
                    onClick={handleAddPreset} disabled={loading} className="btn btn-primary"
                    style={{ display: 'flex', alignItems: 'center', gap: 'var(--space-2)', opacity: loading ? 0.7 : 1 }}
                >
                    <Plus size={20} /> Nuovo
                </button>
            </div>

            {loading && presets.length === 0 ? (
                <div style={{ textAlign: 'center', padding: 'var(--space-8)' }}><p>Caricamento programmi...</p></div>
            ) : presets.length === 0 ? (
                <div style={{ textAlign: 'center', padding: 'var(--space-8)', color: 'var(--color-gray-400)' }}>
                    <p style={{ fontSize: 'var(--font-size-lg)', marginBottom: 'var(--space-3)' }}>Nessun programma creato</p>
                    <p style={{ fontSize: 'var(--font-size-sm)' }}>Clicca su "Nuovo" per creare il tuo primo programma di lievitazione</p>
                </div>
            ) : (
                <div style={{ display: 'grid', gridTemplateColumns: 'repeat(auto-fill, minmax(300px, 1fr))', gap: 'var(--space-5)' }}>
                    {presets.map((preset: FermentationPreset) => {
                        const isActive = activeProgram?.name === preset.name;
                        return (
                            <div
                                key={preset.id} className="card"
                                style={{
                                    position: 'relative', padding: 'var(--space-5)', display: 'flex', flexDirection: 'column', gap: 'var(--space-4)',
                                    border: isActive ? '3px solid var(--color-primary)' : '1px solid var(--color-gray-200)',
                                    backgroundColor: isActive ? '#fffbeb' : 'white', transform: isActive ? 'scale(1.02)' : 'none',
                                    zIndex: isActive ? 2 : 1, transition: 'all 0.3s cubic-bezier(0.34, 1.56, 0.64, 1)',
                                    boxShadow: isActive ? '0 12px 24px -10px rgba(212, 140, 158, 0.4)' : 'var(--shadow-card)'
                                }}
                            >
                                <div style={{ position: 'absolute', top: 'var(--space-3)', right: 'var(--space-3)', display: 'flex', gap: 'var(--space-2)' }}>
                                    <button
                                        onClick={() => handleEditPreset(preset)} disabled={isActive}
                                        style={{ background: 'none', border: 'none', cursor: isActive ? 'default' : 'pointer', padding: 'var(--space-2)', color: isActive ? 'var(--color-gray-300)' : 'var(--color-gray-500)', borderRadius: 'var(--radius-sm)' }}
                                    >
                                        <Edit2 size={18} />
                                    </button>
                                    <button
                                        onClick={() => handleDeletePreset(preset)} disabled={isActive}
                                        style={{ background: 'none', border: 'none', cursor: isActive ? 'default' : 'pointer', padding: 'var(--space-2)', color: isActive ? 'var(--color-gray-300)' : 'var(--color-error)', borderRadius: 'var(--radius-sm)' }}
                                    >
                                        <Trash2 size={18} />
                                    </button>
                                </div>
                                <h3 style={{ margin: 0, fontSize: 'var(--font-size-xl)', paddingRight: 'var(--space-8)' }}>{preset.name}</h3>
                                <div style={{ display: 'flex', gap: 'var(--space-4)', flexWrap: 'wrap' }}>
                                    {preset.temperature !== undefined && (
                                        <div style={{ display: 'flex', alignItems: 'center', gap: 'var(--space-2)' }}>
                                            <Thermometer size={20} style={{ color: 'var(--color-primary)' }} />
                                            <span style={{ fontWeight: 600 }}>{preset.temperature}°C</span>
                                        </div>
                                    )}
                                    {preset.humidity !== undefined && (
                                        <div style={{ display: 'flex', alignItems: 'center', gap: 'var(--space-2)' }}>
                                            <Droplets size={20} style={{ color: 'var(--color-info)' }} />
                                            <span style={{ fontWeight: 600 }}>{preset.humidity}%</span>
                                        </div>
                                    )}
                                </div>
                                <div style={{ display: 'flex', justifyContent: 'space-between', alignItems: 'center' }}>
                                    <div style={{ display: 'flex', alignItems: 'center', gap: 'var(--space-2)', color: 'var(--color-gray-600)' }}>
                                        <Clock size={20} /> <span>{formatDuration(preset.durationMinutes)}</span>
                                    </div>
                                    {isActive && (
                                        <div style={{ fontSize: 'var(--font-size-sm)', fontWeight: 700, color: 'var(--color-primary)', display: 'flex', alignItems: 'center', gap: 'var(--space-1)' }}>
                                            <span style={{ fontSize: '10px', textTransform: 'uppercase', opacity: 0.7 }}>Rimane:</span> {formatTime(timeRemaining)}
                                        </div>
                                    )}
                                </div>
                                <button
                                    onClick={() => isActive ? handleCancelProgram() : handleStartProgram(preset)}
                                    className={`btn ${isActive ? '' : 'btn-primary'}`}
                                    style={{
                                        display: 'flex', alignItems: 'center', justifyContent: 'center', gap: 'var(--space-2)', marginTop: 'auto',
                                        backgroundColor: isActive ? 'var(--color-error)' : undefined, color: isActive ? 'white' : undefined,
                                        borderColor: isActive ? 'var(--color-error)' : undefined
                                    }}
                                >
                                    {isActive ? <X size={18} /> : <Play size={18} />} {isActive ? 'Annulla Programma' : 'Avvia Programma'}
                                </button>
                            </div>
                        );
                    })}
                </div>
            )}

            <PresetModal isOpen={isModalOpen} onClose={() => setIsModalOpen(false)} onSave={handleSavePreset} editPreset={editingPreset} />
            <ConfirmDeleteModal
                isOpen={isConfirmOpen} onClose={() => { setIsConfirmOpen(false); setPresetToDelete(null); }}
                onConfirm={confirmDelete} presetName={presetToDelete?.name || ''}
            />
        </div>
    );
}
