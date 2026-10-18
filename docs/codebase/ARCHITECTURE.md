# Architecture

> Staging: destinazione finale `docs/codebase/ARCHITECTURE.md`.

## Core Sections (Required)

### 1) System Context

```
Browser (TFT is on-device; browser UI served either by the ESP32 or hosted externally)
   │  HTTP (REST) + WebSocket           ← local transport
   │  MQTT over WSS :8884               ← remote transport (HiveMQ Cloud)
   ▼
ESP32 firmware (Arduino)  ── GPIO ──► SSR (230 V heater), MOSFET (humidifier)
   │                                   I2C ──► SHT40 (0x44)
   │                                   SPI ──► ILI9488 TFT (on device)
   └── MQTT over TLS :8883 ──► HiveMQ Cloud ──► remote browser
```

Evidence: `firmware/src/main.cpp:20-28`, `firmware/src/WebSrv.cpp`, `firmware/src/MqttManager.cpp`, `firmware/include/Config.h:34-49`.

### 2) Layers and Responsibilities

| Layer | Module | Responsibility | Depends on |
|---|---|---|---|
| Hardware I/O | `HardwareManager.cpp` | I2C sensor read (rate-limited), actuator pin state | `Config.h` pins |
| Control | `ControlLogic.cpp`, `HumidityControl.cpp`, `PIDAutotune.cpp` | PID / ON-OFF, mode auto/manual, autotune | Hardware, Safety |
| Safety | `SafetyManager.cpp` | temp limits, heater/humidifier runtime, watchdog, emergency latch | `Config.h` limits |
| Network | `NetworkManager.cpp` | WiFi connection, ArduinoOTA | Config |
| Web | `WebSrv.cpp` | HTTP routes, WS broadcast, firmware upload | APIHandler |
| API | `APIHandler.cpp` | REST handlers + JSON serialization | Hardware, Control, Safety |
| Remote | `MqttManager.cpp` | publish status/logs, subscribe commands | APIHandler, Control |
| Display | `DisplayManager.cpp`, `BootView.cpp` | on-device TFT UI | Hardware, Control |

### 3) Data Flow (single loop, cooperative)

`main.cpp:loop()` order:
1. `safety.feedWatchdog()`
2. `network.handleOTA()`
3. `hardware.update()` → `hardware.readSensor(currentTemperature, currentHumidity)` (rate-limited by `SENSOR_READ_INTERVAL`, 5 s)
4. if operational and sensor healthy: `safety.checkSafety(...)` → `autotune.update(...)` → `control.update(...)` → `hardware.setHeater/setHumidifier`; else actuators forced OFF
5. `webServer.update()` (WS broadcast every `WS_BROADCAST_INTERVAL`, 1 s)
6. `display.setData(...)` + `display.update()`
7. `mqtt.update()` + `mqtt.publishStatus(...)` (every `MQTT_STATUS_INTERVAL`, 5 s)
8. `delay(10)`

Write path (REST): handler → mutates Control/Hardware → `api.onSyncRequired()` callback (`main.cpp:95-105`) → MQTT publish + `webServer.broadcastUpdate()`.

Evidence: `firmware/src/main.cpp:118-195`, `firmware/include/Config.h:127-129`.

### 4) Patterns and Conventions

- **Single-device firmware with global component instances** (`main.cpp:20-28`), injected by pointer into `APIHandler`/`MqttManager`.
- **Callback-based sync**: one `onSyncRequired` lambda fans out to MQTT + WS.
- **Cooperative loop, no RTOS tasks**: nothing preempts; all work is serialized in `loop()`.
- **UI served from the device filesystem**: `boot.js` + manifest-based bundle loading, single bundle (no `manualChunks`) to minimize ESP32 requests.
- **Contract duplication**: three hand-synced copies in `shared/` + a fourth consumer in `webapp/src/api/client.ts`; no codegen.
- **Two transports, one is gated**: MQTT is the only path the UI activates today; REST/WS exists on the device unusable from the UI.

### 5) Intent vs Reality (verified divergences)

| Documented intent | Actual code |
|---|---|
| README: "WebSocket-based live updates" | `useWebSocket` commented out (`webapp/src/App.tsx:10,34`); firmware WS frame shape mismatches the contract (`firmware/src/WebSrv.cpp:307-309` vs `shared/api-contract.json:122-159`) |
| README: "watchdog timer" safety feature | `feedWatchdog()` called unconditionally per loop (`firmware/src/main.cpp:120`) → `isWatchdogExpired()` (`SafetyManager.cpp:173-175`) can never fire; no `esp_task_wdt` |
| `platformio.ini:2`: "LVGL 9.x" | no LVGL dependency; display uses TFT_eSPI (`platformio.ini:48`) |
| `docs/HARDWARE.md`, `docs/ARCHITECTURE.md`: SSR 25 / MOSFET 26 | `Config.h:59-60`: SSR **26** / MOSFET **25** |
| README: "control from any device on your network" | UI requires an MQTT login before rendering (`webapp/src/App.tsx:152`) |

### 6) Evidence

- `firmware/src/main.cpp`, `firmware/src/SafetyManager.cpp`, `firmware/src/WebSrv.cpp`
- `webapp/src/App.tsx`, `webapp/src/context/MqttContext.tsx`, `shared/api-contract.json`
- `docs/ARCHITECTURE.md` (intent), `README.md` (intent)
