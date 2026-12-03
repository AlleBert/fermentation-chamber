import axios, { AxiosInstance } from 'axios';
import type { SystemStatus, SetpointsRequest, ToggleRequest, ModeRequest, ApiResponse } from '../../../shared/types';

const API_BASE = window.location.origin;

// Shared secret for write endpoints (see firmware/include/secrets.h).
// Kept in localStorage so a phone only has to enter it once per device.
const TOKEN_STORAGE_KEY = 'api_token';

export function getApiToken(): string {
    return localStorage.getItem(TOKEN_STORAGE_KEY) ?? '';
}

export function setApiToken(token: string): void {
    if (token) {
        localStorage.setItem(TOKEN_STORAGE_KEY, token);
    } else {
        localStorage.removeItem(TOKEN_STORAGE_KEY);
    }
}

type UnauthorizedListener = () => void;
const unauthorizedListeners = new Set<UnauthorizedListener>();

/** Notifies subscribers when the device rejects a request for a missing/bad token. */
export function onUnauthorized(listener: UnauthorizedListener): () => void {
    unauthorizedListeners.add(listener);
    return () => {
        unauthorizedListeners.delete(listener);
    };
}

class ApiClient {
    public instance: AxiosInstance;

    constructor() {
        this.instance = axios.create({
            baseURL: API_BASE,
            headers: {
                'Content-Type': 'application/json',
            },
        });

        this.instance.interceptors.request.use((config) => {
            const token = getApiToken();
            if (token) {
                config.headers.set('X-Api-Token', token);
            }
            return config;
        });

        this.instance.interceptors.response.use(
            (response) => {
                // A 200 whose body says success:false is still a rejection.
                // Without this, a caller awaiting the request sees a resolved
                // promise and shows a success toast for a write the device
                // refused.
                const body = response.data as Partial<ApiResponse> | undefined;
                if (body && body.success === false) {
                    return Promise.reject(
                        new Error(body.message || 'Rifiutato dal dispositivo')
                    );
                }
                return response;
            },
            (error) => {
                if (error?.response?.status === 401) {
                    unauthorizedListeners.forEach((listener) => listener());
                }
                // Replace "Request failed with status code 400" with what the
                // controller actually said (e.g. "PID rifiutato: guadagno fuori
                // range (0-100) o autotune attivo").
                const message = error?.response?.data?.message;
                if (typeof message === 'string' && message.length > 0) {
                    error.message = message;
                }
                return Promise.reject(error);
            }
        );
    }

    async getStatus(): Promise<SystemStatus> {
        const response = await this.instance.get<SystemStatus>('/api/status');
        return response.data;
    }

    async setSetpoints(temperature: number, humidity: number): Promise<ApiResponse> {
        const body: SetpointsRequest = { temperature, humidity };
        const response = await this.instance.post<ApiResponse>('/api/setpoints', body);
        return response.data;
    }

    async setHeater(state: boolean): Promise<ApiResponse> {
        const body: ToggleRequest = { state };
        const response = await this.instance.post<ApiResponse>('/api/heater', body);
        return response.data;
    }

    async setHumidifier(state: boolean): Promise<ApiResponse> {
        const body: ToggleRequest = { state };
        const response = await this.instance.post<ApiResponse>('/api/humidifier', body);
        return response.data;
    }

    async rearm(): Promise<ApiResponse> {
        const response = await this.instance.post<ApiResponse>('/api/rearm');
        return response.data;
    }

    async setMode(mode: 'auto' | 'manual'): Promise<ApiResponse> {
        const body: ModeRequest = { mode };
        const response = await this.instance.post<ApiResponse>('/api/mode', body);
        return response.data;
    }

    async setPID(kp: number, ki: number, kd: number): Promise<ApiResponse> {
        // ver is the device's last-write-wins token; without it a REST write
        // would always apply, even against a newer value set over MQTT.
        const body = { kp, ki, kd, ver: Date.now() };
        const response = await this.instance.post<ApiResponse>('/api/pid', body);
        return response.data;
    }

    async setHumidityPID(kp: number, ki: number): Promise<ApiResponse> {
        const body = { kp, ki, ver: Date.now() };
        const response = await this.instance.post<ApiResponse>('/api/pid/humidity', body);
        return response.data;
    }

    /** Restores the firmware's compile-time PID defaults. */
    async resetPID(type: 'thermal' | 'humidity' = 'thermal'): Promise<ApiResponse> {
        const path = type === 'humidity' ? '/api/pid/humidity' : '/api/pid';
        const response = await this.instance.post<ApiResponse>(path, { reset: true });
        return response.data;
    }

    // Autotune
    async startAutotune(type: 'thermal' | 'humidity' = 'thermal'): Promise<ApiResponse> {
        const path = type === 'humidity' ? '/api/autotune/humidity/start' : '/api/autotune/start';
        const response = await this.instance.post<ApiResponse>(path);
        return response.data;
    }

    async abortAutotune(type: 'thermal' | 'humidity' = 'thermal'): Promise<ApiResponse> {
        const path = type === 'humidity' ? '/api/autotune/humidity/abort' : '/api/autotune/abort';
        const response = await this.instance.post<ApiResponse>(path);
        return response.data;
    }

    // Preset Management
    async getPresets(): Promise<any[]> {
        const response = await this.instance.get<any[]>('/api/presets');
        return response.data;
    }

    async createPreset(preset: any): Promise<ApiResponse> {
        const response = await this.instance.post<ApiResponse>('/api/presets', preset);
        return response.data;
    }

    async updatePreset(id: string, preset: any): Promise<ApiResponse> {
        const response = await this.instance.put<ApiResponse>(`/api/presets/${id}`, preset);
        return response.data;
    }

    async deletePreset(id: string): Promise<ApiResponse> {
        const response = await this.instance.delete<ApiResponse>(`/api/presets/${id}`);
        return response.data;
    }

    // Program Execution
    async startProgram(program: { name: string, temperature: number, humidity: number, durationMinutes: number }): Promise<ApiResponse> {
        const response = await this.instance.post<ApiResponse>('/api/program/start', program);
        return response.data;
    }

    async stopProgram(): Promise<ApiResponse> {
        const response = await this.instance.post<ApiResponse>('/api/program/stop');
        return response.data;
    }

    /** Clears a latched emergency shutdown without rebooting the device. */
    async resetSafety(): Promise<ApiResponse> {
        const response = await this.instance.post<ApiResponse>('/api/safety/reset');
        return response.data;
    }

}

export const apiClient = new ApiClient();
