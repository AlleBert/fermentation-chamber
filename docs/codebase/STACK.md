# Technology Stack

> Staging: destinazione finale `docs/codebase/STACK.md`.
> Nota: lo scan automatico riporta "No recognized manifest files found in project root" perché i manifest sono nelle sottocartelle (`webapp/`, `firmware/`), non nella root.

## Core Sections (Required)

### 1) Runtime Summary

| Area | Value | Evidence |
|------|-------|----------|
| Primary language (device) | C++ (Arduino framework) | `firmware/src/*.cpp` (5315 LOC in `firmware/src` + `firmware/include`) |
| Primary language (UI) | TypeScript / React 18 | `webapp/package.json:18-19` |
| Runtime + version (device) | ESP32, PlatformIO `espressif32` + `framework = arduino` | `firmware/platformio.ini:4-7` |
| Runtime + version (UI) | Node.js + Vite 5 | `webapp/package.json:28` |
| Package manager | npm (UI) / PlatformIO `lib_deps` (firmware) | `webapp/package.json`, `firmware/platformio.ini:32-48` |
| Module/build system | Vite (`tsc` + `vite build`), esbuild/rollup under Vite | `webapp/package.json:8` |

### 2) Production Frameworks and Dependencies

| Dependency | Version | Role in system | Evidence |
|------------|---------|----------------|----------|
| ESPAsyncWebServer (mathieucarbou) | 3.6.0 | HTTP + WebSocket server on device | `firmware/platformio.ini:34` |
| AsyncTCP (mathieucarbou) | 3.3.2 | async TCP transport | `firmware/platformio.ini:35` |
| ArduinoJson (bblanchon) | ^6.21.4 | JSON serialization | `firmware/platformio.ini:38` |
| Adafruit SHT4x | ^1.0.4 | temperature/humidity sensor driver | `firmware/platformio.ini:41` |
| Adafruit BusIO | ^1.14.5 | I2C abstraction | `firmware/platformio.ini:42` |
| PubSubClient (knolleary) | 2.8 | MQTT client (remote path) | `firmware/platformio.ini:45` |
| TFT_eSPI (bodmer) | ^2.5.43 | TFT display driver (ILI9488) | `firmware/platformio.ini:48` |
| React / React DOM | ^18.2.0 | UI | `webapp/package.json:18-19` |
| mqtt (MQTT.js) | ^5.14.1 | browser MQTT over WSS | `webapp/package.json:17` |
| axios | ^1.13.2 | REST client | `webapp/package.json:15` |
| recharts | ^2.10.3 | live charts | `webapp/package.json:20` |
| lucide-react | ^0.561.0 | icons | `webapp/package.json:16` |

Runtime present but not declared as a dependency: **Update** (Arduino core) — no longer used after the OTA removal; `ArduinoOTA` is gone.

### 3) Development Toolchain

| Tool | Purpose | Evidence |
|------|---------|----------|
| PlatformIO | firmware build/upload | `firmware/platformio.ini` |
| TypeScript 5.3 (`tsc`) | type check (only gate) | `webapp/package.json:8,27` |
| Vite 5 | UI build/dev server | `webapp/package.json:28` |
| vite-plugin-compression | precompressed assets for LittleFS | `webapp/package.json:29` |
| Wokwi CLI | device simulation | `firmware/wokwi.toml`, `tools/verify-wokwi.sh` |
| tsc | LINT/FORMAT (no ESLint/Prettier config present) | `webapp/package.json:22-30` |

### 4) Key Commands

```bash
# webapp (run in webapp/)
npm ci
npm run build          # tsc && vite build  (fails on unused locals/params)
npm run deploy         # build + copy into firmware/data
npm run dev            # :3000, proxies /api + /ws to VITE_API_TARGET
npm run dev:sim        # :3000 -> http://localhost:8180 (Wokwi gateway)

# firmware (run in firmware/)
pio run
pio run -e esp32dev -t upload
pio run -e esp32dev -t uploadfs
pio device monitor

# verification
bash tools/verify-wokwi.sh          # asserts merged layout, chip wasm, lint, boot log
```

### 5) Environment and Config

- Config sources: `firmware/include/Config.h` (pins, tuning, credentials), `firmware/partitions_ota.csv`, `webapp/vite.config.ts`, `firmware/wokwi.toml`.
- Required env vars: `VITE_API_TARGET` (dev proxy target), `WOKWI_CLI_TOKEN` (simulation) — **[TODO]** no `.env.example`/`.env.template` exists in the repo.
- Deployment/runtime constraints: UI served from LittleFS by the device in production; UI can also be hosted externally (Vercel, per user) which changes transport constraints (CORS, mixed content).

### 6) Evidence

- `firmware/platformio.ini`
- `webapp/package.json`
- `firmware/include/Config.h`
- `firmware/partitions_ota.csv`
- scan output: `/tmp/opencode/codebase-scan.txt` ("STACK DETECTION", "CODE METRICS")

## Extended Sections (Optional)

- Microcontroller: classic ESP32 (`board = esp32dev`), 4 MB flash, OTA partition scheme in `firmware/partitions_ota.csv`.
- **[ASK USER]** Is a specific ESP32 module/board revision (WROOM-32 vs others) and flash size the target for production? Not derivable from the repo.
