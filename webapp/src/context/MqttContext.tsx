import React, { createContext, useContext, useEffect, useState, useRef, ReactNode } from 'react';
import mqtt, { MqttClient } from 'mqtt';
import { logger } from '../utils/logger';
import { RearmAck, SystemStatus, UpdateStatus } from '../../../shared/types';
import { BROKER_HOST } from '../api/mqttEndpoint';

// Use SystemStatus directly instead of redefining TelemetryData
// but alias it for compatibility if needed, or just replace usages.
type TelemetryData = SystemStatus;


interface MqttContextType {
    client: MqttClient | null;
    connectionStatus: 'Connected' | 'Disconnected' | 'Connecting' | 'Error';
    deviceAvailability: 'online' | 'offline' | 'unknown';
    telemetry: TelemetryData | null;
    pidParams: any | null;
    presets: any[];
    logs: any[];
    connect: (brokerUrl: string, options: any) => void;
    disconnect: () => void;
    publish: (topic: string, message: string) => boolean;
    updateStatus: UpdateStatus | null;
    rearmAck: RearmAck | null;
    requestRearm: (requestId: string) => boolean;
    clearLogs: () => void;
    isConfigured: boolean;
}

const MqttContext = createContext<MqttContextType | undefined>(undefined);

export const MqttProvider: React.FC<{ children: ReactNode }> = ({ children }) => {
    const [client, setClient] = useState<MqttClient | null>(null);
    const [connectionStatus, setConnectionStatus] = useState<'Connected' | 'Disconnected' | 'Connecting' | 'Error'>('Disconnected');
    const [deviceAvailability, setDeviceAvailability] = useState<'online' | 'offline' | 'unknown'>('unknown');
    const [telemetry, setTelemetry] = useState<TelemetryData | null>(null);
    const [updateStatus, setUpdateStatus] = useState<UpdateStatus | null>(null);
    const [rearmAck, setRearmAck] = useState<RearmAck | null>(null);
    const [pidParams, setPidParams] = useState<any | null>(null);
    const [presets, setPresets] = useState<any[]>([]);
    const [isConfigured, setIsConfigured] = useState(false);
    const [logs, setLogs] = useState<any[]>([]);

    // Version tracking for PID synchronization to prevent race conditions
    const lastSentPidVersion = useRef<number>(0);
    // Wall-clock ms of the last PID write this tab sent. The device stamps its
    // own changes with whatever version it last applied (or 0 before any client
    // write), so comparing those against a Date.now() watermark rejects every
    // device-originated change forever. The pending window is the real question:
    // is there a write of ours still in flight?
    const lastSentPidAt = useRef<number>(0);

    useEffect(() => {
        // Check for saved credentials on mount
        const savedConfig = localStorage.getItem('mqtt_config');
        if (savedConfig) {
            const config = JSON.parse(savedConfig);
            // A saved config for any host other than the current broker points
            // at a retired endpoint (this is exactly the HiveMQ->EMQX case):
            // restoring it would silently reconnect to a dead server on every
            // page load and the dashboard would look connected-but-empty.
            if (config.brokerUrl === BROKER_HOST) {
                connect(config.brokerUrl, config.options);
            } else {
                localStorage.removeItem('mqtt_config');
            }
        }
    }, []);

    // Helper to add log with deduplication
    const addLog = (newLog: any) => {
        setLogs(prevLogs => {
            const lastLog = prevLogs[0]; // Newest first

            // Definiton of "same log": same component, same level, same message
            // And happened recently (e.g. within last 60 seconds)
            // If it's the exact same error forever, we keep folding it.
            if (lastLog &&
                lastLog.component === newLog.component &&
                lastLog.level === newLog.level &&
                lastLog.message === newLog.message) {

                // It's a repeat!
                const updatedLastLog = {
                    ...lastLog,
                    repeatCount: (lastLog.repeatCount || 1) + 1,
                    timestamp: newLog.timestamp // Update time to latest occurrence
                };

                // Replace the first element
                return [updatedLastLog, ...prevLogs.slice(1)];
            }

            // Otherwise, add new log
            return [{ ...newLog, repeatCount: 1 }, ...prevLogs].slice(0, 100); // Keep max 100 logs
        });
    };

    const connect = (brokerUrl: string, options: any) => {
        setConnectionStatus('Connecting');

        // Ensure wss protocol for browser. The old broker (HiveMQ Cloud) put
        // secure WebSockets on 8884; EMQX Cloud uses the standard 8084 with
        // path /mqtt. Hardcoding the transport here is deliberate: the browser
        // can only speak WSS, so whatever host is passed, the URL is ours to
        // build.
        let hostname = brokerUrl.trim();
        // Remove protocols
        hostname = hostname.replace(/^wss?:\/\//, '').replace(/^tls:\/\//, '').replace(/\/$/, '');
        // Remove port if present to avoid duplication (we force 8084)
        hostname = hostname.replace(/:\d+$/, '');

        const url = `wss://${hostname}:8084/mqtt`;

        const newClient = mqtt.connect(url, options);

        newClient.on('connect', () => {
            setConnectionStatus('Connected');
            setIsConfigured(true);

            // Save valid config
            localStorage.setItem('mqtt_config', JSON.stringify({ brokerUrl, options }));

            // Subscribe to status AND logs AND availability AND presets
            newClient.subscribe([
                'chamber/+/status',
                'chamber/+/log',
                'chamber/+/availability',
                'chamber/+/preset/list',
                'chamber/+/pid/status',
                'chamber/+/update/status',
                'chamber/+/rearm/ack'
            ]);
        });

        newClient.on('message', (topic, message) => {
            const payloadStr = message.toString();
            logger.mqtt.raw(topic, payloadStr);

            if (topic.endsWith('/pid/status')) {
                try {
                    const pidPayload = JSON.parse(payloadStr);
                    logger.mqtt.inbound('PID Status', pidPayload);

                    // RECONCILIATION LOGIC:
                    // 1. If 'boot' is true, firmware restarted - accept unconditionally as the new truth
                    // 2. Otherwise, only accept if version is >= last sent version (ignores old out-of-order messages)
                    const pending = Date.now() - lastSentPidAt.current < 5000;
                    if (
                        pidPayload.boot ||
                        !pending ||
                        pidPayload.ver >= lastSentPidVersion.current
                    ) {
                        logger.state('MQTT', `Syncing PID state: version ${pidPayload.ver} is valid.`);
                        setPidParams(pidPayload);
                        // If it's a boot, we might want to reset our local version tracker to match
                        if (pidPayload.boot) {
                            lastSentPidVersion.current = pidPayload.ver || 0;
                        }
                    } else {
                        logger.state('MQTT', `REJECTED stale PID update: ver=${pidPayload.ver} < last_sent=${lastSentPidVersion.current}`);
                    }
                } catch (e) {
                    logger.mqtt.error('Failed to parse PID status', e);
                }
            } else if (topic.endsWith('/rearm/ack')) {
                try {
                    const ack = JSON.parse(payloadStr);
                    logger.state('MQTT', `Rearm ack: applied=${ack.applied} pending=${ack.pending_rearm} ${ack.reason ?? ''}`);
                    setRearmAck(ack);
                } catch (e) {
                    logger.mqtt.error('Failed to parse rearm ack', e);
                }
            } else if (topic.endsWith('/update/status')) {
                // Must be tested before the plain /status branch: the same
                // suffix matcher would otherwise merge an update record into
                // the telemetry object.
                try {
                    setUpdateStatus(JSON.parse(payloadStr));
                    logger.mqtt.inbound('Update Status', JSON.parse(payloadStr));
                } catch (e) {
                    logger.mqtt.error('Failed to parse update status', e);
                }
            } else if (topic.endsWith('/status')) {
                try {
                    const payload = JSON.parse(payloadStr);
                    setTelemetry(prev => {
                        if (!prev) return payload;
                        return { ...prev, ...payload };
                    });
                } catch (e) {
                    console.error('Failed to parse telemetry', e);
                }
            } else if (topic.endsWith('/log')) {
                try {
                    const logPayload = JSON.parse(payloadStr);
                    addLog({
                        ...logPayload,
                        timestamp: logPayload.timestamp || Date.now(),
                        id: `${Date.now()}-${Math.random().toString(36).substr(2, 9)}`
                    });
                } catch (e) {
                    console.error('Failed to parse log', e);
                }
            } else if (topic.endsWith('/availability')) {
                const status = payloadStr.trim();
                if (status === 'online' || status === 'offline') {
                    setDeviceAvailability(status as 'online' | 'offline');
                }
            } else if (topic.endsWith('/preset/list')) {
                try {
                    const payload = JSON.parse(payloadStr);
                    if (Array.isArray(payload)) {
                        setPresets(payload);
                    }
                } catch (e) {
                    console.error('Failed to parse presets', e);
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
            setIsConfigured(false);
            localStorage.removeItem('mqtt_config');
        }
    };

    // Remote re-arm. The device only accepts {"confirm":true}: nothing here can
    // accidentally close the heater, and the broker credential is what
    // authorises it (no inbound port on the device is involved).
    const requestRearm = (requestId: string): boolean =>
        publish(
            `chamber/${telemetry?.device_id ?? ''}/rearm/request`,
            JSON.stringify({ confirm: true, requestId }),
        );

    const publish = (topic: string, message: string) => {
        if (client && client.connected) {
            let finalMessage = message;

            // Automatically inject version timestamp for PID set commands
            if (topic.endsWith('/pid/set')) {
                try {
                    const payload = JSON.parse(message);
                    // Add version if not present
                    if (!payload.ver) {
                        payload.ver = Date.now();
                    }
                    // Track the exact version we are sending, and when: the
                    // pending window is what suppresses our own stale echo, not a
                    // comparison against wall-clock forever.
                    lastSentPidVersion.current = payload.ver;
                    lastSentPidAt.current = Date.now();
                    finalMessage = JSON.stringify(payload);
                    logger.pid(`OUTBOUND SYNC: Sending version ${payload.ver}`);
                } catch (e) {
                    logger.mqtt.error('Malformed PID set message', e);
                }
            }

            try {
                const parsed = JSON.parse(finalMessage);
                logger.mqtt.outbound(topic, parsed);
            } catch (e) {
                logger.mqtt.outbound(topic, finalMessage);
            }
            client.publish(topic, finalMessage, { qos: 1 });
            // Returning the truth is what lets a caller stop claiming success:
            // the old void return made every toast a lie when the socket was down.
            return true;
        }
        console.warn('[MQTT OUTBOUND] Cannot publish: client not connected');
        return false;
    };

    const clearLogs = () => {
        setLogs([]);
    };

    return (
        <MqttContext.Provider value={{
            client, connectionStatus, deviceAvailability, telemetry, pidParams,
            presets, logs, connect, disconnect, publish, clearLogs, isConfigured,
            updateStatus, rearmAck, requestRearm
        }}>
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
