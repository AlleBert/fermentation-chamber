import axios, { AxiosInstance } from 'axios';
import type { SystemStatus, SetpointsRequest, ToggleRequest, ModeRequest, ApiResponse } from '../../../shared/types';

const API_BASE = window.location.origin;

class ApiClient {
    public instance: AxiosInstance;

    constructor() {
        this.instance = axios.create({
            baseURL: API_BASE,
            headers: {
                'Content-Type': 'application/json',
            },
        });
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

    async setMode(mode: 'auto' | 'manual'): Promise<ApiResponse> {
        const body: ModeRequest = { mode };
        const response = await this.instance.post<ApiResponse>('/api/mode', body);
        return response.data;
    }

    async setPID(kp: number, ki: number, kd: number): Promise<ApiResponse> {
        const body = { kp, ki, kd };
        const response = await this.instance.post<ApiResponse>('/api/pid', body);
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

    // Autotune
    async abortAutotune(): Promise<ApiResponse> {
        const response = await this.instance.post<ApiResponse>('/api/autotune/abort');
        return response.data;
    }

    async abortHumidityAutotune(): Promise<ApiResponse> {
        const response = await this.instance.post<ApiResponse>('/api/autotune/humidity/abort');
        return response.data;
    }
}

export const apiClient = new ApiClient();
