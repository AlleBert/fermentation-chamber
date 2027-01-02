import { useMemo, useState } from 'react';
import { useMqtt } from '../context/MqttContext';
import { Download, RefreshCw } from 'lucide-react';

// Firmware updates, from the cloud dashboard.
//
// Two operations, deliberately separate:
//   - availability is REPORTED BY THE DEVICE (its own signed-manifest poll) and
//     shown read-only here. The dashboard never decides what is "latest".
//   - install sends one request with a client-generated requestId. The device
//     holds a lease: a second request from a different id while one is live is
//     refused, and a lease that expires without the device acting installs
//     nothing.
//
// A UI timeout is not success. Nothing here marks an install complete: only a
// state arriving from the device does. Before that the panel says the state is
// unknown, which is the honest reading of "I sent a message and have not heard".

const BUSY = new Set(['downloading', 'verifying', 'staged', 'rebooting', 'confirming']);
const SETTLED = new Set(['succeeded', 'failed', 'cancelled', 'rolled-back']);

function newRequestId(): string {
    const c = globalThis.crypto as Crypto | undefined;
    if (c && typeof c.randomUUID === 'function') return c.randomUUID();
    // Older WebViews on a phone are a real deployment target here.
    return `req-${Date.now()}-${Math.random().toString(36).slice(2, 10)}`;
}

