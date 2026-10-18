// Transport selection.
//
// The same UI is served from two different places and must talk to the
// controller in two different ways:
//
//  - "device": the page was served by the ESP32 itself (plain HTTP on a private
//     address, or the local dev server with its proxy). Same-origin requests
//     work, so use the REST API + WebSocket. Works with no cloud, no login.
//  - "remote": the page was served from anywhere else (e.g. Vercel over HTTPS).
//     The device is LAN-only, so the only reachable path is the MQTT broker
//     over WSS.
//
// The decision is based on where the app is *served*, not on whether MQTT
// credentials happen to be configured.

export type TransportMode = 'device' | 'remote';

function isPrivateIPv4(hostname: string): boolean {
    const parts = hostname.split('.');
    if (parts.length !== 4) return false;
    const octets = parts.map(Number);
    if (octets.some(o => !Number.isInteger(o) || o < 0 || o > 255)) return false;

    const [a, b] = octets;
    if (a === 10) return true;                        // 10.0.0.0/8
    if (a === 127) return true;                       // loopback
    if (a === 192 && b === 168) return true;          // 192.168.0.0/16
    if (a === 172 && b >= 16 && b <= 31) return true; // 172.16.0.0/12
    return false;
}

export function detectTransportMode(
    location: Location = window.location
): TransportMode {
    const { protocol, hostname } = location;

    // The device only ever serves plain HTTP.
    if (protocol !== 'http:') return 'remote';

    if (hostname === 'localhost' || hostname === '127.0.0.1') return 'device';
    if (hostname.endsWith('.local')) return 'device';

    return isPrivateIPv4(hostname) ? 'device' : 'remote';
}

export const transportMode: TransportMode = detectTransportMode();
export const isDeviceHosted: boolean = transportMode === 'device';
