import React, { createContext, useContext, useEffect, useState, ReactNode } from 'react';
import mqtt, { MqttClient } from 'mqtt';

interface TelemetryData {
    temp: number;
    hum: number;
    heater: boolean;
    humidifier: boolean;
    fan: boolean;
    mode: string;
    device_id: string;
    uptime: number;
}

interface MqttContextType {
    client: MqttClient | null;
    connectionStatus: 'Connected' | 'Disconnected' | 'Connecting' | 'Error';
    telemetry: TelemetryData | null;
    connect: (brokerUrl: string, options: any) => void;
    disconnect: () => void;
    publish: (topic: string, message: string) => void;
    isAuthenticated: boolean;
}

const MqttContext = createContext<MqttContextType | undefined>(undefined);

export const MqttProvider: React.FC<{ children: ReactNode }> = ({ children }) => {
    const [client, setClient] = useState<MqttClient | null>(null);
    const [connectionStatus, setConnectionStatus] = useState<'Connected' | 'Disconnected' | 'Connecting' | 'Error'>('Disconnected');
    const [telemetry, setTelemetry] = useState<TelemetryData | null>(null);
    const [isAuthenticated, setIsAuthenticated] = useState(false);

    useEffect(() => {
        // Check for saved credentials on mount
        const savedConfig = localStorage.getItem('mqtt_config');
        if (savedConfig) {
            const config = JSON.parse(savedConfig);
            connect(config.brokerUrl, config.options);
        }
    }, []);

    const connect = (brokerUrl: string, options: any) => {
        setConnectionStatus('Connecting');

        // Ensure wss protocol for browser
        // Helper to clean and format HiveMQ Cloud URL
        let hostname = brokerUrl.trim();
        // Remove protocols
        hostname = hostname.replace(/^wss?:\/\//, '').replace(/^tls:\/\//, '').replace(/\/$/, '');
        // Remove port if present to avoid duplication (we force 8884)
        hostname = hostname.replace(/:\d+$/, '');

        // Force WSS on port 8884 with /mqtt path (standard for HiveMQ Cloud WebSockets)
        const url = `wss://${hostname}:8884/mqtt`;

        console.log('Connecting to:', url, 'as', options.username);

        const newClient = mqtt.connect(url, options);

        newClient.on('connect', () => {
            setConnectionStatus('Connected');
            setIsAuthenticated(true);
            console.log('MQTT Connected');

            // Save valid config
            localStorage.setItem('mqtt_config', JSON.stringify({ brokerUrl, options }));

            // Subscribe to status
            // We assume device_id is part of subscription or we wildcard
            // Ideally user inputs device_id too, but for now we wildcard or hardcode 'chamber/+/status'
            newClient.subscribe('chamber/+/status');
        });

        newClient.on('message', (topic, message) => {
            if (topic.includes('status')) {
                try {
                    const payload = JSON.parse(message.toString());
                    setTelemetry(payload);
                } catch (e) {
                    console.error('Failed to parse telemetry', e);
                }
            }
        });

        newClient.on('error', (err) => {
            console.error('MQTT Error:', err);
            setConnectionStatus('Error');
            newClient.end();
        });

        newClient.on('close', () => {
            setConnectionStatus('Disconnected');
        });

        setClient(newClient);
    };

    const disconnect = () => {
        if (client) {
            client.end();
            setClient(null);
            setConnectionStatus('Disconnected');
            setIsAuthenticated(false);
            localStorage.removeItem('mqtt_config');
        }
    };

    const publish = (topic: string, message: string) => {
        if (client) {
            client.publish(topic, message);
        }
    };

    return (
        <MqttContext.Provider value={{ client, connectionStatus, telemetry, connect, disconnect, publish, isAuthenticated }}>
            {children}
        </MqttContext.Provider>
    );
};

export const useMqtt = () => {
    const context = useContext(MqttContext);
    if (context === undefined) {
        throw new Error('useMqtt must be used within a MqttProvider');
    }
    return context;
};
