import React, { useState } from 'react';
import { useMqtt } from '../context/MqttContext';
import { BROKER_HOST } from '../api/mqttEndpoint';
import { ChefHat, Info } from 'lucide-react';

export function ConnectionSettings() {
    const { connect, connectionStatus } = useMqtt();
    const [brokerUrl] = useState(BROKER_HOST);
    const [username, setUsername] = useState('');
    const [password, setPassword] = useState('');
    const [error, setError] = useState('');

    const handleSubmit = async (e: React.FormEvent) => {
        e.preventDefault();
        setError('');

        try {
            await connect(brokerUrl, {
                username,
                password,
                protocol: 'wss',
            });
        } catch (err) {
            setError('Credenziali non valide o errore di connessione.');
        }
    };

    return (
        <div style={{
            display: 'flex',
            justifyContent: 'center',
            alignItems: 'center',
            minHeight: '100vh',
            width: '100vw',
            background: 'linear-gradient(135deg, var(--color-rose-light) 0%, var(--color-cream) 100%)',
            padding: '24px'
        }}>
            <div className="glass" style={{
                maxWidth: '420px',
                width: '100%',
                padding: '48px 32px',
                borderRadius: 'var(--radius-3xl)',
                boxShadow: '0 20px 40px rgba(0,0,0,0.1)',
                display: 'flex',
                flexDirection: 'column',
                alignItems: 'center',
                border: '1px solid rgba(255, 255, 255, 0.5)'
            }}>
                {/* Logo / Header */}
                <div className="icon-box lg primary" style={{ marginBottom: '24px', borderRadius: '50%' }}>
                    <ChefHat size={32} />
                </div>

                <h1 style={{
                    fontFamily: 'var(--font-heading)',
                    color: 'var(--color-gray-800)',
                    fontSize: '32px',
                    fontWeight: '300',
                    marginBottom: '8px',
                    textAlign: 'center'
                }}>
                    Elli's Bakery
                </h1>

                <p style={{
                    color: 'var(--color-gray-500)',
                    marginBottom: '40px',
                    textAlign: 'center',
                    fontSize: '16px'
                }}>
                    Accesso Cella di Lievitazione
                </p>

                <form onSubmit={handleSubmit} style={{ width: '100%', display: 'flex', flexDirection: 'column', gap: '20px' }}>
                    <div className="form-group" style={{ marginBottom: 0 }}>
                        <label className="form-label" style={{ marginLeft: '4px' }}>Username</label>
                        <input
                            className="form-input"
                            type="text"
                            value={username}
                            onChange={(e) => setUsername(e.target.value)}
                            placeholder="Inserisci il tuo nome utente"
                            required
                            style={{ background: 'rgba(255,255,255,0.8)' }}
                        />
                    </div>

                    <div className="form-group" style={{ marginBottom: 0 }}>
                        <label className="form-label" style={{ marginLeft: '4px' }}>Password</label>
                        <input
                            className="form-input"
                            type="password"
                            value={password}
                            onChange={(e) => setPassword(e.target.value)}
                            placeholder="••••••••"
                            required
                            style={{ background: 'rgba(255,255,255,0.8)' }}
                        />
                    </div>

                    {/* Hidden Broker Input - Kept in state but hidden from UI */}
                    <input type="hidden" value={brokerUrl} />

                    {connectionStatus === 'Error' || error ? (
                        <div style={{
                            padding: '12px',
                            background: 'rgba(239, 68, 68, 0.1)',
                            color: 'var(--color-error)',
                            borderRadius: 'var(--radius-lg)',
                            fontSize: '14px',
                            textAlign: 'center',
                            display: 'flex',
                            alignItems: 'center',
                            justifyContent: 'center',
                            gap: '8px'
                        }}>
                            <Info size={16} />
                            {error || 'Errore di connessione'}
                        </div>
                    ) : null}

                    <button
                        className="btn btn-primary"
                        type="submit"
                        style={{
                            marginTop: '12px',
                            padding: '16px',
                            fontSize: '16px',
                            fontWeight: '600',
                            letterSpacing: '0.5px'
                        }}
                        disabled={connectionStatus === 'Connecting'}
                    >
                        {connectionStatus === 'Connecting' ? 'Connessione...' : 'Accedi'}
                    </button>

                    <p style={{
                        marginTop: '24px',
                        textAlign: 'center',
                        fontSize: '12px',
                        color: 'var(--color-gray-400)'
                    }}>
                        Sistema di controllo remoto
                    </p>
                </form>
            </div>
        </div>
    );
}
