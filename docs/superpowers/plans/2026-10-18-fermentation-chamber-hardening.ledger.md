# Hardening execution ledger — 2026-10-18

Plan: [`2026-10-18-fermentation-chamber-hardening.md`](./2026-10-18-fermentation-chamber-hardening.md)

Worktree: `/home/alle/.local/share/opencode/worktree/6fa75f/sync-functional-test`
Base commit: `d2c5be8` (main)

Commits:

| Commit | Scope |
|---|---|
| `a11d7e5` | `chore:` stop tracking `firmware/.pio/` and `firmware/data/` |
| `848f2a7` | `feat(firmware):` token-protected writes/OTA, task watchdog, sensor-health fix, WS frame, safety reset |
| `c91948e` | `feat(webapp):` transport by origin, commands over REST locally, contract + CI + docs |
| `0e99616` | `docs:` test tiers, setpoint vs safety limits, this ledger |
| `534df90` | `feat(firmware):` `ENABLE_TASK_WATCHDOG` escape hatch |

## Status per task

### P0 — Security

| ID | Status | Evidence / notes |
|---|---|---|
| S1 | **Code done, rotation pending user** | Credentials live in git-ignored `.env` (root); `tools/gen-secrets.js` (wired as `npm run secrets` and as step 1 of `npm run deploy`) generates the git-ignored `firmware/include/secrets.h`. `.env.example` is the tracked template; `Config.h` includes the header via `__has_include` and keeps `REPLACE_ME` placeholders for CI. `.env` holds the current (compromised) values so the build keeps working until rotation. The actual WiFi + HiveMQ rotation needs the router and the HiveMQ console — steps in `docs/DEPLOYMENT.md`. |
| S2 | **Done** | `WebServerManager::requireWriteAuth` guards the data-endpoint table, the action-endpoint table, preset PUT/DELETE and `POST /api/ota`. Unauthenticated OTA uploads are refused before `Update.begin()`. Boot logs whether protection is on. Runtime 401 not yet exercised on hardware (Tier 2 checklist). |
| S3 | **Done** | No CORS headers anywhere; documented in `docs/API.md`, `docs/DEPLOYMENT.md` and `shared/api-contract.json`. |
| S4 | **Superseded — different design chosen** | No Vercel gateway. The user has 1–2 users and no always-on infrastructure, so a serverless gateway would add a moving part for little gain. Instead: the cloud UI authenticates to the broker directly and the blast radius is bounded by a **per-device broker ACL** (documented in `docs/DEPLOYMENT.md`). Trade-off: the browser still holds broker credentials; with an ACL scoped to `chamber/chamber-001/#` a leak cannot touch another device. |
| S5 | **Verified, no change needed** | `MqttManager::begin()` calls `setupTls()` → `_wifiClient.setCACert(root_ca)` (`firmware/src/MqttManager.cpp:16,61,71`). The broker certificate is validated, not ignored. |

### P1 — Sync / transport

| ID | Status | Evidence / notes |
|---|---|---|
| T1 | **Done** | `broadcastUpdate()` now emits `{"type":"update","data":<status>}`. |
| T2 | **Done** | `useWebSocket(enabled)` re-enabled; `App.tsx` merges pushed state into the same store and appends to the chart. |
| T3 | **Done** | Transport comes from `webapp/src/api/mode.ts` (origin-based), not `isConfigured`. Opening `http://<device-ip>/` shows the dashboard with no login. |
| T4 | **Done** | Commands routed through REST in device mode: setpoints/mode/heater/humidifier, program start/stop, preset create/update/delete, autotune start/abort, PID update/reset, safety reset. Call sites: `Dashboard.tsx`, `Presets.tsx`, `PIDControlCard.tsx`. |
| T5 | **Done as a drift test, not codegen** | `tools/check-contract.js` cross-checks contract ↔ firmware routes ↔ client calls (22 paths agree). Wired as `npm run contract` and into CI. Field-level drift is not checked. |

### P2 — Safety

| ID | Status | Evidence / notes |
|---|---|---|
| F1 | **Done** | ESP32 task watchdog (`esp_task_wdt`, 30 s, panic) replaces the never-firing software watchdog; version-guarded for Arduino core 2.x/3.x, with `ENABLE_TASK_WATCHDOG 0` as a one-line escape hatch in case a blocking library trips it on the real board. The dead software watchdog code was deleted. The "does a hung loop reset the board" test is Tier 3. |
| F2 | **Done (partially)** | Below `TEMP_SAFETY_MIN` is now a throttled warning and heating stays allowed; the shared `errorCount` is no longer incremented for it. Separate error counters per class were not introduced (still one counter for the remaining classes). |
| F3 | **Done** | `isSensorHealthy()` returns false until the first successful read, and `readSensor()` no longer overwrites cached/caller values with an invalid reading. "Actuators OFF before `hardware.begin()`" was already satisfied by `initPins()` — verified, no change needed. |
| F4 | **Done (API + web), not on the TFT** | `POST /api/safety/reset` + `handleResetSafety` + the "Reset emergenza" button in the dashboard warning banner. `DisplayManager` was not touched, so the TFT has no reset affordance yet. |
| F5 | **Done** | `Config.h` now documents setpoint vs safety bounds; `docs/HARDWARE.md` gains a "Setpoint limits vs safety limits" section. |

