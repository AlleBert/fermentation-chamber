// Logs Component
// Display system event logs in a mobile-friendly way

import { useMqtt } from '../context/MqttContext';
import { LogMessage } from '../../../shared/types';
import { useToast } from '../context/ToastContext';

export function Logs() {
    const { logs, clearLogs } = useMqtt();
    const { showToast } = useToast();

    const handleCopyLogs = () => {
        const text = logs.map((l: LogMessage) => {
            const date = new Date(l.timestamp);
            return `[${date.toLocaleDateString('it-IT')} ${date.toLocaleTimeString('it-IT')}] ${l.level.toUpperCase()}: ${l.message} (${l.component})`;
        }).join('\n');
        navigator.clipboard.writeText(text).then(() => {
            showToast('Log copiati negli appunti!', 'success');
        });
    };

    const getLogColor = (type?: string) => {
        switch (type) {
            case 'error': return 'var(--color-error)';
            case 'success': return 'var(--color-success)';
            case 'warn': return 'var(--color-warning)'; // "warn" changed to match backend usually use "warn"
            case 'warning': return 'var(--color-warning)'; // handle both just in case
            default: return 'var(--color-gray-500)';
        }
    };

    return (
        <div>
            <div style={{ display: 'flex', justifyContent: 'space-between', alignItems: 'center', marginBottom: '16px' }}>
                <div>
                    <h1 className="page-title">Log di Sistema</h1>
                    <p className="page-subtitle">Debug & Eventi</p>
                </div>
                {logs.length > 0 && (
                    <div style={{ display: 'flex', gap: '8px' }}>
                        <button className="btn btn-sm btn-secondary" onClick={handleCopyLogs} title="Copia Log">
                            📋 Copia
                        </button>
                        <button
                            className="btn btn-sm"
                            onClick={clearLogs}
                            title="Pulisci Log"
                            style={{
                                background: 'transparent',
                                border: '1.5px solid var(--color-error-soft)',
                                color: 'var(--color-error-soft)',
                                padding: '8px',
                                minWidth: '40px'
                            }}
                        >
                            🗑️
                        </button>
                    </div>
                )}
            </div>

            <div className="logs-list" style={{ display: 'flex', flexDirection: 'column', gap: '8px' }}>
                {logs.map((log: LogMessage) => (
                    <div key={log.id} style={{
                        padding: '12px',
                        backgroundColor: 'var(--color-white)',
                        borderRadius: 'var(--radius-lg)',
                        borderLeft: `4px solid ${getLogColor(log.level)}`,
                        boxShadow: 'var(--shadow-sm)',
                        display: 'flex',
                        flexDirection: 'column',
                        gap: '4px'
                    }}>
                        <div style={{ display: 'flex', justifyContent: 'space-between', fontSize: '12px', color: 'var(--color-gray-400)' }}>
                            <div style={{ display: 'flex', gap: '6px' }}>
                                <span style={{ fontWeight: 600 }}>
                                    {new Date(log.timestamp).toLocaleDateString('it-IT', { day: '2-digit', month: '2-digit' })}
                                </span>
                                <span>{new Date(log.timestamp).toLocaleTimeString('it-IT')}</span>
                            </div>
                            <div style={{ display: 'flex', gap: '8px' }}>
                                <span style={{ fontWeight: 600, color: 'var(--color-gray-500)' }}>{log.component}</span>
                                <span style={{ fontWeight: 600, color: getLogColor(log.level) }}>
                                    {log.level === 'success' ? 'SUCCESSO' : (log.level?.toUpperCase() || 'INFO')}
                                </span>
                            </div>
                        </div>
                        <div style={{ fontWeight: 500, color: 'var(--color-gray-800)', display: 'flex', justifyContent: 'space-between' }}>
                            <span>{log.message}</span>
                            {log.repeatCount && log.repeatCount > 1 && (
                                <span style={{
                                    background: 'var(--color-gray-200)',
                                    color: 'var(--color-gray-700)',
                                    borderRadius: '12px',
                                    padding: '0 8px',
                                    fontSize: '11px',
                                    display: 'flex',
                                    alignItems: 'center'
                                }}>
                                    x{log.repeatCount}
                                </span>
                            )}
                        </div>
                    </div>
                ))}
            </div>

            {logs.length === 0 && (
                <div style={{ textAlign: 'center', padding: '40px', color: 'var(--color-gray-400)' }}>
                    <p>Nessun log presente.</p>
                    <p style={{ fontSize: '12px', marginTop: '8px' }}>In attesa di messaggi su chamber/+/log...</p>
                </div>
            )}
        </div>
    );
}
