// Logs Component
// Display system event logs in a mobile-friendly way

import { useState } from 'react';

interface LogEntry {
    id: number;
    timestamp: string;
    event: string;
    value: string;
    type?: 'info' | 'error' | 'success' | 'warning';
}

export function Logs() {
    const [logs] = useState<LogEntry[]>([
        { id: 1, timestamp: new Date().toLocaleTimeString('it-IT'), event: 'Sistema avviato', value: 'OK', type: 'success' },
        { id: 2, timestamp: new Date().toLocaleTimeString('it-IT'), event: 'Connessione MQTT', value: 'Connesso', type: 'success' },
        { id: 3, timestamp: new Date().toLocaleTimeString('it-IT'), event: 'Sensore', value: 'SHT40 Ready', type: 'info' }
    ]);

    const handleCopyLogs = () => {
        const text = logs.map(l => `[${l.timestamp}] ${l.event}: ${l.value}`).join('\n');
        navigator.clipboard.writeText(text).then(() => {
            alert('Logs copiati negli appunti!');
        });
    };

    const getLogColor = (type?: string) => {
        switch (type) {
            case 'error': return 'var(--color-error)';
            case 'success': return 'var(--color-success)';
            case 'warning': return 'var(--color-warning)';
            default: return 'var(--color-gray-500)';
        }
    };



    return (
        <div>
            <div style={{ display: 'flex', justifyContent: 'space-between', alignItems: 'center', marginBottom: '16px' }}>
                <div>
                    <h1 className="page-title">System Logs</h1>
                    <p className="page-subtitle">Debug & Eventi</p>
                </div>
                <button className="btn btn-sm btn-secondary" onClick={handleCopyLogs}>
                    📋 Copia
                </button>
            </div>

            <div className="logs-list" style={{ display: 'flex', flexDirection: 'column', gap: '8px' }}>
                {logs.map(log => (
                    <div key={log.id} style={{
                        padding: '12px',
                        backgroundColor: 'var(--color-white)',
                        borderRadius: 'var(--radius-lg)',
                        borderLeft: `4px solid ${getLogColor(log.type)}`,
                        boxShadow: 'var(--shadow-sm)',
                        display: 'flex',
                        flexDirection: 'column',
                        gap: '4px'
                    }}>
                        <div style={{ display: 'flex', justifyContent: 'space-between', fontSize: '12px', color: 'var(--color-gray-400)' }}>
                            <span>{log.timestamp}</span>
                            <span style={{ fontWeight: 600, color: getLogColor(log.type) }}>{log.type?.toUpperCase() || 'INFO'}</span>
                        </div>
                        <div style={{ fontWeight: 500, color: 'var(--color-gray-800)' }}>
                            {log.event}
                        </div>
                        <div style={{ fontSize: '13px', color: 'var(--color-gray-600)', fontFamily: 'monospace' }}>
                            {log.value}
                        </div>
                    </div>
                ))}
            </div>

            {logs.length === 0 && (
                <div style={{ textAlign: 'center', padding: '40px', color: 'var(--color-gray-400)' }}>
                    Nessun log presente.
                </div>
            )}
        </div>
    );
}
