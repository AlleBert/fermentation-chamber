# PID Autotuning Implementation Guide

This document describes how PID Autotuning is implemented in the Fermentation Chamber project. It is intended for an LLM to understand the architecture and logic flow.

## Overview
The autotuning system follows a **Step Response (Open Loop)** methodology. It applies a fixed heater power, observes the temperature rise over time, and fits the data to a First Order Plus Dead Time (FOPDT) model.

## Key Components

### 1. `PIDAutotune.h` / `PIDAutotune.cpp`
This is the core state machine that manages the tuning process. It has several states:
- `AT_IDLE`: System is waiting.
- `AT_STABILIZING`: Waiting for the temperature to become stable at ambient.
- `AT_STEP`: Applying 100% heat until a significant temperature rise (`AUTOTUNE_STEP_DELTA`) is achieved.
- `AT_OBSERVING`: Heat is turned off, and we observe the peak and decay to find the model parameters.
- `AT_CALCULATING`: Model parameters (Gain, Time Constant, Dead Time) are translated into Kp, Ki, Kd using Ziegler-Nichols or similar rules.
- `AT_VALIDATING`: Testing the new parameters with a setpoint.

### 2. `ControlLogic.h` / `ControlLogic.cpp`
The control logic class exposes methods for the Autotuner to take control:
- `setAutotuneOverride(bool enable, bool heaterState)`: Allows the autotuner to force the heater ON or OFF, bypassing the standard PID loop.

### 3. `APIHandler.cpp`
Exposes the autotune functionality to the Web Interface via REST:
- `GET /api/autotune/status`: Returns current state, progress, and running status.
- `POST /api/autotune/start`: Initiates the procedure.
- `POST /api/autotune/stop`: Aborts the procedure.

## Implementation Details for LLM
If you are tasked with modifying or extending the autotuner:
1. **Safety First**: Always check `safety.isEmergencyShutdown()` and ensure the autotuner respects safety limits defined in `Config.h`.
2. **State Machine**: Modifications should be made within the `PIDAutotune::update()` method.
3. **Data Logging**: The autotuner logs to `/autotune_log.csv` on the LittleFS partition. Ensure the file is handled correctly using the `LittleFS` library.
4. **Integration**: The `main.cpp` loop calls `autotune.update(currentTemperature)` and then checks `autotune.getHeaterOverride()`. This is how the autotuner communicates with the hardware.

## Modellng Rules (Heuristics)
The system currently uses a simplified calculation for heating systems:
- **Gain (K)**: Total Temp Rise / Change in Input.
- **Time Constant ($\tau$)**: Time to reach 63% of final rise.
- **Dead Time ($L$)**: Delay before temperature starts to rise.
- **Kp**: $(1.2 * \tau) / (K * L)$
- **Ki**: $0.6 * Kp / L$
- **Kd**: $0.5 * Kp * L$