export function UpdatePanel() {
    const { publish, updateStatus, connectionStatus, telemetry } = useMqtt();
    const [lastRequest, setLastRequest] = useState<string | null>(null);
    const [sendError, setSendError] = useState<string | null>(null);

    const deviceId = telemetry?.device_id ?? null;
    const connected = connectionStatus === 'Connected';
    const state = updateStatus?.state ?? null;
    const available = updateStatus?.available_release ?? '';
    const availableVersion = updateStatus?.available_version ?? '';
    const installed = updateStatus?.installed_version ?? telemetry?.version ?? 'sconosciuta';

    const blocking = useMemo(() => {
        if (!connected) return 'MQTT non connesso: la richiesta non può essere inviata';
        if (!deviceId) return 'Identificativo dispositivo non ancora noto';
        if (!available) return updateStatus?.availability_reason
            ? `Nessun aggiornamento disponibile (${updateStatus.availability_reason})`
            : 'Il dispositivo non ha ancora comunicato una release disponibile';
        if (state && BUSY.has(state)) return `Aggiornamento già in corso (${state})`;
        return null;
    }, [connected, deviceId, available, state, updateStatus?.availability_reason]);

    const requested = lastRequest !== null && updateStatus?.request_id === lastRequest;
    const acknowledged = requested && state !== null && (SETTLED.has(state) || BUSY.has(state) || state === 'pending' || state === 'deferred');

    const request = () => {
        if (!deviceId || !available) return;
        const requestId = newRequestId();
        setSendError(null);
        const ok = publish(
            `chamber/${deviceId}/update/request`,
            JSON.stringify({ requestId, releaseId: available }),
        );
        if (!ok) {
            // Not queued, not retrying silently: the operator sees why nothing
            // will happen.
            setSendError('Richiesta non inviata: broker non raggiungibile');
            return;
        }
        setLastRequest(requestId);
    };

    return (
        <div className="card" style={{ padding: 16, display: 'flex', flexDirection: 'column', gap: 12 }}>
            <div style={{ display: 'flex', alignItems: 'center', gap: 8 }}>
                <Download size={18} />
                <h3 style={{ margin: 0, fontSize: 16 }}>Aggiornamento firmware</h3>
            </div>

            <dl style={{ display: 'grid', gridTemplateColumns: 'auto 1fr', gap: '4px 12px', margin: 0, fontSize: 13 }}>
                <dt>Installata</dt>
                <dd style={{ margin: 0 }}><code>{installed}</code></dd>

                <dt>Disponibile</dt>
                <dd style={{ margin: 0 }}>
                    {availableVersion ? <code>{availableVersion}</code> : <em>nessuna</em>}
                </dd>

                <dt>Stato</dt>
                <dd style={{ margin: 0 }}>
                    {state ?? <em>non comunicato dal dispositivo</em>}
                    {updateStatus?.reason ? <span style={{ opacity: 0.7 }}> — {updateStatus.reason}</span> : null}
                </dd>

                {typeof updateStatus?.boot_attempts === 'number' && (
                    <>
                        <dt>Tentativi di avvio</dt>
                        <dd style={{ margin: 0 }}>{updateStatus.boot_attempts}</dd>
                    </>
                )}
            </dl>

            {state === 'downloading' && (
                (() => {
                    const off = updateStatus?.image_offset ?? 0;
                    const size = updateStatus?.image_size ?? 0;
                    const stalls = updateStatus?.stall_count ?? 0;
                    const pct = size > 0 ? Math.min(100, Math.round((off / size) * 100)) : null;
                    return (
                        <div style={{ display: 'flex', flexDirection: 'column', gap: 4 }}>
                            <div style={{ display: 'flex', justifyContent: 'space-between', fontSize: 12 }}>
                                <span>Download in corso{pct !== null ? ` — ${pct}%` : ' — in corso'}</span>
                                {size > 0 && (
                                    <span style={{ opacity: 0.7 }}>
                                        {off.toLocaleString('it-IT')} / {size.toLocaleString('it-IT')} byte
                                    </span>
                                )}
                            </div>
                            <div style={{ height: 6, borderRadius: 3, background: 'var(--color-gray-100)', overflow: 'hidden' }}>
                                <div style={{
                                    height: '100%',
                                    width: `${pct ?? 8}%`,
                                    background: 'var(--color-rose, #D48C9E)',
                                    transition: 'width 0.6s ease',
                                    ...(pct === null ? { opacity: 0.5 } : {})
                                }} />
                            </div>
                            {stalls > 0 && (
                                <span style={{ fontSize: 11, opacity: 0.7 }}>
                                    {stalls} riav{stalls === 1 ? 'vio' : 'vii'} senza progresso (il radio è il solito nervoso)
                                </span>
                            )}
                        </div>
                    );
                })()
            )}

            {telemetry?.reset_reason && (
                <p style={{ margin: 0, fontSize: 11, opacity: 0.65 }}>
                    Ultimo avvio: <code>{telemetry.reset_reason}</code>
                    {typeof telemetry.reboot_count === 'number' && telemetry.reboot_count > 0 && (
                        <> · avvio n. {telemetry.reboot_count}</>
                    )}
                </p>
            )}

            <button
                className="btn btn-primary"
                onClick={request}
                disabled={blocking !== null}
                title={blocking ?? 'Richiedi al dispositivo di installare la release disponibile'}
                style={{ opacity: blocking ? 0.5 : 1 }}
            >
                Richiedi installazione di {availableVersion || available}
            </button>

            {blocking && <p style={{ fontSize: 12, opacity: 0.75, margin: 0 }}>{blocking}</p>}
            {sendError && <p style={{ fontSize: 12, color: 'var(--color-error, #EF4444)', margin: 0 }}>{sendError}</p>}

            {lastRequest && !acknowledged && (
                // The honest middle state: the message left, the device has not
                // answered. Do not call this success.
                <p style={{ fontSize: 12, margin: 0, display: 'flex', alignItems: 'center', gap: 6 }}>
                    <RefreshCw size={12} />
                    Richiesta <code>{lastRequest}</code> inviata, stato non ancora confermato dal dispositivo.
                </p>
            )}

            {acknowledged && (
                <p style={{ fontSize: 12, margin: 0 }}>
                    Il dispositivo ha preso in carico la richiesta: stato <strong>{state}</strong>.
                </p>
            )}
        </div>
    );
}
