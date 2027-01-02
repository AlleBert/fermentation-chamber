// TypeScript type definitions for Fermentation Chamber API
// This file is shared between frontend and documentation

export interface UpdateStatus {
    state: 'idle' | 'pending' | 'deferred' | 'downloading' | 'verifying' |
        'staged' | 'rebooting' | 'confirming' | 'succeeded' | 'failed' |
        'cancelled' | 'rolled-back' | string;
    release_id?: string;
    request_id?: string;
    reason?: string;
    boot_attempts?: number;
    lease_expires_at?: number;
    device_id?: string;
    firmware_version?: string;
    available_release?: string;
    available_version?: string;
    availability_reason?: string;
    installed_version?: string;
    image_offset?: number;
    image_size?: number;
    stall_count?: number;
}

export interface RearmAck {
    requestId?: string;
    applied: boolean;
    reason?: string;
    pending_rearm?: boolean;
}

export interface SystemStatus {
    temperature: number;
    humidity: number;
    pending_rearm?: boolean;
    fs?: { mounted: boolean; formatted: boolean };
    setpoints: {
        temperature: number;
        humidity: number;
    };
    heater: boolean;
    humidifier: boolean;
    rssi?: number;
    device_id?: string;
    heater_power?: number;
    cycle_energy?: number;
    cycle_cost?: number;
    pid_debug?: {
        p: number;
        i: number;
        d: number;
        output: number;
    };
    pid?: {
        kp: number;
        ki: number;
        kd: number;
    };
    humidity_pid?: {
        kp: number;
        ki: number;
    };
    mode: 'auto' | 'manual';
    errors?: string[];
    uptime: number;
    reset_reason?: string;
    reboot_count?: number;
    // System Info (optional as they are static)
    ip?: string;
    version?: string;
    sensor?: string;
    limits?: {
        tempMax: number;
        tempMin: number;
        heaterTimeout: number;
    };
    active_program?: {
        active: boolean;
        name: string;
        remaining: number;
    };
    autotune?: {
        running: boolean;
        type: 'thermal' | 'humidity' | 'none';
        state: string;
        progress: number;
    };
}

export interface SetpointsRequest {
    temperature: number;
    humidity: number;
}

export interface ToggleRequest {
    state: boolean;
}

export interface ModeRequest {
    mode: 'auto' | 'manual';
}

export interface PIDRequest {
    kp: number;
    ki: number;
    kd: number;
}

export interface ApiResponse {
    success: boolean;
    message: string;
}

export interface WebSocketAuth {
    type: 'auth';
    ok: boolean;
}

export interface WebSocketUpdate {
    type: 'update';
    // The device pushes its whole status object on /ws: the same payload as
    // GET /api/status. Fields beyond the ones below are expected to appear.
    data: SystemStatus;
}

export interface WebSocketPing {
    type: 'ping';
}

export type WebSocketMessage = WebSocketUpdate | WebSocketPing | WebSocketAuth;

export interface LogMessage {
    id: string; // Unique ID (uuid or timestamp+random)
    timestamp: number;
    level: 'info' | 'warn' | 'error' | 'success';
    component: string;
    message: string;
    repeatCount?: number; // For frontend deduplication
}


// Configuration constants
export const CONFIG = {
    TEMPERATURE_MIN: 15,
    TEMPERATURE_MAX: 40,
    HUMIDITY_MIN: 40,
    HUMIDITY_MAX: 90,
    WEBSOCKET_RECONNECT_DELAY: 3000,
    API_TIMEOUT: 5000,
} as const;