### P3 — Process

| ID | Status | Evidence / notes |
|---|---|---|
| I1 | **Done** | `git ls-files firmware/.pio firmware/data` is empty; both are ignored (`firmware/.gitignore`). |
| I2 | **Done** | `.github/workflows/ci.yml`: `npm ci` + `tsc`/vite build + contract check, and `pio run -e wokwi`. CI builds without `secrets.h` on purpose (placeholders + `#warning`). |
| I3 | **Done** | `docs/TESTING.md`: Host / Target / Bench / Field checklists, Wokwi quota caveat, Playwright `--workers=1` note, contract-check usage. |
| I4 | **Done** | Pin mapping corrected to SSR GPIO 26 / humidifier MOSFET GPIO 25 in `docs/HARDWARE.md` + `docs/DEPLOYMENT.md`; the false "LVGL 9.x" claim replaced; `upload_port = COM3` removed (auto-detection); watchdog/WS/secrets behaviour documented. |
| I5 | **Done** | `docs/DEPLOYMENT.md` → "Secrets, rotation and the API token", including the ACL recommendation and the CORS rationale. |

### P4 — Verification

| ID | Status | Evidence / notes |
|---|---|---|
| V1 | **Blocked** | Wokwi free-plan minutes exhausted; `verify-wokwi.sh` step 4 fails on quota while steps 1–3 pass. Scenario + probe are ready (`/tmp/opencode/sensor-sync-probe.cjs`, `sensor-sync.scenario.yaml`). |
| V2 | **Partial** | `pio run -e wokwi` SUCCESS (flash 84.2 %, RAM 16.5 %) after every change; the full `verify-wokwi.sh` needs quota. |
| V3 | **Blocked** | Needs real Safari on iOS. The design deliberately avoids the question: the cloud UI uses MQTT, so the device API is never called cross-origin. |
| V4 | **Blocked** | Needs real broker credentials + remote command from 4G. |

## What was verified here

- `pio run -e wokwi` → SUCCESS, no warnings, after each firmware change
  (final: flash 1323833/1572864 bytes = 84.2 %, RAM 16.5 %).
- `npx tsc` → exit 0; `npx vite build` → built.
- `node tools/check-contract.js` → `Contract OK: 22 firmware paths, 15 client paths, 22 documented paths`.
- `shared/api-contract.json` parses as JSON; `git status` clean after commits.
- TLS CA validation read from source (S5), not executed.

## Not verified (do not claim otherwise)

- No firmware code was executed. The watchdog, the 401 path, the sensor-health
  fix and the PID reset branch are compile-verified only.
- Nothing was flashed to the real chamber; it is running the previous firmware.
- The MQTT remote path was not exercised (sim broker is a dead endpoint;
  no real credentials used here).
- Field-level contract drift is not detected by the drift script.

## Manual steps left for the operator

1. **Rotate secrets** — in the HiveMQ console create a new credential (ideally
   ACL-scoped), and change the WiFi passphrase on the router. Then update
   `.env` at the repository root and run `cd webapp && npm run secrets`; that
   regenerates `firmware/include/secrets.h`. The values currently in `.env` (and
   in git history) are the compromised ones.
2. **Read the API token** from `.env` (`grep '^API_TOKEN' .env`) and enter it
   once in the device UI when it asks.
3. **Review the diff before flashing**: `Config.h`, `SafetyManager.cpp`,
   `HardwareManager.cpp`, `main.cpp` and `shared/` carry the safety-relevant
   changes.
4. **Run Tier 2 and Tier 3** from `docs/TESTING.md` on the real board with the
   actuators disconnected first. If the board reboot-loops after flashing, set
   `ENABLE_TASK_WATCHDOG 0` in `Config.h` and reflash: nothing else in this
   change can prevent the firmware from running.
5. When the Wokwi quota resets: `bash tools/verify-wokwi.sh`.

## Deviations from the plan

- **S4** replaced by broker credentials + per-device ACL instead of a Vercel
  serverless gateway (no always-on infrastructure; 1–2 users).
- **T5** implemented as a path-level drift test instead of codegen.
- **F2** error counters were not split per class.
- **F4** reset is exposed over the API and in the web UI, not on the TFT.
- **S1** assets: `.env` was seeded with the previous `Config.h` values so builds
  keep working; `tools/gen-secrets.js` generated a random `API_TOKEN`. Neither
  file is tracked and no value is printed in this repository.
- **S1** (revised): the hand-written `secrets.h.example` template was dropped
  once `.env` + generator became the single path — two templates would drift.
