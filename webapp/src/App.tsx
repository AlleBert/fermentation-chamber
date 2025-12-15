// Main App Component
// Integrates all components with bottom navigation and page routing

import { useState, useEffect } from 'react';
import { Dashboard } from './components/Dashboard';
import { LiveChart } from './components/LiveChart';
import { Settings } from './components/Settings';
import { Logs } from './components/Logs';
// import { useWebSocket } from './hooks/useWebSocket';
import { useMqtt } from './context/MqttContext';
import { ConnectionSettings } from './components/ConnectionSettings';
import { apiClient } from './api/client';
import type { SystemStatus } from '../../shared/types';
import { LayoutDashboard, ScrollText, Settings as SettingsIcon } from 'lucide-react';
import './styles/index.css';

interface DataPoint {
    time: string;
    temperature: number;
    humidity: number;
}

type Page = 'dashboard' | 'settings' | 'logs';

function App() {
    const [status, setStatus] = useState<SystemStatus | null>(null);
    const [chartData, setChartData] = useState<DataPoint[]>([]);
    const [activePage, setActivePage] = useState<Page>('dashboard');
    // const { data: wsData, connected } = useWebSocket(); // Replaced by MQTT
    const [lastHeartbeat, setLastHeartbeat] = useState<number>(0);
    const [isDeviceOnline, setIsDeviceOnline] = useState(false);
    const { telemetry, connectionStatus, isAuthenticated } = useMqtt();

    // 1. Update heartbeat when telemetry arrives
    useEffect(() => {
        if (telemetry) {
            setLastHeartbeat(Date.now());
            setIsDeviceOnline(true);
        }
    }, [telemetry]);

    // 2. Watchdog to detect device offline (power loss)
    // Runs every 2 seconds, checks if last heartbeat was > 10 seconds ago
    useEffect(() => {
        const interval = setInterval(() => {
            const now = Date.now();
            const threshold = 10000; // 10 seconds timeout
            const isAlive = lastHeartbeat > 0 && (now - lastHeartbeat) < threshold;
            setIsDeviceOnline(prev => {
                if (prev !== isAlive) return isAlive;
                return prev;
            });
        }, 2000);

        return () => clearInterval(interval);
    }, [lastHeartbeat]);

    // Fetch initial status (via API if local, or rely on MQTT retained message)
    useEffect(() => {
        // If we are remote, we might not have API access. 
        // We can build status from telemetry.
        // For now, let's assume we rely on MQTT telemetry for status updates if API fails.
        // But the original code used apiClient.
        // We'll keep apiClient for local, but telemetry updates will drive visuals.
    }, []);

    // Update chart data from MQTT Telemetry
    useEffect(() => {
        if (telemetry) {
            const now = new Date();
            const timeStr = now.toLocaleTimeString('it-IT', { hour: '2-digit', minute: '2-digit' });

            setChartData(prev => {
                const newData = [...prev, {
                    time: timeStr,
                    temperature: telemetry.temp,
                    humidity: telemetry.hum,
                }];

                // Keep only last 60 data points (1 minute at 1 second intervals)
                return newData.slice(-60);
            });

            // Also update SystemStatus "status" object from telemetry so other components work
            // This maps telemetry back to the SystemStatus shape
            setStatus(prev => ({
                ...prev!,
                temperature: telemetry.temp,
                humidity: telemetry.hum,
                heater: telemetry.heater,
                humidifier: telemetry.humidifier,
                fan: telemetry.fan,
                mode: telemetry.mode as 'auto' | 'manual',
                uptime: telemetry.uptime,
                // These might be missing from telemetry, keep previous or default
                setpoints: prev?.setpoints || { temperature: 0, humidity: 0 },
                errors: [],
                wifi: { rssi: 0, ip: '', ssid: '' }
            }));
        }
    }, [telemetry]);

    // Show login screen if not authenticated
    if (!isAuthenticated) {
        return <ConnectionSettings />;
    }


    const fetchStatus = async () => {
        try {
            const data = await apiClient.getStatus();
            setStatus(data);
        } catch (error) {
            console.error('Failed to fetch status:', error);
        }
    };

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
        <div className="app">
            <main className="content">
                {activePage === 'dashboard' && (
                    <>
                        <Dashboard
                            status={status}
                            liveData={null}
                            connected={isDeviceOnline && connectionStatus === 'Connected'}
                            onUpdate={fetchStatus}
                        />

                        {chartData.length > 0 && (
                            <LiveChart data={chartData} />
                        )}
                    </>
                )}

                {activePage === 'settings' && (
                    <Settings />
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
                        <NavButton page="logs" icon={<ScrollText size={24} />} label="Logs" />
                        <NavButton page="settings" icon={<SettingsIcon size={24} />} label="Impostazioni" />
                    </div>
                </div>
            </nav>
        </div>
    );
}

export default App;
