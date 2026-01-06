/**
 * Centralized logger for the Fermentation Chamber WebApp.
 * Allows toggling debug logs globally.
 * 
 * To enable/disable logs manually in the console:
 *   localStorage.setItem('debug_enabled', 'true') // or 'false'
 */

const isDebugEnabled = () => {
    // Disabled by default. Enabled only if localStorage flag is explicitly 'true'
    return localStorage.getItem('debug_enabled') === 'true';
};

// Immediate instruction message (always visible)
console.info(
    '%c[SYSTEM] Advanced debugging is DISABLED. To enable it, run: %clocalStorage.setItem("debug_enabled", "true")%c and refresh.',
    'color: #0ea5e9;',
    'color: #0ea5e9; font-weight: bold; background: #0c4a6e; padding: 2px 4px; border-radius: 4px;',
    'color: #0ea5e9;'
);

export const logger = {
    // PID Synchronization logs
    pid: (...args: any[]) => {
        if (isDebugEnabled()) {
            console.log('%c[PID SYNC]', 'color: #8b5cf6; font-weight: bold;', ...args);
        }
    },

    // Real-time PID calculation logs (from Dashboard)
    pidDebug: (...args: any[]) => {
        if (isDebugEnabled()) {
            console.log('%c[PID-DEBUG]', 'color: #d946ef; font-weight: bold;', ...args);
        }
    },

    // MQTT protocol logs (RAW and Inbound)
    mqtt: {
        raw: (topic: string, payload: string) => {
            if (isDebugEnabled()) {
                const preview = payload.substring(0, 100) + (payload.length > 100 ? '...' : '');
                console.log('%c[MQTT RAW]', 'color: #64748b;', `Topic: ${topic}, Payload: ${preview}`, { full: payload });
            }
        },
        inbound: (type: string, data: any) => {
            if (isDebugEnabled()) {
                console.log(`%c[MQTT INBOUND] ${type}:`, 'color: #10b981; font-weight: bold;', data);
            }
        },
        outbound: (topic: string, data: any) => {
            if (isDebugEnabled()) {
                console.log(`%c[MQTT OUTBOUND] Topic: ${topic}`, 'color: #3b82f6; font-weight: bold;', data);
            }
        },
        error: (...args: any[]) => {
            console.error('%c[MQTT ERROR]', 'color: #ef4444; font-weight: bold;', ...args);
        }
    },

    // State management and reconciliation logs
    state: (module: string, message: string, data?: any) => {
        if (isDebugEnabled()) {
            console.log(`%c[STATE:${module}]`, 'color: #f59e0b;', message, data || '');
        }
    },

    // Generic information
    info: (...args: any[]) => {
        if (isDebugEnabled()) {
            console.log('%c[INFO]', 'color: #0ea5e9;', ...args);
        }
    }
};
