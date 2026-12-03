# Codebase Concerns

> Staging: destinazione finale `docs/codebase/CONCERNS.md`.

## Core Sections (Required)

### 1) Top Risks (Prioritized)

| Severity | Concern | Evidence | Impact | Suggested action |
|----------|---------|----------|--------|------------------|
| ~~high~~ resolved | ~~Device HTTP API + `/api/ota` completely unauthenticated~~ — writes require `X-Api-Token`, an empty token rejects every write, and a build without a token fails; the `/api/ota` route and `ArduinoOTA` are deleted (USB-only until the signed updater lands) | `firmware/src/WebSrv.cpp`, `docs/DEPLOYMENT.md` | — | — |
| high | Real WiFi and MQTT credentials committed to git | `firmware/include/Config.h:12-47` | credentials already in history/PRs → must be treated as compromised | rotate + move to gitignored `secrets.h` (plan S1) |
| high | Safety below `TEMP_SAFETY_MIN` (10 °C) blocks heating | `firmware/src/SafetyManager.cpp:68-73`, `Config.h:118` | a cold chamber can never heat up; core use case fails | warn instead of block; split error counters (plan F2) |
| high | Watchdog cannot fire | `firmware/src/main.cpp:120` feeds it unconditionally; `SafetyManager.cpp:173-175` | no protection against a hung loop; false security claim in README | real `esp_task_wdt` (plan F1) |
| med | WS frame shape mismatch → no push channel in the UI | `firmware/src/WebSrv.cpp:307-309` vs `shared/api-contract.json:122-159`; `webapp/src/api/websocket.ts:33-34`; `useWebSocket` commented (`App.tsx:10,34`) | UI is not real-time; contract drift | fix the firmware frame (plan T1) |
| med | MQTT gate hides the whole dashboard | `webapp/src/App.tsx:152`; writes only via MQTT (`Dashboard.tsx:119`) | without cloud config the app is unusable, even in LAN | mode by origin, not by `isConfigured` (plan T3) |
| med | Broker credentials live in the browser | `webapp/src/components/ConnectionSettings.tsx:7-19`, `MqttContext.tsx:100` (`localStorage`) | XSS or shared browser exposes broker access to device topics | server-side gateway or per-device ACL (plan S4) |
| med | Initial `currentTemperature = 0.0f` treated as a real reading | `firmware/src/main.cpp:31`, `SafetyManager.cpp:68-73` | 12 spurious warnings + heating blocked for the first sensor interval (~5 s) | sentinel value (plan F3) |
| med | Tracked build artifacts (`firmware/.pio/`, `firmware/data/`) | scan "CODE METRICS": 2036 files / 767 571 LOC, mostly under `.pio/libdeps` | huge diffs, review noise, accidental commits | untrack + keep gitignored (plan I1) |
| low | Documentation drifts from code | `platformio.ini:2` (LVGL), `docs/HARDWARE.md` (pins 25/26), README (websocket, watchdog) | wrong expectations, wasted debugging | align docs (plan I4) |
| low | `upload_port = COM3` | `firmware/platformio.ini:62` | flash fails on Linux/WSL | document/override |
| low | No CI | scan "CI/CD PIPELINES" → none detected | regressions reach `main` | add GitHub Actions (plan I2) |

### 2) Technical Debt

| Debt item | Why it exists | Where | Risk if ignored | Suggested fix |
|-----------|---------------|-------|-----------------|---------------|
| Three hand-synced contract copies + a 4th consumer | no codegen in the workflow | `shared/*`, `webapp/src/api/client.ts` | silent drift (already happened for WS) | single source + codegen or drift test (plan T5) |
| Single shared `errorCount` for unrelated error classes | convenience in `SafetyManager` | `firmware/src/SafetyManager.cpp:57-93` | benign warnings inflate the counter and can force a shutdown when the sensor later hiccups | per-class counters (plan F2) |
| `resetEmergency()` unreachable | no API/UI path | `SafetyManager.cpp:105-110`; no caller elsewhere | an emergency trip needs a power cycle | expose reset (plan F4) |
| `WebSrv copy.cpp.backup` present | legacy | `firmware/src/` | confusion; not compiled | delete (plan I4) |
| No formatter/linter config | never introduced | repo root, `webapp/` | inconsistent style | clang-format + ESLint (optional) |

### 3) Security Concerns

| Risk | OWASP category | Evidence | Current mitigation | Gap |
|------|----------------|----------|--------------------|-----|
| Unauthenticated control endpoints on a device driving mains | A01 Broken Access Control | `firmware/src/WebSrv.cpp:200-236` | `X-Api-Token` on writes, constant-time compare, per-IP 429 lockout; a missing token fails the build | none for the HTTP path |
| Unauthenticated OTA firmware replacement | A08 Software/Data Integrity Failures | **resolved**: `ArduinoOTA` and `POST /api/ota` deleted | USB-only until the signed device-pull updater lands | signed manifest + A/B slots (plan M5) |
| Secrets in version control | A02 Cryptographic Failures / A05 Misconfiguration | `firmware/include/Config.h:12-47` | none | rotate + externalize |
| Broker credentials in the browser | A01/A07 | `ConnectionSettings.tsx:7-19`, `MqttContext.tsx:100` | TLS to broker | move to server-side gateway / ACL |
| No CORS policy decision (external hosting) | A05 | no CORS headers in `WebSrv.cpp` | implicit (no CORS = no cross-origin) | decide explicitly; today default-deny is safe |
| No secrets-management doc | A05 | `docs/DEPLOYMENT.md` | none | document rotation/provisioning (plan I5) |

