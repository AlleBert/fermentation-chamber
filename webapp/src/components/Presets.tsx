import { useState, useEffect } from 'react';
import { Plus, Edit2, Trash2, Play, Thermometer, Droplets, Clock } from 'lucide-react';
import { useToast } from '../context/ToastContext';
import { apiClient } from '../api/client';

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
            // Reset for new preset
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
            position: 'fixed',
            top: 0,
            left: 0,
            right: 0,
            bottom: 0,
            backgroundColor: 'rgba(0, 0, 0, 0.5)',
            display: 'flex',
            alignItems: 'center',
            justifyContent: 'center',
            zIndex: 1000
        }}>
            <div style={{
                backgroundColor: 'white',
                borderRadius: 'var(--radius-lg)',
                padding: 'var(--space-6)',
                maxWidth: '500px',
                width: '90%',
                maxHeight: '90vh',
                overflow: 'auto'
            }}>
                <h2 style={{ marginTop: 0, marginBottom: 'var(--space-5)' }}>
                    {editPreset ? 'Modifica Programma' : 'Nuovo Programma'}
                </h2>

                {/* Nome */}
                <div style={{ marginBottom: 'var(--space-5)' }}>
                    <label style={{ display: 'block', marginBottom: 'var(--space-2)', fontWeight: 600 }}>
                        Nome Programma
                    </label>
                    <input
                        type="text"
                        value={name}
                        onChange={(e) => setName(e.target.value)}
                        placeholder="es. Croissant"
                        style={{
                            width: '100%',
                            padding: 'var(--space-3)',
                            border: '1px solid var(--color-gray-200)',
                            borderRadius: 'var(--radius-md)',
                            fontSize: 'var(--font-size-base)'
                        }}
                    />
                </div>

                {/* Temperatura */}
                <div style={{ marginBottom: 'var(--space-5)' }}>
                    <div style={{ display: 'flex', alignItems: 'center', marginBottom: 'var(--space-2)' }}>
                        <label className="switch" style={{ marginRight: 'var(--space-3)' }}>
                            <input
                                type="checkbox"
                                checked={enableTemp}
                                onChange={(e) => setEnableTemp(e.target.checked)}
                            />
                            <span className={`slider round ${enableTemp ? 'bg-green' : 'bg-red'}`}></span>
                        </label>
                        <label style={{ fontWeight: 600 }}>Temperatura</label>
                    </div>
                    {enableTemp && (
                        <input
                            type="number"
                            value={temperature}
                            onChange={(e) => setTemperature(Number(e.target.value))}
                            min="10"
                            max="45"
                            step="0.5"
                            style={{
                                width: '100%',
                                padding: 'var(--space-3)',
                                border: '1px solid var(--color-gray-200)',
                                borderRadius: 'var(--radius-md)',
                                fontSize: 'var(--font-size-base)'
                            }}
                        />
                    )}
                </div>

                {/* Umidità */}
                <div style={{ marginBottom: 'var(--space-5)' }}>
                    <div style={{ display: 'flex', alignItems: 'center', marginBottom: 'var(--space-2)' }}>
                        <label className="switch" style={{ marginRight: 'var(--space-3)' }}>
                            <input
                                type="checkbox"
                                checked={enableHumidity}
                                onChange={(e) => setEnableHumidity(e.target.checked)}
                            />
                            <span className={`slider round ${enableHumidity ? 'bg-green' : 'bg-red'}`}></span>
                        </label>
                        <label style={{ fontWeight: 600 }}>Umidità</label>
                    </div>
                    {enableHumidity && (
                        <input
                            type="number"
                            value={humidity}
                            onChange={(e) => setHumidity(Number(e.target.value))}
                            min="30"
                            max="95"
                            step="5"
                            style={{
                                width: '100%',
                                padding: 'var(--space-3)',
                                border: '1px solid var(--color-gray-200)',
                                borderRadius: 'var(--radius-md)',
                                fontSize: 'var(--font-size-base)'
                            }}
                        />
                    )}
                </div>

                {/* Durata */}
                <div style={{ marginBottom: 'var(--space-6)' }}>
                    <label style={{ display: 'block', marginBottom: 'var(--space-2)', fontWeight: 600 }}>
                        Durata
                    </label>
                    <div style={{ display: 'flex', gap: 'var(--space-3)' }}>
                        <div style={{ flex: 1 }}>
                            <input
                                type="number"
                                value={hours}
                                onChange={(e) => setHours(Math.max(0, Number(e.target.value)))}
                                min="0"
                                max="72"
                                placeholder="Ore"
                                style={{
                                    width: '100%',
                                    padding: 'var(--space-3)',
                                    border: '1px solid var(--color-gray-200)',
                                    borderRadius: 'var(--radius-md)',
                                    fontSize: 'var(--font-size-base)'
                                }}
                            />
                            <span style={{ fontSize: 'var(--font-size-sm)', color: 'var(--color-gray-500)' }}>ore</span>
                        </div>
                        <div style={{ flex: 1 }}>
                            <input
                                type="number"
                                value={minutes}
                                onChange={(e) => setMinutes(Math.max(0, Math.min(59, Number(e.target.value))))}
                                min="0"
                                max="59"
                                placeholder="Minuti"
                                style={{
                                    width: '100%',
                                    padding: 'var(--space-3)',
                                    border: '1px solid var(--color-gray-200)',
                                    borderRadius: 'var(--radius-md)',
                                    fontSize: 'var(--font-size-base)'
                                }}
                            />
                            <span style={{ fontSize: 'var(--font-size-sm)', color: 'var(--color-gray-500)' }}>min</span>
                        </div>
                    </div>
                </div>

                {/* Buttons */}
                <div style={{ display: 'flex', gap: 'var(--space-3)', justifyContent: 'flex-end' }}>
                    <button onClick={onClose} className="btn btn-secondary">
                        Annulla
                    </button>
                    <button onClick={handleSave} className="btn btn-primary">
                        Salva
                    </button>
                </div>
            </div>
        </div>
    );
}

