// Custom hook for WebSocket connection
// Manages WebSocket lifecycle and provides real-time data

import { useEffect, useState } from 'react';
import { wsClient } from '../api/websocket';
import type { WebSocketUpdate } from '../../../shared/types';

export function useWebSocket(enabled: boolean = true) {
    const [data, setData] = useState<WebSocketUpdate['data'] | null>(null);
    const [connected, setConnected] = useState(false);

    useEffect(() => {
        // The /ws endpoint only exists on the device itself.
        if (!enabled) return;

        // Connect to WebSocket
        wsClient.connect();

        // Subscribe to updates
        const unsubscribe = wsClient.onUpdate((update) => {
            setData(update);
            setConnected(true);
        });

        // Cleanup on unmount
        return () => {
            unsubscribe();
            wsClient.disconnect();
        };
    }, [enabled]);

    return { data, connected };
}
