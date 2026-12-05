# Conventions

> Staging: destinazione finale `docs/codebase/CONVENTIONS.md`.

## Core Sections (Required)

### 1) Naming

| Element | Convention | Evidence |
|---|---|---|
| C++ classes | PascalCase (`HardwareManager`, `SafetyManager`) | `firmware/include/*.h` |
| C++ methods | camelCase (`readSensor`, `checkSafety`) | `firmware/src/main.cpp:99,134` |
| C++ member vars | camelCase, no prefix (`lastWatchdogFeed`, `emergencyState`) | `firmware/src/SafetyManager.cpp:6-9` |
| C++ constants/macros | UPPER_SNAKE (`TEMP_SAFETY_MIN`, `PIN_SSR_HEATER`) | `firmware/include/Config.h` |
| React components | PascalCase file + component (`Dashboard.tsx`) | `webapp/src/components/` |
| TS files (non-component) | camelCase (`websocket.ts`, `client.ts`) | `webapp/src/api/` |
| Commits | Conventional Commits, scoped (`fix(firmware):`, `wokwi:`, `build:`, `docs:`) | `git log`, `AGENTS.md` |

### 2) Formatting

- **No formatter or linter config exists** (no `.clang-format`, `.editorconfig`, `.prettierrc`, no ESLint in `webapp/package.json`). Evidence: repo root listing; `webapp/package.json:22-30`.
- Observed C++ style: clang-format-ish 2-space indent (Google-like), 80-col wrapping. Not enforced by tooling.
- TypeScript: `strict: true`, `noUnusedLocals`, `noUnusedParameters`, `noFallthroughCasesInSwitch` — `tsc` fails the build on violations. Evidence: `webapp/tsconfig.json`.
- Build gate is **`tsc` only**: `webapp/package.json:8` (`tsc && vite build`).

### 3) Imports and Module Boundaries

- Firmware headers in `firmware/include/`, implementations in `firmware/src/`; include by name (`#include "Config.h"`). Evidence: `firmware/src/main.cpp:4-16`.
- Webapp imports shared types by **relative path**, no path alias: `../../shared/types`. Evidence: `webapp/src/context/MqttContext.tsx:4`.
- External libs `<AngleBrackets>` for system/Arduino, `"Quotes"` for project headers. Evidence: `firmware/src/main.cpp`.
- Production UI bootstrapping is **not** bundled: `webapp/public/boot.js` is copied verbatim. Evidence: `tools/build-and-deploy.js`, `AGENTS.md`.

### 4) Error Handling

- Firmware: `DEBUG_PRINT*` macros gated by `ENABLE_DEBUG_LOGS` (`Config.h:143,146-154`); **raw `Serial.print` is discouraged** by repo convention. Evidence: `AGENTS.md`, `Config.h`.
- Init failures log a warning and continue (fail-soft): `"WARNING: Hardware initialization failed! (Continuing anyway)"` — `firmware/src/main.cpp:57-58`; LittleFS/WebServer failures likewise (`main.cpp:43-47,79-82`).
- Safety errors accumulate in a single shared `errorCount` and latch via `emergencyShutdown()`. Evidence: `firmware/src/SafetyManager.cpp:57-101`.
- API responses use a uniform `{success, message}` helper. Evidence: `firmware/src/WebSrv.cpp:273-279`.
- UI: `logger` util with `debug_enabled` localStorage flag (disabled by default). Evidence: `webapp/src/utils/logger.ts:10-16`.

### 5) Domain and API Conventions

- HTTP: REST under `/api/...`, JSON bodies; write actions are `HTTP_POST`/`HTTP_PUT`/`HTTP_DELETE`. Evidence: `firmware/src/WebSrv.cpp:200-270`.
- Topic naming for MQTT: `fermentation/<device_id>/...` with `DEVICE_ID = "chamber-001"`. Evidence: `firmware/include/Config.h:48`, `firmware/src/MqttManager.cpp:145-155`.
- Mode representation crosses the wire as the string `"auto"|"manual"`. Evidence: `firmware/src/main.cpp:102,186`.
- Units are encoded in names (`temperature` °C, `humidity` %). Evidence: `shared/api-contract.json`.

### 6) Evidence

- `AGENTS.md` (Commands, Gotchas and conventions)
- `firmware/include/Config.h`, `firmware/src/main.cpp`, `firmware/src/WebSrv.cpp`
- `webapp/tsconfig.json`, `webapp/package.json`, `webapp/src/utils/logger.ts`
- `git log` (commit message convention)

## Extended Sections (Optional)

- **[ASK USER]** Should a formatter/linter (clang-format + ESLint/Prettier) be introduced, or is `tsc`-only intended?