export function Presets({ onNavigate }: { onNavigate: () => void }) {
    const { showToast } = useToast();
    const [presets, setPresets] = useState<FermentationPreset[]>([]);
    const [isModalOpen, setIsModalOpen] = useState(false);
    const [editingPreset, setEditingPreset] = useState<FermentationPreset | undefined>();
    const [loading, setLoading] = useState(false);

    // Load presets from API
    useEffect(() => {
        loadPresets();
    }, []);

    const loadPresets = async () => {
        setLoading(true);
        try {
            const data = await apiClient.getPresets();
            setPresets(data);
        } catch (e) {
            console.error('Failed to load presets:', e);
            showToast('Errore caricamento programmi', 'error');
            // Fallback to local storage if needed, or just show empty
            const stored = localStorage.getItem('fermentation_presets');
            if (stored) setPresets(JSON.parse(stored));
        } finally {
            setLoading(false);
        }
    };

    const handleAddPreset = () => {
        setEditingPreset(undefined);
        setIsModalOpen(true);
    };

    const handleEditPreset = (preset: FermentationPreset) => {
        setEditingPreset(preset);
        setIsModalOpen(true);
    };

    const handleSavePreset = async (presetData: Omit<FermentationPreset, 'id'>) => {
        try {
            if (editingPreset) {
                // Update existing
                await apiClient.updatePreset(editingPreset.id, presetData);
                showToast('Programma aggiornato', 'success');
            } else {
                // Add new
                const newId = Date.now().toString(); // Temporary ID handled by client, or backend could assign
                await apiClient.createPreset({ ...presetData, id: newId });
                showToast('Programma creato', 'success');
            }
            // Reload list
            loadPresets();
        } catch (e) {
            console.error('Failed to save preset:', e);
            showToast('Errore salvataggio', 'error');
        }
    };

    const handleDeletePreset = async (id: string) => {
        if (confirm('Sei sicura di voler eliminare questo programma?')) {
            try {
                await apiClient.deletePreset(id);
                showToast('Programma eliminato', 'success');
                loadPresets();
            } catch (e) {
                console.error('Failed to delete preset:', e);
                showToast('Errore eliminazione', 'error');
            }
        }
    };

    const handleStartProgram = (preset: FermentationPreset) => {
        // Start program logic
        // TODO: In future this could also be an API call to start firmware-side timer
        // For now we keep using localStorage for ACTIVE program state on the client
        // or sync it? The user asked for preset sync. 
        // Let's keep active state local/simple for now as per previous dashboard implementation

        localStorage.setItem('active_program', JSON.stringify({
            ...preset,
            startTime: Date.now()
        }));
        showToast(`Programma "${preset.name}" avviato`, 'success');
        onNavigate();
    };

    const formatDuration = (minutes: number) => {
        const h = Math.floor(minutes / 60);
        const m = minutes % 60;
        if (h === 0) return `${m}m`;
        if (m === 0) return `${h}h`;
        return `${h}h ${m}m`;
    };

    return (
        <div className="presets">
            <div style={{ display: 'flex', justifyContent: 'space-between', alignItems: 'center', marginBottom: 'var(--space-6)' }}>
                <div>
                    <h1 className="page-title">Programmi di Lievitazione</h1>
                    <p className="page-subtitle">Crea e gestisci i tuoi programmi personalizzati</p>
                </div>
                <button
                    onClick={handleAddPreset}
                    disabled={loading}
                    className="btn btn-primary"
                    style={{ display: 'flex', alignItems: 'center', gap: 'var(--space-2)', opacity: loading ? 0.7 : 1 }}
                >
                    <Plus size={20} />
                    Nuovo
                </button>
            </div>

            {loading && presets.length === 0 ? (
                <div style={{ textAlign: 'center', padding: 'var(--space-8)' }}>
                    <p>Caricamento programmi...</p>
                </div>
            ) : presets.length === 0 ? (
                <div style={{
                    textAlign: 'center',
                    padding: 'var(--space-8)',
                    color: 'var(--color-gray-400)'
                }}>
                    <p style={{ fontSize: 'var(--font-size-lg)', marginBottom: 'var(--space-3)' }}>
                        Nessun programma creato
                    </p>
                    <p style={{ fontSize: 'var(--font-size-sm)' }}>
                        Clicca su "Nuovo" per creare il tuo primo programma di lievitazione
                    </p>
                </div>
            ) : (
                <div style={{
                    display: 'grid',
                    gridTemplateColumns: 'repeat(auto-fill, minmax(300px, 1fr))',
                    gap: 'var(--space-5)'
                }}>
                    {presets.map(preset => (
                        <div
                            key={preset.id}
                            className="card"
                            style={{
                                position: 'relative',
                                padding: 'var(--space-5)',
                                display: 'flex',
                                flexDirection: 'column',
                                gap: 'var(--space-4)'
                            }}
                        >
                            {/* Edit/Delete buttons */}
                            <div style={{
                                position: 'absolute',
                                top: 'var(--space-3)',
                                right: 'var(--space-3)',
                                display: 'flex',
                                gap: 'var(--space-2)'
                            }}>
                                <button
                                    onClick={() => handleEditPreset(preset)}
                                    style={{
                                        background: 'none',
                                        border: 'none',
                                        cursor: 'pointer',
                                        padding: 'var(--space-2)',
                                        color: 'var(--color-gray-500)',
                                        borderRadius: 'var(--radius-sm)'
                                    }}
                                    onMouseOver={(e) => e.currentTarget.style.backgroundColor = 'var(--color-gray-100)'}
                                    onMouseOut={(e) => e.currentTarget.style.backgroundColor = 'transparent'}
                                >
                                    <Edit2 size={18} />
                                </button>
                                <button
                                    onClick={() => handleDeletePreset(preset.id)}
                                    style={{
                                        background: 'none',
                                        border: 'none',
                                        cursor: 'pointer',
                                        padding: 'var(--space-2)',
                                        color: 'var(--color-error)',
                                        borderRadius: 'var(--radius-sm)'
                                    }}
                                    onMouseOver={(e) => e.currentTarget.style.backgroundColor = '#fef2f2'}
                                    onMouseOut={(e) => e.currentTarget.style.backgroundColor = 'transparent'}
                                >
                                    <Trash2 size={18} />
                                </button>
                            </div>

                            {/* Preset name */}
                            <h3 style={{ margin: 0, fontSize: 'var(--font-size-xl)', paddingRight: 'var(--space-8)' }}>
                                {preset.name}
                            </h3>

                            {/* Parameters */}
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

                            {/* Duration */}
                            <div style={{ display: 'flex', alignItems: 'center', gap: 'var(--space-2)', color: 'var(--color-gray-600)' }}>
                                <Clock size={20} />
                                <span>{formatDuration(preset.durationMinutes)}</span>
                            </div>

                            {/* Start button */}
                            <button
                                onClick={() => handleStartProgram(preset)}
                                className="btn btn-primary"
                                style={{ display: 'flex', alignItems: 'center', justifyContent: 'center', gap: 'var(--space-2)', marginTop: 'auto' }}
                            >
                                <Play size={18} />
                                Avvia Programma
                            </button>
                        </div>
                    ))}
                </div>
            )}

            <PresetModal
                isOpen={isModalOpen}
                onClose={() => setIsModalOpen(false)}
                onSave={handleSavePreset}
                editPreset={editingPreset}
            />
        </div>
    );
}
