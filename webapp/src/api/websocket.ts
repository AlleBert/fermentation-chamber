// WebSocket Client for real-time updates
// Handles WebSocket connection with auto-reconnect

import type { WebSocketMessage, WebSocketUpdate } from '../../../shared/types';
import { getApiToken } from './client';
import { logger } from '../utils/logger';

type UpdateCallback = (data: WebSocketUpdate['data']) => void;

class WebSocketClient {
    private ws: WebSocket | null = null;
    private reconnectTimer: number | null = null;
    private callbacks: Set<UpdateCallback> = new Set();
    private reconnectDelay = 3000;

    connect() {
        const protocol = window.location.protocol === 'https:' ? 'wss:' : 'ws:';
        const wsUrl = `${protocol}//${window.location.host}/ws`;

        logger.state('WS', `Connecting: ${wsUrl}`);

        this.ws = new WebSocket(wsUrl);

        this.ws.onopen = () => {
            logger.state('WS', 'Connected');
            // The device sends nothing until the socket proves the token
            // (WebSrv.cpp). Without this the dashboard would show a permanently
            // stale reading instead of live telemetry.
            this.authenticate();
            if (this.reconnectTimer) {
                clearTimeout(this.reconnectTimer);
                this.reconnectTimer = null;
            }
        };

        this.ws.onmessage = (event) => {
            try {
                const message = JSON.parse(event.data) as WebSocketMessage;
                if (message.type === 'auth') {
                    const ok = message.ok === true;
                    logger.state('WS', ok ? 'Authenticated' : 'Auth rejected - check the API token');
                    return;
                }
                if (message.type === 'update') {
                    this.callbacks.forEach(callback => callback(message.data));
                }
            } catch (error) {
                console.error('WebSocket message parse error:', error);
            }
        };

        this.ws.onerror = (error) => {
            console.error('WebSocket error:', error);
        };

        this.ws.onclose = () => {
            logger.state('WS', 'Disconnected, reconnecting...');
            this.scheduleReconnect();
        };
    }

    private authenticate() {
        const token = getApiToken();
        if (!token) {
            logger.state('WS', 'No API token stored - live updates will be refused');
            return;
        }
        this.ws?.send(JSON.stringify({ type: 'auth', token }));
    }

    /** Re-send the token after the operator saves a new one. */
    reauthenticate() {
        if (this.ws && this.ws.readyState === WebSocket.OPEN) this.authenticate();
    }

    private scheduleReconnect() {
        if (this.reconnectTimer) return;

        this.reconnectTimer = window.setTimeout(() => {
            this.reconnectTimer = null;
            this.connect();
        }, this.reconnectDelay);
    }

    /** Drop and re-open, e.g. after the operator saves a different token. */
    reconnect() {
        this.disconnect();
        this.connect();
    }

    disconnect() {
        if (this.reconnectTimer) {
            clearTimeout(this.reconnectTimer);
            this.reconnectTimer = null;
        }

        if (this.ws) {
            this.ws.close();
            this.ws = null;
        }
    }

    onUpdate(callback: UpdateCallback) {
        this.callbacks.add(callback);
        return () => {
            this.callbacks.delete(callback);
        };
    }

    send(data: any) {
        if (this.ws && this.ws.readyState === WebSocket.OPEN) {
            this.ws.send(JSON.stringify(data));
        }
    }
}

export const wsClient = new WebSocketClient();
