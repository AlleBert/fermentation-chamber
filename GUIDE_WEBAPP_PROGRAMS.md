# WebApp Fermentation Programs Guide

This document explains the functionality and implementation of the Fermentation Programs feature in the React web application.

## Overview
Fermentation Programs (Presets) allow users to save, load, and execute complex fermentation schedules. Each program consists of a target temperature, target humidity, and a suggested duration.

## UI Components

### 1. `ProgramList.tsx`
Displays existing presets in a card-based grid or list.
- **Actions**: Select for execution, Edit, Delete.

### 2. `ProgramModal.tsx`
The form used for creating or updating a program.
- **Fields**: Name, Temperature, Humidity, Duration (Minutes).
- **Validation**: Uses safety limits defined in the system constants.

### 3. `DashboardIntegration`
When a program is active:
- The dashboard shows the remaining time (if implemented).
- The "Stop" button cancellations the current program.

## API Integration

The frontend communicates with the ESP32 firmware via several endpoints:

- `GET /api/presets`: Fetches the list of saved programs from `presets.json` on LittleFS.
- `POST /api/presets`: Creates a new program or updates an existing one.
- `POST /api/presets/delete`: Removes a program by ID.

## State Management

- **Local State**: The webapp uses React hooks (`useState`, `useEffect`) to manage the list of presets and the currently active program.
- **Persistent Storage**: All presets are saved on the ESP32's `LittleFS` partition. This ensures that presets are available across different devices and browser restarts.

## Implementation Details for LLM
If you are modifying the webapp:
1. **Dynamic Scaling**: The dashboard should be able to scale based on the number of programs.
2. **Real-time Sync**: Use WebSockets provided by the `useWebSocket` hook to reflect changes made by other users in real-time.
3. **Safety**: Always ensure the temperature and humidity inputs are within the `TEMP_MIN/MAX` and `HUMIDITY_MIN/MAX` boundaries provided by the system.
