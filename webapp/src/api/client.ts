// API Client for Fermentation Chamber
// Handles all REST API communication with ESP32

import type { SystemStatus, SetpointsRequest, ToggleRequest, ModeRequest, ApiResponse } from '../../../shared/types';

const API_BASE = window.location.origin;

class ApiClient {
    private async fetchJson<T>(endpoint: string, options?: RequestInit): Promise<T> {
        const response = await fetch(`${API_BASE}${endpoint}`, {
            ...options,
            headers: {
                'Content-Type': 'application/json',
                ...options?.headers,
            },
        });

        if (!response.ok) {
            throw new Error(`API Error: ${response.statusText}`);
        }

        return response.json();
    }

    async getStatus(): Promise<SystemStatus> {
        return this.fetchJson<SystemStatus>('/api/status');
    }

    async setSetpoints(temperature: number, humidity: number): Promise<ApiResponse> {
        const body: SetpointsRequest = { temperature, humidity };
        return this.fetchJson<ApiResponse>('/api/setpoints', {
            method: 'POST',
            body: JSON.stringify(body),
        });
    }

    async setHeater(state: boolean): Promise<ApiResponse> {
        const body: ToggleRequest = { state };
        return this.fetchJson<ApiResponse>('/api/heater', {
            method: 'POST',
            body: JSON.stringify(body),
        });
    }

    async setHumidifier(state: boolean): Promise<ApiResponse> {
        const body: ToggleRequest = { state };
        return this.fetchJson<ApiResponse>('/api/humidifier', {
            method: 'POST',
            body: JSON.stringify(body),
        });
    }

    async setMode(mode: 'auto' | 'manual'): Promise<ApiResponse> {
        const body: ModeRequest = { mode };
        return this.fetchJson<ApiResponse>('/api/mode', {
            method: 'POST',
            body: JSON.stringify(body),
        });
    }

    async setPID(kp: number, ki: number, kd: number): Promise<ApiResponse> {
        const body = { kp, ki, kd };
        return this.fetchJson<ApiResponse>('/api/pid', {
            method: 'POST',
            body: JSON.stringify(body),
        });
    }
}

export const apiClient = new ApiClient();
