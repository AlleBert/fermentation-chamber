// Asks for the device write token when the controller rejects a command with
// 401. The token lives in firmware/include/secrets.h (macro API_TOKEN).

import { useState } from 'react';
import { setApiToken } from '../api/client';
import { wsClient } from '../api/websocket';

interface TokenPromptProps {
    onDone: () => void;
    onDismiss: () => void;
}

export function TokenPrompt({ onDone, onDismiss }: TokenPromptProps) {
    const [value, setValue] = useState('');

    return (
        <div className="card" style={{ margin: 'var(--space-4)', padding: 'var(--space-4)' }}>
            <h3 style={{ marginTop: 0, fontSize: '16px' }}>Token del dispositivo richiesto</h3>
            <p style={{ fontSize: '13px', color: 'var(--color-gray-600)' }}>
                Il controller protegge comandi e aggiornamenti firmware con un token.
                Lo trovi in <code>firmware/include/Secrets.h</code> (macro <code>API_TOKEN</code>).
                Va inserito una sola volta per dispositivo.
            </p>
            <input
                type="password"
                value={value}
                onChange={(e) => setValue(e.target.value)}
                placeholder="API token"
                autoComplete="off"
                style={{
                    width: '100%',
                    padding: 'var(--space-2)',
                    borderRadius: 'var(--radius-md)',
                    border: '1px solid var(--color-gray-300)',
                    fontFamily: 'monospace'
                }}
            />
            <div style={{ display: 'flex', gap: 'var(--space-2)', marginTop: 'var(--space-3)' }}>
                <button
                    className="btn btn-sm btn-primary"
                    onClick={() => {
                        setApiToken(value.trim());
                        // The open socket is still the unauthenticated one: it
                        // gets no frames until it re-presents the new token.
                        wsClient.reconnect();
                        onDone();
                    }}
                >
                    Salva
                </button>
                <button className="btn btn-sm" onClick={onDismiss}>
                    Annulla
                </button>
            </div>
        </div>
    );
}
