// Main App Component
// Integrates all components with bottom navigation and page routing

import { useState, useEffect } from 'react';
import { Dashboard } from './components/Dashboard';
import { LiveChart } from './components/LiveChart';
import { Settings as SettingsPage } from './components/Settings';
import { Presets } from './components/Presets';
import { Logs } from './components/Logs';
// import { useWebSocket } from './hooks/useWebSocket';
import { useMqtt } from './context/MqttContext';
import { ConnectionSettings } from './components/ConnectionSettings';
import { apiClient } from './api/client';
import type { SystemStatus } from '../../shared/types';
import { LayoutDashboard, ScrollText, Settings as SettingsIcon, Utensils } from 'lucide-react';
import { ToastProvider } from './context/ToastContext';
import './styles/index.css';

interface DataPoint {
    time: string;
    temperature: number;
    humidity: number;
}

type Page = 'dashboard' | 'presets' | 'logs' | 'settings';

function App() {
    const [status, setStatus] = useState<SystemStatus | null>(() => {
        const saved = localStorage.getItem('systemStatus');
        return saved ? JSON.parse(saved) : null;
    });
    const [chartData, setChartData] = useState<DataPoint[]>([]);
    const [activePage, setActivePage] = useState<Page>('dashboard');
    // const { data: wsData, connected } = useWebSocket(); // Replaced by MQTT
    const { telemetry, pidParams, deviceAvailability, isConfigured } = useMqtt();

    // Fetch initial status (via API if local, or rely on MQTT retained message)
    const fetchStatus = async () => {
        // Suppress local API calls if on a public domain (e.g., Vercel)
        const isLocal = window.location.hostname === 'localhost' ||
            window.location.hostname === '127.0.0.1' ||
            window.location.hostname.endsWith('.local') ||
            window.location.hostname.startsWith('192.168.');

        if (!isLocal) {
            // console.log('Skipping local API fetch on public domain');
            return;
        }

        try {
            const data = await apiClient.getStatus();
            setStatus(prev => {
                if (!prev) return data;
                return {
                    ...prev,
                    ...data,
                    // Preserve PID if already received via MQTT but not yet in REST
                    pid: data.pid || prev.pid
                };
            });
        } catch (error) {
            console.error('Failed to fetch status:', error);
        }
    };

    useEffect(() => {
        // Initial fetch with a small delay to ensure ESP32 is ready
        const timer = setTimeout(() => {
            fetchStatus();
        }, 1000);

        // Retry every 10 seconds if still no status
        const interval = setInterval(() => {
            if (!status) fetchStatus();
        }, 10000);

        return () => {
            clearTimeout(timer);
            clearInterval(interval);
        };
    }, [status === null]);

    // Update SystemStatus from MQTT Telemetry
    useEffect(() => {
        if (telemetry) {
            const now = new Date();
            const timeStr = now.toLocaleTimeString('it-IT', { hour: '2-digit', minute: '2-digit' });

            setChartData(prev => {
                const newData = [...prev, {
                    time: timeStr,
                    temperature: telemetry.temperature,
                    humidity: telemetry.humidity,
                }];

                // Keep only last 60 data points (1 minute at 1 second intervals)
                return newData.slice(-60);
            });

            // Update sensor and program data in status
            setStatus(prev => {
                const base = prev || ({
                    setpoints: { temperature: 0, humidity: 0 },
                    wifi: { rssi: -100, ip: '', ssid: '' },
                    active_program: { active: false, name: '', remaining: 0 }
                } as SystemStatus);

                const active_program = telemetry.active_program !== undefined
                    ? telemetry.active_program
                    : base.active_program;

                // CRITICAL: Destructure telemetry to exclude 'pid' from general status updates.
                // This ensures that PID parameters (Kp, Ki, Kd) are ONLY updated via their 
                // dedicated /pid/status channel, preventing stale data in general 
                // heartbeat messages from overwriting the current calibrated values.
                const { pid: _unusedPid, ...telemetryWithoutPid } = telemetry;

                return {
                    ...base,
                    ...telemetryWithoutPid,
                    mode: (telemetry.mode as 'auto' | 'manual') || base.mode || 'manual',
                    wifi: telemetry.ip ? {
                        rssi: telemetry.rssi ?? base.wifi?.rssi ?? 0,
                        ip: telemetry.ip,
                        ssid: base.wifi?.ssid ?? ''
                    } : base.wifi,
                    active_program
                } as SystemStatus;
            });

            if (telemetry?.device_id) {
                localStorage.setItem('last_device_id', telemetry.device_id);
            }
        }
    }, [telemetry]);

    // Update PID specifically (Event-driven)
    useEffect(() => {
        if (pidParams) {
            setStatus(prev => {
                const base = prev || ({
                    setpoints: { temperature: 0, humidity: 0 },
                    wifi: { rssi: -100, ip: '', ssid: '' },
                    active_program: { active: false, name: '', remaining: 0 }
                } as SystemStatus);

                return {
                    ...base,
                    pid: pidParams
                };
            });
        }
    }, [pidParams]);

    // Persist status to local storage whenever it changes
    useEffect(() => {
        if (status) {
            localStorage.setItem('systemStatus', JSON.stringify(status));
        }
    }, [status]);

    // Show login screen if not configured
    if (!isConfigured) {
        return <ConnectionSettings />;
    }



    // Navigation button component
    const NavButton = ({ page, icon, label }: { page: Page; icon: React.ReactNode; label: string }) => (
        <button
            onClick={() => setActivePage(page)}
            className={`nav-btn ${activePage === page ? 'active' : ''}`}
        >
            <span className="icon">{icon}</span>
            <span className="label">{label}</span>
        </button>
    );

    return (
        <ToastProvider>
            <div className="app">
                <main className="content">
                    {activePage === 'dashboard' && (
                        <>
                            <Dashboard
                                status={status}
                                liveData={null}
                                connected={deviceAvailability === 'online'}
                                onUpdate={fetchStatus}
                            />

                            {chartData.length > 0 && (
                                <LiveChart data={chartData} />
                            )}
                        </>
                    )}

                    {activePage === 'settings' && (
                        <SettingsPage status={status} />
                    )}

                    {activePage === 'presets' && (
                        <Presets
                            status={status}
                            onNavigate={() => setActivePage('dashboard')}
                        />
                    )}

                    {activePage === 'logs' && (
                        <Logs />
                    )}
                </main>

                {/* Bottom Navigation */}
                <nav className="bottom-nav">
                    <div className="nav-container">
                        <div className="nav-buttons">
                            <NavButton page="dashboard" icon={<LayoutDashboard size={24} />} label="Dashboard" />
                            <NavButton page="presets" icon={<Utensils size={24} />} label="Programmi" />
                            <NavButton page="logs" icon={<ScrollText size={24} />} label="Logs" />
                            <NavButton page="settings" icon={<SettingsIcon size={24} />} label="Impostazioni" />
                        </div>
                    </div>
                </nav>
            </div>
        </ToastProvider>
    );
}

export default App;
