// WebSocket Client for real-time updates
// Handles WebSocket connection with auto-reconnect

import type { WebSocketUpdate } from '../../../shared/types';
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
            if (this.reconnectTimer) {
                clearTimeout(this.reconnectTimer);
                this.reconnectTimer = null;
            }
        };

        this.ws.onmessage = (event) => {
            try {
                const message = JSON.parse(event.data) as WebSocketUpdate;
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

    private scheduleReconnect() {
        if (this.reconnectTimer) return;

        this.reconnectTimer = window.setTimeout(() => {
            this.reconnectTimer = null;
            this.connect();
        }, this.reconnectDelay);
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