### 4) Performance and Scaling Concerns

| Concern | Evidence | Current symptom | Scaling risk | Suggested improvement |
|---------|----------|-----------------|--------------|-----------------------|
| MQTT publish on every loop with 5 s interval | `firmware/src/main.cpp:190-192`, `Config.h:49` | steady TLS traffic | fine for one device; broker cost/quota if duplicated | keep interval; document |
| WS broadcast every 1 s to ≤4 clients | `firmware/src/WebSrv.cpp:294-298`, `Config.h:136` | measured ~1.2 s cadence | fine | none |
| Sensor read limited to 5 s | `Config.h:127`, `firmware/src/HardwareManager.cpp:103-108` | UI may look stale vs 1 s WS | slow response to setpoint changes | consider faster read if the SHT40 supports it |
| All work in one cooperative loop with `delay(10)` | `firmware/src/main.cpp:194` | no preemption/fairness issues observed | a blocking operation stalls everything | keep operations bounded |

### 5) Fragile/High-Churn Areas

| Area | Why fragile | Churn signal | Safe change strategy |
|------|-------------|-------------|----------------------|
| `firmware/merge_firmware.py` + `tools/verify-wokwi.sh` + `partitions_ota.csv` | FS offset `0x310000` must match in three places | top churn: `merge_firmware.py` (4), `verify-wokwi.sh` (2), `platformio.ini` (2) | change together, re-run `verify-wokwi.sh` |
| `firmware/chips/*.chip.c` + `.wasm` | wasm basename must match `.chip.json`; must recompile | `ili9488.chip.c` (3), `sht4x.chip.c` (2) | recompile after every edit |
| `firmware/src/SafetyManager.cpp` / `ControlLogic.cpp` | 230 V actuator path | low churn but high blast radius | human diff review (AGENTS.md) |
| `shared/*` contract | 3 copies + consumer | `shared/` edits changed with API work | update all copies in one commit |

### 6) `[ASK USER]` Questions

1. [ASK USER] Which local anti-goals are absolute (no actuator ON without an explicit command, no unauthenticated OTA, no command from outside the LAN)? — user answered: all of them.
2. [ASK USER] Should the device send CORS headers so the Vercel-hosted page can command it on the LAN, or is the default-deny + "open the UI served by the device" acceptable?
3. [ASK USER] Remote command authority: Vercel serverless gateway (recommended) or per-device broker credentials with a restricted ACL?
4. [ASK USER] What is the HiveMQ ACL for the browser credentials — can they publish to command topics?
5. [ASK USER] Are the exposed credentials already considered compromised (public GitHub repo), and must rotation happen first?
6. [ASK USER] Which real hardware is available and when, to build the Target/Bench test tiers?
7. [ASK USER] Should a formatter/linter be introduced, or is `tsc`-only intended?

### 7) Evidence

- scan: "CODE METRICS", "CI/CD PIPELINES", "SECURITY & COMPLIANCE", "HIGH-CHURN FILES", "PERFORMANCE & TESTING" (`/tmp/opencode/codebase-scan.txt`)
- `firmware/include/Config.h`, `firmware/src/SafetyManager.cpp`, `firmware/src/WebSrv.cpp`, `firmware/src/main.cpp`, `firmware/src/NetworkManager.cpp`
- `webapp/src/App.tsx`, `webapp/src/components/Dashboard.tsx`, `webapp/src/components/ConnectionSettings.tsx`, `webapp/src/context/MqttContext.tsx`, `webapp/src/api/websocket.ts`
- `shared/api-contract.json`, `shared/types.ts`
- `git log`, `AGENTS.md`

## OTA slot budget — measured 2026-12-03

| Build | Image | `ota_0` (0x180000 = 1 572 864 B) | Headroom |
|---|---|---|---|
| `debug` (`env:esp32dev` before Task 12) | 1 328 337 B | 84.5 % | 244 527 B |
| **`release` (current)** | **1 223 893 B** | **77.8 %** | **348 971 B** |

The A/B scheme in `firmware/partitions_ota.csv` is unchanged: the release image
stays under the 1 400 000-byte threshold that would force a
`partitions_app2m.csv` repartition (which is a USB-only bootstrap step and would
rescue the whole chip). RAM is at 16.0 % of the 327 680-byte app heap.

Two consequences worth knowing: switching to `release` is what bought the
headroom, and it did **not** remove the serial logs — `DEBUG_PRINT*` is gated by
`ENABLE_DEBUG_LOGS` in `Config.h`, not by `build_type`. And the budget is per
image: Task 22's downloader plus its verification buffer must fit in the same
348 KB, so a heap-allocated SHA-256/streaming design is required, not a
full-image buffer.
