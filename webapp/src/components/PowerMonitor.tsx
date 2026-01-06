import React, { useState } from 'react';
import { Zap, Info } from 'lucide-react';

interface PowerMonitorProps {
    heaterActive: boolean;
    heaterPower: number;
    cycleEnergy: number;
    cycleCost: number;
}

const PowerMonitor: React.FC<PowerMonitorProps> = ({
    heaterActive,
    heaterPower,
    cycleEnergy,
    cycleCost
}) => {
    const [showTooltip, setShowTooltip] = useState(false);

    return (
        <div
            style={{ position: 'relative' }}
            onMouseEnter={() => setShowTooltip(true)}
            onMouseLeave={() => setShowTooltip(false)}
            onClick={() => setShowTooltip(!showTooltip)}
        >
            <div style={{
                display: 'flex',
                alignItems: 'center',
                gap: '8px',
                padding: '6px 12px',
                backgroundColor: heaterActive ? 'rgba(250, 204, 21, 0.08)' : 'var(--color-gray-50)',
                borderRadius: '12px',
                border: heaterActive ? '1px solid rgba(250, 204, 21, 0.2)' : '1px solid var(--color-gray-200)',
                transition: 'all 0.3s cubic-bezier(0.4, 0, 0.2, 1)',
                cursor: 'pointer',
                boxShadow: heaterActive ? '0 2px 10px rgba(250, 204, 21, 0.1)' : 'none'
            }}>
                <Zap
                    size={16}
                    style={{
                        color: heaterActive ? '#facc15' : 'var(--color-gray-400)',
                        fill: heaterActive ? '#facc15' : 'none',
                        filter: heaterActive ? 'drop-shadow(0 0 3px rgba(250, 204, 21, 0.4))' : 'none'
                    }}
                    className={heaterActive ? 'animate-pulse-slow' : ''}
                />

                <span style={{
                    fontSize: '14px',
                    fontWeight: 700,
                    color: 'var(--color-gray-900)',
                    fontFamily: 'monospace'
                }}>
                    {cycleEnergy.toFixed(1)} Wh
                </span>
            </div>

            {/* Tooltip con palette coerente */}
            {showTooltip && (
                <div style={{
                    position: 'absolute',
                    top: 'calc(100% + 10px)',
                    right: 0,
                    width: '180px',
                    backgroundColor: 'white',
                    borderRadius: '12px',
                    padding: '12px',
                    boxShadow: '0 10px 25px -5px rgba(0, 0, 0, 0.1), 0 8px 10px -6px rgba(0, 0, 0, 0.1)',
                    border: '1px solid var(--color-gray-100)',
                    zIndex: 100,
                    animation: 'fadeInUp 0.2s ease-out'
                }}>
                    <div style={{ display: 'flex', flexDirection: 'column', gap: '8px' }}>
                        <div style={{ display: 'flex', justifyContent: 'space-between', alignItems: 'center' }}>
                            <span style={{ fontSize: '12px', color: 'var(--color-gray-500)' }}>Potenza:</span>
                            <span style={{ fontSize: '13px', fontWeight: 600, color: heaterActive ? '#eab308' : 'var(--color-gray-600)' }}>
                                {heaterActive ? `${heaterPower} W` : '0 W'}
                            </span>
                        </div>
                        <div style={{ height: '1px', backgroundColor: 'var(--color-gray-100)' }} />
                        <div style={{ display: 'flex', justifyContent: 'space-between', alignItems: 'center' }}>
                            <span style={{ fontSize: '12px', color: 'var(--color-gray-500)' }}>Costo Ciclo:</span>
                            <span style={{ fontSize: '13px', fontWeight: 600, color: 'var(--color-gray-900)' }}>
                                € {cycleCost.toFixed(3)}
                            </span>
                        </div>
                        <div style={{
                            fontSize: '10px',
                            color: 'var(--color-gray-400)',
                            marginTop: '4px',
                            fontStyle: 'italic',
                            textAlign: 'center'
                        }}>
                            Dati basati su stima hardware
                        </div>
                    </div>
                    {/* Tooltip arrow */}
                    <div style={{
                        position: 'absolute',
                        top: '-6px',
                        right: '15px',
                        width: '12px',
                        height: '12px',
                        backgroundColor: 'white',
                        borderLeft: '1px solid var(--color-gray-100)',
                        borderTop: '1px solid var(--color-gray-100)',
                        transform: 'rotate(45deg)'
                    }} />
                </div>
            )}

            <style dangerouslySetInnerHTML={{
                __html: `
                @keyframes pulse-zap-slow {
                    0%, 100% { transform: scale(1); opacity: 1; }
                    50% { transform: scale(1.1); opacity: 0.7; }
                }
                @keyframes fadeInUp {
                    from { opacity: 0; transform: translateY(5px); }
                    to { opacity: 1; transform: translateY(0); }
                }
                .animate-pulse-slow {
                    animation: pulse-zap-slow 2s ease-in-out infinite;
                }
            `}} />
        </div>
    );
};

export default PowerMonitor;
