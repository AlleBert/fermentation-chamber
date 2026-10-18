// Main App Component
// Integrates all components with bottom navigation and page routing

import { useState, useEffect } from 'react';
import { Dashboard } from './components/Dashboard';
import { LiveChart } from './components/LiveChart';
import { Settings as SettingsPage } from './components/Settings';
import { Presets } from './components/Presets';
import { Logs } from './components/Logs';
import { useWebSocket } from './hooks/useWebSocket';
import { useMqtt } from './context/MqttContext';
import { ConnectionSettings } from './components/ConnectionSettings';
import { TokenPrompt } from './components/TokenPrompt';
import { apiClient, onUnauthorized } from './api/client';
import { isDeviceHosted } from './api/mode';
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
    // The device pushes state over its own WebSocket when the UI is served by
    // the device; the cloud path pushes the same state over MQTT.
    const { data: wsData, connected: wsConnected } = useWebSocket(isDeviceHosted);
    const { telemetry, pidParams, deviceAvailability, isConfigured } = useMqtt();
    const [needsToken, setNeedsToken] = useState(false);

    // Fetch initial status (via API if local, or rely on MQTT retained message)
    const fetchStatus = async () => {
        // The REST API only exists on the device itself.
        if (!isDeviceHosted) return;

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

                return {
                    ...base,
                    ...telemetry,
                    mode: (telemetry.mode as 'auto' | 'manual') || base.mode || 'manual',
                    wifi: telemetry.ip ? {
                        rssi: telemetry.wifi?.rssi ?? base.wifi?.rssi ?? 0,
                        ip: telemetry.ip,
                        ssid: base.wifi?.ssid ?? ''
                    } : base.wifi
                } as SystemStatus;
            });

            if (telemetry?.device_id) {
                localStorage.setItem('last_device_id', telemetry.device_id);
            }
        }
    }, [telemetry]);

    // Real-time updates pushed by the device over WebSocket
    useEffect(() => {
        if (!wsData) return;

        const timeStr = new Date().toLocaleTimeString('it-IT', { hour: '2-digit', minute: '2-digit' });

        setChartData(prev => [...prev, {
            time: timeStr,
            temperature: wsData.temperature,
            humidity: wsData.humidity,
        }].slice(-60));

        setStatus(prev => (prev ? { ...prev, ...wsData } : wsData));
    }, [wsData]);

    // The device protects commands with a token: ask for it once, on 401.
    useEffect(() => onUnauthorized(() => setNeedsToken(true)), []);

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

    // The cloud login is only needed when the UI is not served by the device.
    // Opening http://<device-ip>/ shows the dashboard directly (REST + WS).
    if (!isDeviceHosted && !isConfigured) {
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
                            {needsToken && (
                                <TokenPrompt
                                    onDone={() => { setNeedsToken(false); fetchStatus(); }}
                                    onDismiss={() => setNeedsToken(false)}
                                />
                            )}

                            <Dashboard
                                status={status}
                                liveData={null}
                                connected={isDeviceHosted ? wsConnected : deviceAvailability === 'online'}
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
