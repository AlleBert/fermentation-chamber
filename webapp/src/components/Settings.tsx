import { useState } from 'react';
import { TriangleAlert, Brain } from 'lucide-react';
import { PIDControlCard } from './PIDControlCard';
import { UpdatePanel } from './UpdatePanel';
import type { SystemStatus } from '../../../shared/types';

interface SettingsProps {
    status: SystemStatus | null;
}

export function Settings({ status }: SettingsProps) {
    const [guardianLevel, setGuardianLevel] = useState(0);

    const handleGuardianToggle1 = () => {
        if (guardianLevel === 0) setGuardianLevel(1);
        else setGuardianLevel(0);
    };

    const handleGuardianToggle2 = () => {
        if (guardianLevel === 1) setGuardianLevel(2);
        else if (guardianLevel === 2) setGuardianLevel(1);
    };

    return (
        <div className="settings">
            <UpdatePanel />
            <h1 className="page-title">Impostazioni Avanzate</h1>
            <p className="page-subtitle">Configurazione sistema</p>

            {/* GUARDIAN SECTION */}
            {guardianLevel < 2 && (
                <div className="guardian-container" style={{ padding: '24px', textAlign: 'center' }}>
                    {/* Banner 1 */}
                    <div className="card" style={{ border: '2px solid var(--color-rose)', backgroundColor: '#fff5f5' }}>
                        <div style={{ display: 'flex', alignItems: 'center', justifyContent: 'center', gap: '8px', marginBottom: '16px', color: 'var(--color-rose)' }}>
                            <TriangleAlert size={28} />
                            <h3>ATTENZIONE</h3>
                            <TriangleAlert size={28} />
                        </div>
                        <p style={{ fontSize: '18px', marginBottom: '24px', lineHeight: '1.5' }}>
                            Elli sei sicura di voler modificare le impostazioni di sistema senza aver consultato Alle?
                        </p>

                        <div style={{ display: 'flex', justifyContent: 'center', alignItems: 'center', gap: '12px' }}>
                            <span style={{ fontWeight: 600 }}>SBLOCCA 1</span>
                            <label className="switch">
                                <input
                                    type="checkbox"
                                    checked={guardianLevel > 0}
                                    onChange={handleGuardianToggle1}
                                />
                                <span className={`slider round ${guardianLevel > 0 ? 'bg-green' : 'bg-red'}`}></span>
                            </label>
                        </div>
                    </div>

                    {/* Banner 2 - Appears if Level >= 1 */}
                    {guardianLevel >= 1 && (
                        <div className="card" style={{ marginTop: '24px', border: '2px solid var(--color-warning)', backgroundColor: '#fffbeb' }}>
                            <div style={{ display: 'flex', alignItems: 'center', justifyContent: 'center', gap: '8px', marginBottom: '16px', color: 'var(--color-warning)' }}>
                                <Brain size={28} />
                                <h3>PENSACI BENE...</h3>
                            </div>
                            <p style={{ fontSize: '18px', marginBottom: '24px' }}>
                                Sei proprio sicura?
                            </p>

                            <div style={{ display: 'flex', justifyContent: 'center', alignItems: 'center', gap: '12px' }}>
                                <span style={{ fontWeight: 600 }}>CONFERMA</span>
                                <label className="switch">
                                    <input
                                        type="checkbox"
                                        checked={guardianLevel === 2}
                                        onChange={handleGuardianToggle2}
                                    />
                                    <span className="slider round bg-red"></span>
                                </label>
                            </div>
                        </div>
                    )}
                </div>
            )}


            {/* UNLOCKED CONTENT */}
            {guardianLevel === 2 && (
                <div className="animate-fade-in" style={{ display: 'flex', flexDirection: 'column', gap: 'var(--space-8)' }}>
                    {/* PID/Humidity Control Card */}
                    <div className="card-container">
                        <PIDControlCard status={status} />
                    </div>

                    {/* Safety Limits Section */}
                    <div className="settings-section">
                        <h2>Limiti di Sicurezza</h2>
                        <div style={{ display: 'flex', flexDirection: 'column', gap: 'var(--space-5)' }}>
                            <div className="info-row">
                                <span className="label">Temp. Massima Assoluta</span>
                                <span className="value" style={{ color: 'var(--color-error)' }}>{status?.limits?.tempMax ?? '-'}°C</span>
                            </div>
                            <div className="info-row">
                                <span className="label">Temp. Minima Assoluta</span>
                                <span className="value" style={{ color: 'var(--color-info)' }}>{status?.limits?.tempMin ?? '-'}°C</span>
                            </div>
                            <div className="info-row">
                                <span className="label">Timeout Riscaldatore</span>
                                <span className="value">{status?.limits?.heaterTimeout ?? '-'} min</span>
                            </div>
                            <p className="helper-text" style={{ marginTop: 'var(--space-2)' }}>
                                <i>Questi limiti sono hard-coded nel firmware per sicurezza.</i>
                            </p>
                        </div>
                    </div>

                    {/* System Information Section */}
                    <div className="settings-section">
                        <h2>Informazioni Sistema</h2>
                        <div style={{ display: 'flex', flexDirection: 'column', gap: 'var(--space-5)' }}>
                            <div className="info-row">
                                <span className="label">Firmware</span>
                                <span className="value">{status?.version ? `ESP32 v${status.version}` : 'Sconosciuto'}</span>
                            </div>
                            <div className="info-row">
                                <span className="label">Sensore</span>
                                <span className="value">{status?.sensor ?? 'Sconosciuto'} (I2C 0x44)</span>
                            </div>
                            <div className="info-row">
                                <span className="label">Indirizzo IP</span>
                                <span className="value">
                                    {status?.ip ? (
                                        <a href={`http://${status.ip}`} target="_blank" rel="noopener noreferrer" style={{ color: 'var(--color-primary)', textDecoration: 'underline' }}>
                                            {status.ip}
                                        </a>
                                    ) : 'Non connesso'}
                                </span>
                            </div>
                            <div className="info-row">
                                <span className="label">Uptime</span>
                                <span className="value">{status?.uptime ? `${Math.floor(status.uptime / 3600)}h ${Math.floor((status.uptime % 3600) / 60)}m` : '-'}</span>
                            </div>
                        </div>
                    </div>
                </div>
            )}

        </div >
    );
}
