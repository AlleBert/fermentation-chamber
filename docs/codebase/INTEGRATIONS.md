# Integrations

> Staging: destinazione finale `docs/codebase/INTEGRATIONS.md`.

## Core Sections (Required)

### 1) External Services

| Service | Purpose | Auth | Evidence |
|---|---|---|---|
| HiveMQ Cloud | MQTT broker for remote telemetry + commands | username/password (TLS) | `firmware/include/Config.h:36-47`, `webapp/src/context/MqttContext.tsx:90-91` |
| NTP (`pool.ntp.org`) | device clock | none | `firmware/include/Config.h:28-29` |
| WiFi AP (`DOMOTICA`) | device network (LAN only) | WPA PSK | `firmware/include/Config.h:12-17` |
| Vercel (user-provided) | hosts the webapp UI (HTTPS) | N/A | user statement; not in repo |

### 2) Databases / Persistence

| Store | Used for | Evidence |
|---|---|---|
| LittleFS (on-device flash) | UI assets, `autotune_log.csv`, saved presets | `firmware/src/main.cpp:43`, `Config.h:112` |
| `localStorage` (browser) | `mqtt_config` (broker + credentials), `systemStatus`, `last_device_id`, `debug_enabled` | `webapp/src/context/MqttContext.tsx:43,100,194`, `webapp/src/App.tsx:29,121,147`, `webapp/src/utils/logger.ts:11` |
| NVS | WiFi/other blob storage (implicit via Arduino core) | boot log `nvs_open failed: NOT_FOUND` |

No relational/cloud database.

### 3) Data Contracts (the three hand-synced copies)

| Artifact | Consumer | Evidence |
|---|---|---|
| `shared/types.ts` | webapp | imported in `webapp/src/**` |
| `shared/types.h` | firmware | included by `firmware/**` |
| `shared/api-contract.json` | documentation / humans | `shared/api-contract.json:122-159` |
| `webapp/src/api/client.ts` | 4th, implicit consumer of the same shape | `webapp/src/api/client.ts` |

**There is no codegen and no drift test.** Editing one copy requires editing all.

### 4) HTTP / WebSocket API Surface (device)

- Read: `/api/status`, `/api/...` GET endpoints (see `docs/API.md`).
- Write: setpoints, mode, presets (`PUT /api/presets/*`, `DELETE /api/presets/*`), actions (`POST /api/autotune/*`, `/api/program/stop`). Evidence: `firmware/src/WebSrv.cpp:200-236`.
- Firmware update: **none over the network.** The browser-pushed `POST /api/ota`
  upload and `ArduinoOTA` (UDP 8266) were removed; the only flash path is USB
  (`pio run -e esp32dev -t upload`). A signed device-pull updater is planned.
  An unknown `/api/...` URI now answers `404` in JSON instead of hanging.
- WebSocket: `/ws`, broadcast every 1 s. Evidence: `firmware/src/WebSrv.cpp:292-298`.
- **Authentication: `X-Api-Token` on all write endpoints.** An `esp32dev` build now refuses to
  compile without a >=32-character `API_TOKEN`, an empty token rejects every write at runtime
  (fail closed), the comparison is constant-time, and a per-IP lockout answers 429 after 10
  consecutive failures. No network firmware-update endpoint exists.

### 5) MQTT Topics

- Subscribed (commands): `firmware/src/MqttManager.cpp:145-155`.
- Published (telemetry, logs, PID params, presets): `firmware/src/MqttManager.cpp:353-529`.
- Device id: `chamber-001` (`Config.h:48`); topics namespaced under `fermentation/`.
- Transport to device: TLS :8883. Browser: WSS :8884 `/mqtt` (forced). Evidence: `Config.h:40`, `MqttContext.tsx:90-91`.

### 6) Auth / Security Posture (current)

| Aspect | Current state | Evidence |
|---|---|---|
| Device HTTP API | `X-Api-Token` required on writes; empty token rejects every write; 10 fails per IP = 429 | `firmware/src/WebSrv.cpp`, `AuthLockout.h` |
| Device OTA | removed (USB-only until the signed device-pull updater lands) | `docs/DEPLOYMENT.md` OTA section |
| Device secrets | git-ignored `secrets.h`, generated from `.env` | `tools/gen-secrets.js` |
| Browser broker credentials | typed by the user, stored in `localStorage` | `ConnectionSettings.tsx:7-19`, `MqttContext.tsx:100` |
| Broker hostname | hardcoded in the UI | `ConnectionSettings.tsx:7` |

### 7) Evidence

- `firmware/include/Config.h`, `firmware/src/MqttManager.cpp`, `firmware/src/WebSrv.cpp`
- `webapp/src/context/MqttContext.tsx`, `webapp/src/components/ConnectionSettings.tsx`
- `shared/api-contract.json`
- grep for auth (`firmware/src`, `firmware/include`) — `X-Api-Token` on write routes (`isAuthorized`), constant-time `tokenMatches`, `AuthLockout`

## Extended Sections (Optional)

- **[ASK USER]** What is the HiveMQ ACL for the credentials used by the browser? Can they publish to the command topics?
- **[TODO]** Whether the device's MQTT TLS client validates the broker certificate (`MqttManager.cpp`) — not yet verified.
