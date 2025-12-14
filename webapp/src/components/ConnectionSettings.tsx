import React, { useState } from 'react';
import { useMqtt } from '../context/MqttContext';

export function ConnectionSettings() {
    const { connect } = useMqtt();
    const [brokerUrl, setBrokerUrl] = useState('your-cluster-url.s1.eu.hivemq.cloud');
    const [username, setUsername] = useState('');
    const [password, setPassword] = useState('');

    const handleSubmit = (e: React.FormEvent) => {
        e.preventDefault();
        connect(brokerUrl, {
            username,
            password,
            protocol: 'wss',
        });
    };

    return (
        <div style={{
            display: 'flex',
            justifyContent: 'center',
            alignItems: 'center',
            height: '100vh',
            background: 'var(--bg-main)',
            padding: '24px'
        }}>
            <div className="card" style={{ maxWidth: '400px', width: '100%' }}>
                <div style={{ textAlign: 'center', marginBottom: '24px' }}>
                    <h2 style={{ fontSize: '24px', marginBottom: '8px', color: 'var(--color-text-primary)' }}>
                        Connessione Remota
                    </h2>
                    <p style={{ color: 'var(--color-text-secondary)' }}>
                        Inserisci le credenziali HiveMQ per accedere alla cella.
                    </p>
                </div>

                <form onSubmit={handleSubmit} style={{ display: 'flex', flexDirection: 'column', gap: '16px' }}>
                    <div>
                        <label className="label">HiveMQ Cluster URL</label>
                        <input
                            className="input-field"
                            type="text"
                            value={brokerUrl}
                            onChange={(e) => setBrokerUrl(e.target.value)}
                            placeholder="xyz.s1.eu.hivemq.cloud"
                            required
                        />
                    </div>
                    <div>
                        <label className="label">Username</label>
                        <input
                            className="input-field"
                            type="text"
                            value={username}
                            onChange={(e) => setUsername(e.target.value)}
                            placeholder="Utente MQTT"
                            required
                        />
                    </div>
                    <div>
                        <label className="label">Password</label>
                        <input
                            className="input-field"
                            type="password"
                            value={password}
                            onChange={(e) => setPassword(e.target.value)}
                            placeholder="Password MQTT"
                            required
                        />
                    </div>

                    <button className="btn-primary" type="submit" style={{ marginTop: '8px' }}>
                        Connettiti
                    </button>

                    <div style={{
                        marginTop: '16px',
                        padding: '12px',
                        background: 'rgba(217, 119, 6, 0.1)',
                        border: '1px solid var(--color-sand)',
                        borderRadius: 'var(--radius-md)',
                        fontSize: '12px',
                        color: 'var(--color-sand-dark)'
                    }}>
                        ℹ️ Le credenziali verranno salvate solo su questo dispositivo.
                    </div>
                </form>
            </div>
        </div>
    );
}
