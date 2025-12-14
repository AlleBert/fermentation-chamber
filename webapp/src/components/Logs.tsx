// Logs Component
// Display system event logs

import { useState } from 'react';

interface LogEntry {
    id: number;
    timestamp: string;
    event: string;
    value: string;
}

export function Logs() {
    const [logs] = useState<LogEntry[]>([
        { id: 1, timestamp: new Date().toLocaleTimeString('it-IT'), event: 'Sistema avviato', value: 'OK' },
        { id: 2, timestamp: new Date().toLocaleTimeString('it-IT'), event: 'Connessione WebSocket', value: 'Connesso' },
        { id: 3, timestamp: new Date().toLocaleTimeString('it-IT'), event: 'Sensore inizializzato', value: 'SHT40' }
    ]);

    return (
        <div>
            <h1 className="page-title">System Logs</h1>
            <p className="page-subtitle">Cronologia eventi di sistema</p>

            <div className="logs-container">
                <table className="logs-table">
                    <thead>
                        <tr>
                            <th>Timestamp</th>
                            <th>Evento</th>
                            <th>Valore</th>
                        </tr>
                    </thead>
                    <tbody>
                        {logs.map(log => (
                            <tr key={log.id}>
                                <td className="timestamp">{log.timestamp}</td>
                                <td className="event">{log.event}</td>
                                <td className="value">{log.value}</td>
                            </tr>
                        ))}
                    </tbody>
                </table>
            </div>
        </div>
    );
}
