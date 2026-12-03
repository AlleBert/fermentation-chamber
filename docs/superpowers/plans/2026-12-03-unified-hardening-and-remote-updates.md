# Chamber Hardening and Remote Firmware Updates — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Close every defect found by the two read-only audits and the Wokwi/host test suites, and replace the three broken firmware-update paths with one device-initiated, signed, rollback-capable update mechanism.

**Architecture:** Three layers, each provable at its own tier. The control laws (`LoopController`, `TemporalPwm`, `FirmwareUpdateManager` policy) are pure logic verified by the host harness in `tests/host`, which drives a fake clock. Integration (pin states, boot, latch, failsafe) is verified by headless Wokwi scenarios in `tests/wokwi`. Anything electrical, TLS-timing, flash-layout or race-related is verified on the physical board under Tier 2/3 of `docs/TESTING.md` and is never claimed from a simulator.

**Tech Stack:** ESP32 Arduino / PlatformIO (classic core), ESPAsyncWebServer 3.6.0, AsyncTCP 3.3.2, PubSubClient 2.8, ArduinoJson 6, mbedtls (bundled with the core), LittleFS, Preferences/NVS, Vite + React 18 + TypeScript, GitHub Actions, HiveMQ Cloud.

**Spec:** `docs/superpowers/plans/2026-12-03-remote-firmware-updates.md` (remote updates, sections 1-6) plus the finding ledger in `docs/codebase/CONCERNS.md`, `tests/host/test_main.cpp` comments and `tests/wokwi/README.md`. This plan supersedes the update design in that spec's sections 3 and 5: the Vercel admin service is replaced by MQTT-commanded, GitHub-hosted device pull (see "Update method" below).

## Global Constraints

- Conventional Commits (`fix(firmware):`, `test(host):`, `feat(update):`, `docs:`); work lands on `hardening/security-transport-safety`, then one PR into `main`.
- **Never merged without a human** (inherited from the project `AGENTS.md`, still binding): anything touching pins, safety limits or credentials in `firmware/include/Config.h`; anything in `firmware/src/SafetyManager.cpp`, `firmware/src/ControlLogic.cpp`, `firmware/src/LoopController.cpp` (230 V heater); anything changing `shared/api-contract.json`, `shared/types.ts`, `shared/types.h`.
- A production build must boot and behave correctly with **no** `secrets.h`: every credential defaults to `""` and the device stays deliberately offline.
- `pio run -e esp32dev` and `pio run -e wokwi` must both pass before any commit that touches `firmware/`.
- Flash ceiling: the app image must fit the `ota_0`/`ota_1` slot (currently 0x180000, 84.2 % used in debug). Task 12 measures the release build and owns the partition decision; no task after 12 may add code without re-reading that number.
- The heater is 230 V through an SSR and the humidifier is a piezo atomizer. No task may energize either output without an explicit setpoint or an explicit operator command; that is the standing anti-goal.
- Firmware flashing and the update path are exercised **only** on the bench board with actuators disconnected, until Tier 3 is signed off.
- Test commands, always the same four: `make -C tests/host run`, `bash tools/run-tests.sh`, `bash tools/verify-wokwi.sh`, `node tools/check-contract.js`. Playwright runs take `--workers=1`.
- WiFi is 2.4 GHz only; the ESP32 has no 5 GHz radio.

## Update method (the single method, and what it deletes)

The codebase has three update paths today and none of them is a designed mechanism:

1. `ArduinoOTA` on UDP 8266, started with no password (`firmware/src/NetworkManager.cpp`) — unauthenticated reflashing from anywhere on the LAN, bypassing every token check.
2. `POST /api/ota`, a multipart upload pushed from the browser — reports `{"success":true}` and reboots even when zero bytes were written, leaves `Update` stuck in "already running" after an interrupted upload, and checks the token only on the first chunk.
3. The `Settings.tsx` upload control, which in cloud mode POSTs to the Vercel origin and gets a 404 that the UI swallows.

The replacement is **device pull**:

- The device polls **outbound** over TLS for a signed manifest addressed to its own `DEVICE_ID`; no inbound port, no LAN assumption, works from 4G.
- The artifacts live in **GitHub Releases** (immutable assets, existing auth, existing CI). The **control channel stays MQTT**, which is already authenticated, TLS-encrypted and ACL-scoped per device; a local REST call does the same thing on the LAN.
- Verification before any flash: ECDSA-P256 signature over the manifest, then declared length, then SHA-256 of the image, then chip/board compatibility, then version monotonicity.
- Recovery: A/B slots with **application-level** rollback — a self-test after boot either confirms the image or switches the boot partition back, with an attempt counter in NVS. This is chosen over `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE` because the Arduino PlatformIO flow does not expose that option reliably; Task 12 proves which one is actually available before Task 14 depends on it.
- **USB `pio run -t upload` stays the documented bootstrap and recovery path.** It is not an update method, it is the escape hatch, and the plan relies on it.

What this removes versus the old spec: the whole Vercel server-side API, its session handling, its roles and its release/request database. Roles become broker ACLs (`…/ota/request` writable only by the maintainer credential), the audit trail becomes the retained `…/ota/status` message plus the device's own NVS attempt journal, and "approved release" means "a release the operator named in a command". One less always-on service to run, and strictly less reachable attack surface.

## Non-goals

- No Vercel backend, no session/role database, no always-on relay service: the broker and GitHub already provide authentication, targeting and immutability (see "Update method").
- No LittleFS/asset remote updates. The local UI keeps changing over USB until a staged, compatibility-checked FS update is designed; the update spec's own scope note says so and this plan keeps that boundary.
- No ESP-IDF migration, no contract codegen, no BLE, no multi-device fleet management.
- No re-partitioning unless Task 12 measures a release image that does not fit; if it does not, the partition change is a USB-only bootstrap step and is called out as such.

## File Structure

New production files:

- `firmware/include/TemporalPwm.h`, `firmware/src/TemporalPwm.cpp` — duty-cycle-to-pin window engine, used by both actuator loops.
- `firmware/include/LoopConfig.h` — the per-loop parameter struct.
- `firmware/include/LoopController.h`, `firmware/src/LoopController.cpp` — one control law: filter, firewall, deadband, PI(PD), anti-windup, output stage.
- `firmware/include/ReleaseManifest.h`, `firmware/src/ReleaseManifest.cpp` — manifest parse and validation, no I/O, fully host-testable.
- `firmware/include/FirmwareUpdateManager.h`, `firmware/src/FirmwareUpdateManager.cpp` — states, slot writing, confirmation, rollback.
- `firmware/include/UpdateJournal.h`, `firmware/src/UpdateJournal.cpp` — NVS-backed attempt journal and boot-attempt bound.
- `firmware/include/ApiQueue.h`, `firmware/include/MqttCommand.h` — async-safe request handoff and payload parsing, both host-testable.
- `firmware/chips/chamber_plant.chip.c` + `.chip.json`, `firmware/diagram.plant.json` — closed-loop plant for the `full` Wokwi profile.
- `firmware/certs/` — PEM trust anchors included by the update transport.
- `.github/workflows/firmware-release.yml`, `.gitleaks.toml`, `tools/sign-release.js`, `webapp/src/lib/ranges.ts`.
- `docs/superpowers/specs/` is not used; this plan and the update spec live together in `docs/superpowers/plans/`.

Modified production files: `Config.h`, `ControlLogic.{h,cpp}`, `HumidityControl.{h,cpp}`, `PIDAutotune.cpp`, `SafetyManager.{h,cpp}`, `WebSrv.cpp`, `APIHandler.{h,cpp}`, `MqttManager.{h,cpp}`, `NetworkManager.{h,cpp}`, `DisplayManager.cpp`, `main.cpp`, `platformio.ini`, `shared/api-contract.json`, `shared/types.ts`, `webapp/src/**` as named per task.

Test files: `tests/host/test_main.cpp` grows a per-area split (`test_control.cpp`, `test_safety.cpp`, `test_persistence.cpp`, `test_update.cpp`) driven by one `main()`; `tests/wokwi/*.yaml` grows as named per task.

---

## Milestone 0 — Blockers (unauthenticated firmware flashing, remote reboot, garbage telemetry)

### Task 1: Delete the unauthenticated OTA paths

**Files:**
- Modify: `firmware/src/NetworkManager.cpp` (remove `setupOTA()` body and its call in `begin()`), `firmware/include/NetworkManager.h`, `firmware/src/main.cpp:148` (`network.handleOTA()`), `firmware/src/WebSrv.cpp:258-299` (delete the `/api/ota` handler), `firmware/include/WebSrv.h`
- Modify: `shared/api-contract.json`, `shared/types.ts`, `docs/API.md`, `docs/DEPLOYMENT.md`, `webapp/src/components/Settings.tsx`, `webapp/src/api/client.ts`
- Test: `tools/check-contract.js` (path-level), `tests/wokwi/T01_boot_idle.yaml`

**Interfaces:**
- Consumes: nothing new.
- Produces: `NetworkManager` has no OTA surface. `bool NetworkManager::begin()` and `void NetworkManager::update()` keep their signatures. No `/api/ota` route exists.

- [ ] **Step 1: Assert the endpoint is gone before removing it** — add to `tests/wokwi/T01_boot_idle.yaml` a final `wait-serial` on a new boot line `Update path: usb-only (no LAN ota)` and add `OTA`/`ArduinoOTA` to the runner's `forbid` list for T01.
- [ ] **Step 2: Run `bash tools/run-tests.sh T01`** — Expected: FAIL (line absent).
- [ ] **Step 3: Remove `ArduinoOTA`** — delete the `#include <ArduinoOTA.h>`, `setupOTA()`, `handleOTA()` and the `loop()` call. Print the new boot line once in `NetworkManager::begin()`.
- [ ] **Step 4: Remove `/api/ota`** — delete the route registration and handler; delete `uploadFirmware` from `client.ts`; delete the upload UI block and its section text in `Settings.tsx`; delete the `/api/ota` entry and any OTA wording from `api-contract.json` and `docs/API.md`; state plainly in `docs/DEPLOYMENT.md` that between Task 1 and Task 16 the only way to change firmware is USB.
- [ ] **Step 5: Verify** — `grep -rn "ArduinoOTA\|api/ota" firmware/ webapp/ shared/ docs/` returns only historical mentions inside `docs/superpowers/plans/`; `pio run -e esp32dev` and `pio run -e wokwi` SUCCESS; `node tools/check-contract.js` green; `bash tools/run-tests.sh T01` PASS.
- [ ] **Step 6: Commit** — `fix(firmware)!: remove unauthenticated OTA transports`

### Task 2: A missing token must fail closed

**Files:**
- Modify: `firmware/include/Config.h` (API_TOKEN block), `firmware/src/WebSrv.cpp:310-316`
- Test: `tests/host/test_safety.cpp` (new auth helpers file is not needed; the checks are compile-time plus a grep)

- [ ] **Step 1: Add the compile-time guard** — outside `WOKWI_SIM`, `#if !defined(API_TOKEN) || sizeof(API_TOKEN) < 32` → `#error "API_TOKEN must be a >=32-char secret (run: npm run secrets)"`. Inside `WOKWI_SIM`, allow empty and keep the loud boot warning.
- [ ] **Step 2: Make an empty token impossible at runtime anyway** — `isAuthorized()` returns `false` when `API_TOKEN[0] == '\0'`, regardless of build.
- [ ] **Step 3: Compare without leaking and stop brute force** — add `bool tokenMatches(const char *candidate)` that compares lengths first then XOR-accumulates over a `volatile` byte with no early exit, and a per-IP counter that refuses writes for 60 s after 10 consecutive 401s (new macros `AUTH_MAX_FAILS`, `AUTH_LOCKOUT_MS`, `#ifndef`-guarded).
- [ ] **Step 4: Verify both states** — `pio run -e esp32dev` with `secrets.h` present → SUCCESS; `pio run -e esp32dev` after temporarily renaming `secrets.h` → build fails with the `#error`. `pio run -e wokwi` → SUCCESS. A host test asserts `tokenMatches` accepts equal, rejects prefix, rejects wrong length.
- [ ] **Step 5: Commit** — `fix(firmware): refuse to build without a write token`

### Task 3: Reject malformed MQTT commands instead of crashing

**Files:**
- Modify: `firmware/src/MqttManager.cpp:210-260`
- Test: `tests/host/test_main.cpp` — new `TEST(mqtt_mode_payload_of_wrong_type_is_ignored)`; extract the command parser into `bool parseCommand(const char *json, size_t len, Command &out)` in `firmware/include/MqttCommand.h` / `MqttCommand.cpp` so it is host-testable without a broker.

**Interfaces:**
- Produces: `struct Command { enum Kind { NONE, SET_SETPOINTS, SET_MODE, SET_HEATER, SET_HUMIDIFIER, SET_PID, SET_HUM_PID, START_PROGRAM, STOP_PROGRAM, AUTOTUNE, OTA_REQUEST } kind; ... }` and `CommandKind parseResult`. Task 16 consumes `OTA_REQUEST`.

- [ ] **Step 1: Write the failing test** — feed `{"mode":1}`, `{"mode":null}`, `{}`, `not json`, and `{"temperature":true}` to `parseCommand`; expect `NONE` and no output mutation, never a null `const char *`.
- [ ] **Step 2: Run it, confirm it fails** — `make -C tests/host run` → the test does not exist yet, then compiles and crashes/returns wrong.
- [ ] **Step 3: Implement** — every string read goes through `doc["k"].is<const char*>()` before use; unknown keys are ignored; the topic's device segment must equal `DEVICE_ID` or the message is dropped with a log.
- [ ] **Step 4: `make -C tests/host run`** — Expected: PASS.
- [ ] **Step 5: Commit** — `fix(mqtt): type-check command payloads before strcmp`

### Task 4: Stop publishing uninitialized telemetry

**Files:**
- Modify: `firmware/src/main.cpp` (`onSyncRequired` lambda + the periodic publish in `loop()`)
- Create: `firmware/include/TelemetryGuard.h`
- Test: `tests/host/test_main.cpp` — `telemetry_is_published_only_when_the_sensor_is_healthy`

- [x] **Step 1 (superseded)** — a Wokwi scenario cannot observe this. `publishStatus()` returns
  immediately when the broker is not connected, and `[env:wokwi]` points the broker at
  `127.0.0.1:1` on purpose, so no simulated run ever reaches a status publish. A scenario
  asserting on that log line could never fail, so it would be theatre. Covered by a host test
  on the guard instead; the real end-to-end check belongs to the hardware tier.
- [x] **Step 2: Fix** — both publish sites read the cache (`getLastTemperature()/getLastHumidity()`)
  and ask `telemetryIsPublishable(sensorHealthy, t, h)`; the sync lambda no longer calls
  `readSensor()` (rate-limited, left the locals untouched) and `broadcastUpdate()` keeps its
  signature (it builds the frame from `api->getStatusJson`, so its float arguments are inert).
- [x] **Step 3: `make -C tests/host run`** — 30 tests / 214 checks, guard pinned including the
  boot placeholder and NaN/Inf.
- [x] **Step 4: Commit** — `fix(firmware): never publish telemetry that no sensor reading backs`

### Task 5: Secrets never re-enter the repository

**Files:**
- Create: `.gitleaks.toml`, `.github/workflows/ci.yml` (add step)
- Modify: `docs/DEPLOYMENT.md` (rotation order)

- [ ] **Step 1: Add a gitleaks job** to `ci.yml` running before the build jobs, with a rule matching `#[[:space:]]*define[[:space:]]+(WIFI_PASSWORD|MQTT_PASSWORD|API_TOKEN)[[:space:]]+"[^"]{4,}"` and any `s1\.eu\.hivemq\.cloud` host literal outside `Config.h` and `.env.example`.
- [ ] **Step 2: Verify it fires** — create `firmware/include/scratch-secret.h` with a dummy `MQTT_PASSWORD` define (compose the line with `printf` so this plan does not itself contain a matching literal), run the scan and expect FAIL; delete the file and expect green.
- [ ] **Step 3: Fix the documented rotation order** — in `docs/DEPLOYMENT.md` state that rotation must precede reviewing or merging any diff that displays the old values, because PR diffs keep them readable forever.
- [ ] **Step 4: Commit** — `chore(ci): scan for committed credentials`

---

## Milestone 1 — Truthfulness: logs, counters, rejections

### Task 6: Run the supervisor at a fixed cadence, throttle every fault log

**Files:**
- Modify: `firmware/src/SafetyManager.cpp`, `firmware/include/SafetyManager.h`, `firmware/src/main.cpp`, `firmware/include/Config.h` (two interval macros)
- Test: `tests/host/test_main.cpp` — the existing `safety_error_counter_wraps_and_log_floods` rewritten, plus the rollover case. **Deviation:** the plan asked for a new `test_safety.cpp`; the harness (micro-framework, `World`, serial capture) is one monolithic file, so extracting it would bury a safety change in infrastructure churn. The split belongs in a dedicated harness task.

**Interfaces:**
- Produces: `bool SafetyManager::tick(float temp, float rh, bool sensorHealthy, unsigned long nowMs)`;
  `bool isEmergencyShutdown()` unchanged; `uint32_t getErrorCount()`.
- `tick` **self-throttles** to `SAFETY_INTERVAL_MS` (default 1000) and returns the last
  computed result when a call is skipped, so `loop()` calls it unconditionally and no
  caller can run the supervisor at 100 Hz. `checkSafety()` stays as a wrapper.

- [x] **Step 1: Write the failing tests** — 300 `tick(46, 60, true, now)` at the same `now`
  → exactly one log line, `getErrorCount() == 1`, emergency latched. Advance 1 s per tick
  for 300 s → 5 lines (t = 0, 60, 120, 180, 240), count still 1. **Deviation:** the plan
  said the count "stops at 2"; edge-triggered counting makes it stay 1.
- [x] **Step 2: `make -C tests/host run`** — RED: log count, `uint8_t` wrap, swallowed
  first cold warning.
- [x] **Step 3: Implement** — `errorCount` becomes `uint32_t` and counts fault **events**
  (rising edge), not samples; each class logs through a per-class 60 s throttle with a
  first-occurrence flag; `main.cpp` passes the real `hardware.isSensorHealthy()` so the
  sensor branch is no longer dead.
- [x] **Step 4: Fix the low-temperature suppression** — the warning logs on the first cold
  evaluation, then every 60 s; `below TEMP_SAFETY_MIN` stays warning-only.
- [x] **Step 5: Survive `millis()` rollover** — replace the `startTime > 0` / `== 0`
  sentinels with explicit `bool` active flags and use unsigned deltas; jump
  `clockSet(0xFFFFFF00UL)` and confirm the throttle and runtime guard cross the wrap.
- [x] **Step 6: `make -C tests/host run`** — PASS.
- [x] **Step 7: Commit** — `fix(safety): supervisor ticks at 1Hz with per-class log throttle`

### Task 7: Zero-initialize everything that crosses the wire

**Files:**
- Modify: `firmware/include/HumidityTypes.h`, `firmware/src/HumidityControl.cpp:6-13`, `firmware/src/ControlLogic.cpp:393-400`, `firmware/include/MqttManager.h`, `firmware/src/MqttManager.cpp:50-58`
- Test: `tests/host/test_persistence.cpp` — `uninitialized_autotune_results_are_not_leaked`, `humidity_pid_drift_detection_starts_from_stored_values`

- [ ] **Step 1: Write the failing test** — construct a `HumidityControl`, call `getResults()`, and assert `errorMessage[0] == '\0'`, `Kp == 0.0f`, `Ki == 0.0f`, `model.valid == false`. Assert `MqttManager`'s first `update()` after boot does not publish a PID drift event purely because `_lastHKp` was indeterminate.
- [ ] **Step 2: Confirm it fails** — the current constructor sets only `.success`.
- [ ] **Step 3: Implement** — value-initialize the struct members in the header (`char errorMessage[64] = {0};`), zero `_results` in both constructors, and initialize `_lastHKp/_lastHKi` from `getHumidityPIParameters()` inside `MqttManager::begin()`.
- [ ] **Step 4: Make the config load legible** — `loadPIDParametersFromFlash()` and `loadParams()` log one line per outcome (`loaded`, `crc mismatch -> defaults`, `namespace empty -> defaults`), so an operator can tell "restored" from "silently reset" after a power cut. Today the thermal path prints nothing at all in the empty-namespace case.
- [ ] **Step 5: `make -C tests/host run`** — Expected: PASS.
- [ ] **Step 6: Commit** — `fix(firmware): zero-initialize results published over the wire`

### Task 8: Report rejections as rejections

**Files:**
- Modify: `firmware/src/ControlLogic.cpp` (setters return `bool`), `firmware/include/ControlLogic.h`, `firmware/src/APIHandler.cpp` (PID, humidity-PID, setpoints, program), `firmware/src/MqttManager.cpp` (same calls)
- Test: `tests/host/test_persistence.cpp` — `rejected_pid_gains_report_failure`; `tests/wokwi/T05_rejected_writes.yaml` for the REST shape (asserted from code plus contract test)

- [ ] **Step 1: Write the failing test** — `control.setPIDParameters(500, 0, 0)` must return `false` and leave parameters untouched; `control.setHumidityPIParameters(-1, 0)` likewise.
- [ ] **Step 2: Confirm it fails** — both return `void` today.
- [ ] **Step 3: Implement** — change both signatures to `bool set…(...)`, return the validation/version outcome, and have every handler map `false` → HTTP 400 `{"success":false}` / an MQTT `publishLog("warn", …)`. `handleStartProgram` validates `0 < durationMinutes <= 43200` and computes with `uint64_t` intermediates.
- [ ] **Step 4: Update callers and the contract** — `shared/api-contract.json` documents the 400 body for `/api/pid`, `/api/pid/humidity`, `/api/program/start`; `client.ts` surfaces the error rather than showing a success toast.
- [ ] **Step 5: `make -C tests/host run && node tools/check-contract.js`** — Expected: PASS.
- [ ] **Step 6: Commit** — `fix(api): propagate validation rejections to the caller`

### Task 9: The panel shows the latch and can clear it

**Files:**
- Modify: `firmware/src/DisplayManager.cpp:82-83, 479-486, 513-516`, `firmware/include/DisplayManager.h`, `firmware/src/main.cpp:207-212`
- Test: `tests/wokwi/T14_emergency_on_display.yaml` using `--screenshot-part lcd` before and after the latch

- [ ] **Step 1: Write the failing scenario** — seed a program, drive the sensor to 46 °C with `set-control`, then screenshot the LCD; assert the PNG is produced and differs from the pre-fault screenshot, which today it cannot (the emergency flag never reaches the display).
- [ ] **Step 2: Confirm it fails** — `bash tools/run-tests.sh T06` with the two screenshots byte-identical after the latch.
- [ ] **Step 3: Implement** — `DisplayManager::setData(...)` takes `bool emergency`; add actuator state to the redraw gate; draw a full-width red banner with the reason and the instruction; a 3 s press on the power region raises `requestSafetyReset`, consumed by `loop()` calling `safety.resetEmergency()` at most once every 10 s. Delete the "tap the status dot fakes WiFi" test affordance.
- [ ] **Step 4: Stop the panel from taking the control loop down with it** — check every `createSprite()` return and fall back to direct drawing when allocation fails instead of dereferencing a null `_dataPointer`; replace the `delay(150)` touch debounce inside `update()` with a timestamp so a touch costs the control loop no time. Assert with `TEST(display_survives_a_failed_sprite)` on the host (allocate the heap out first) and by measuring the worst-case `loop()` interval before/after on the bench (Tier 2 checklist item added to `docs/TESTING.md`).
- [ ] **Step 4: `bash tools/run-tests.sh T06`** — Expected: PASS.
- [ ] **Step 5: Commit** — `feat(display): show emergency latch with a physical reset`

---

## Milestone 2 — One control law, two configurations

Tasks 10 and 11 are the fix for the measured findings: no deadband and integral windup on the thermal side, an unreachable 500 ms pulse and a 10 % duty quantum on the humidity side.

### Task 10: Extract the duty-cycle actuator stage

**Files:**
- Create: `firmware/include/TemporalPwm.h`, `firmware/src/TemporalPwm.cpp`
- Modify: `firmware/src/HumidityControl.cpp` (delegate), `tests/host/Makefile` (add the source)
- Test: `tests/host/test_control.cpp` — `temporal_pwm_latches_duty_for_the_whole_window`, `temporal_pwm_honours_min_on_and_off`, `temporal_pwm_zero_is_off_and_hundred_is_on`

**Interfaces:**
- Produces: `class TemporalPwm { void begin(unsigned long windowMs, unsigned long minOnMs, unsigned long minOffMs); void setDuty(float percent); bool update(unsigned long nowMs); float duty() const; float realizedDuty() const; }`. `realizedDuty()` returns the fraction actually delivered in the completed window, which is what Task 11 asserts against.

- [ ] **Step 1: Write the failing tests** — with a 10 000 ms window and 1 ms stepping: `setDuty(50)` then change it to 90 mid-window, and assert the window still closes at 50 % and the new duty starts at the next boundary; `setDuty(1)` with `minOn = 500` asserts a 500 ms ON then ≥ `minOff` OFF; `setDuty(0)` never goes ON; `setDuty(100)` never goes OFF.
- [ ] **Step 2: `make -C tests/host run`** — Expected: FAIL (class does not exist).
- [ ] **Step 3: Implement** — window start latches the duty; the ON edge respects `minOnMs`, the OFF edge respects `minOffMs`; a duty below the smallest representable pulse stays OFF instead of inflating to one.
- [ ] **Step 4: `make -C tests/host run`** — Expected: PASS.
- [ ] **Step 5: Commit** — `feat(firmware): window-latched temporal PWM stage`

### Task 11: One `LoopController` for both loops

**Files:**
- Create: `firmware/include/LoopConfig.h`, `firmware/include/LoopController.h`, `firmware/src/LoopController.cpp`
- Modify: `firmware/src/ControlLogic.cpp` (thermal path), `firmware/src/HumidityControl.cpp` (becomes a `LoopController` plus its autotune), `firmware/include/Config.h` (new defaults), `tests/host/Makefile`
- Test: `tests/host/test_control.cpp` — `thermal_loop_coasts_in_the_deadband`, `thermal_loop_stops_integrating_at_saturation`, `both_loops_reset_integral_on_setpoint_step`, `humidity_loop_ignores_a_bad_sample_without_losing_state`, `humidity_duty_delivered_matches_duty_requested`

**Interfaces:**
- Produces:
```c++
struct LoopConfig { float kp, ki, kd; float deadband; float outMin, outMax;
                    unsigned long windowMs, minOnMs, minOffMs;
                    uint8_t medianTaps; bool gateIntegralAtSaturation;
                    bool useDerivative; };
class LoopController {
public:
  void begin(const LoopConfig &);
  void setpoint(float);            // resets the integral
  void tune(float kp, float ki, float kd);
  bool sample(float value, unsigned long nowMs, float &outDuty); // false = rejected input
  void outputs(bool &on, unsigned long nowMs);
  float integral() const; float realizedDuty() const;
};
```
  `ControlLogic` keeps its public API; it owns two `LoopController`s plus a `LoopConfig` each: thermal `{PID_KP, PID_KI, PID_KD, TEMP_HYSTERESIS, PID_OUTPUT_MIN, PID_OUTPUT_MAX, TEMP_PWM_WINDOW_MS, TEMP_MIN_ON_MS, TEMP_MIN_OFF_MS, 1, true, true}` with a 120 s window, humidity `{HUM_PI_KP, HUM_PI_KI, 0.0f, HUM_DEADBAND_PCT, 0, 100, HUM_PWM_WINDOW_MS, HUM_MIN_ON_MS, HUM_MIN_OFF_MS, 3, true, false}`. New macros in `Config.h`, `#ifndef`-guarded, defaults chosen so the existing quick Wokwi scenarios still pass.

- [ ] **Step 1: Write the failing tests** — the five named above. Key assertions, with the fake clock: after 60 s at +5 K error, stepping the chamber to exactly the setpoint must drive `out` to zero within one deadband crossing and the heater must go OFF inside `TEMP_HYSTERESIS`; the thermal integral must stop growing while duty is saturated; `setpoint()` must zero both integrals; one rejected sample must leave the integral and the median ring untouched while forcing the output off for that tick only; and over 10 windows `|realizedDuty() − requestedDuty| ≤ 100·minOn/window`.
- [ ] **Step 2: `make -C tests/host run`** — Expected: FAIL.
- [ ] **Step 3: Implement** then rewrite the two loops onto it. The firewall runs **before** the median filter. `ControlLogic::update()` steps both controllers on the same tick and no longer special-cases humidity.
- [ ] **Step 4: Invert the two characterization tests** — `temp_loop_is_bangbang_with_no_deadband` and `humidifier_duty_quantum_is_10_percent_not_1_percent` in `test_main.cpp` now describe fixed behaviour: rewrite them as assertions of the corrected contract (coasting in the band; delivered duty within one quantum of requested) rather than deleting them, and say so in the commit message.
- [ ] **Step 5: Make the runtime guard measure what it claims** — `SafetyManager` replaces "time since the last rising edge" with ON-time accumulated inside a sliding `RUNTIME_GUARD_WINDOW_MS` per actuator, so a duty-modulated piezo can no longer reset its own 30-minute watchdog by toggling every window. Host tests: `humidifier_window_guard_fires_under_duty_cycling` (90 % duty for 31 simulated minutes must latch) and `window_guard_does_not_fire_on_normal_duty` (35 % must not).
- [ ] **Step 6: Clear wound-up state when control resumes** — leaving an emergency latch or a re-arm hold resets both controllers' integrals, so the chamber does not restart with a stale wind-up. Host test `integral_clears_when_control_resumes_after_latch`.
- [ ] **Step 7: `make -C tests/host run && bash tools/run-tests.sh && pio run -e esp32dev`** — Expected: all PASS, flash size re-read against the Task 12 budget.
- [ ] **Step 8: Commit** — `refactor(firmware): one control law, two configurations`

### Task 11b: Closed-loop plant chip for Wokwi

Runs after Task 11: the host tests prove the arithmetic, this proves the loop closes through real pins, real timing and real actuator state.

**Files:**
- Create: `firmware/chips/chamber_plant.chip.c`, `firmware/chips/chamber_plant.chip.json`
- Create: `firmware/diagram.plant.json`
- Modify: `firmware/wokwi.toml` (register the chip), `tools/run-tests.sh` (per-case diagram and a `full` profile)
- Test: `tests/wokwi/T11_closed_loop_temp.yaml`, `tests/wokwi/T12_closed_loop_hum.yaml`, `tests/wokwi/T13_coupling.yaml`

**Interfaces:**
- Consumes: GPIO 26 (SSR) and GPIO 25 (piezo) as chip inputs; I2C 0x44 as the SHT4x slave, reusing the protocol code in `firmware/chips/sht4x.chip.c`.
- Produces: a first-order plant with attributes `ambientTemp`, `ambientRH`, `tau`, `deadTime`, `heaterGain`, `humidifierGain`, `rhLeak`, `rhCoupling` (how much heating dries the air), and `activeLow`.

- [ ] **Step 1: Compile the chip** — `cd firmware && wokwi-cli chip compile chips/chamber_plant.chip.c -o chips/chamber_plant.chip.wasm`; Expected: a wasm file and `wokwi-cli lint` clean.
- [ ] **Step 2: Prove the loop closes** — `T11`: seeded setpoint 30 °C, plant at 22 °C with a 300 s `tau`; assert heater ON, then that the temperature crosses 30 and the heater stops, and that pin toggles per simulated minute stay under a stated ceiling. This is the test that fails today for the missing deadband.
- [ ] **Step 3: Prove the two loops serve one purpose** — `T13`: set 30 °C and 75 % with `rhCoupling` on, so heating dries the air; assert the humidifier compensates and RH stays inside its band while the temperature loop is active. Fails today because neither loop knows about the other.
- [ ] **Step 4: Measure duty from the waveform** — run with `--vcd-file` and assert `realizedDuty()` from the firmware log matches the VCD ON-fraction within one quantum.
- [ ] **Step 5: Wire it into the runner as the `full` profile** — the quick profile stays quota-free-ish (under 15 simulated minutes total); `full` documents its cost in `docs/TESTING.md` so nobody discovers a quota wall mid-run.
- [ ] **Step 6: Commit** — `test(wokwi): closed-loop plant chip and full profile`

### Task 12: Fix the thermal autotune so it can finish

**Files:**
- Modify: `firmware/src/PIDAutotune.cpp:171-177, 350-391, 562-589, 294-306, 644`, `firmware/include/Config.h`, `firmware/src/ReleaseManifest.cpp` (not yet)
- Test: `tests/host/test_control.cpp` — `autotune_reaches_commit_on_a_plant_that_heats_slowly`, `autotune_aborts_on_real_oscillation_only`, `transition_log_names_both_states`, `autotune_may_start_in_a_cold_chamber`

- [ ] **Step 1: Write the failing tests** — drive a scripted first-order ramp of +10 °C over 10 minutes at 1.5 °C/min and assert the FSM reaches `AT_COMMIT`; drive a monotonic temperature and assert `_oscillationCount` stays 0; assert the transition log prints `Old -> New` with two different names; start the autotune at 8 °C and assert it does not abort for being cold.
- [ ] **Step 2: `make -C tests/host run`** — Expected: FAIL on all four.
- [ ] **Step 3: Implement** — oscillation counts only a sign change of the derivative whose excursion exceeds `AUTOTUNE_OSC_DEADBAND_C` (new macro, 0.15) accumulated over `AUTOTUNE_OSC_WINDOW_S`; `checkSafetyConditions` drops the 2 °C/min rate limit in favour of `AUTOTUNE_MAX_RATE_C_PER_MIN` defaulting to 8 and keeps only the high-temperature guard, refusing to start above `TEMP_SAFETY_MAX - 5` instead of below `TEMP_SAFETY_MIN`; `transitionTo` logs the previous state name before overwriting it; `coolTarget` gets a floor of `AUTOTUNE_SAMPLE_INTERVAL` and uses it as a guarded divisor; `reserve(600)`; the phase durations become macros so a scenario can compress them.
- [ ] **Step 4: Remove the dead and duplicate stores** — delete the `pidPrefs` block writing `Kp/Ki/Kd` into `pid_params` (`PIDAutotune.cpp:411-417`), and delete the dead `ControlLogic::computeHumidityControl()` with `HUMIDITY_HYSTERESIS`. Assert in a test that `pid_params` contains exactly `kp, ki, kd, crc, fw_seq`.
- [ ] **Step 5: `make -C tests/host run`** — Expected: PASS.
- [ ] **Step 6: Measure the release build and settle the partition plan** — switch `esp32dev` to `build_type = release`, run `pio run -e esp32dev`, record `Flash:` usage. If the image exceeds 1 400 000 bytes, create `firmware/partitions_app2m.csv` (two 0x200000 app slots plus a reduced data partition), point `board_build.partitions` at it, update `merge_firmware.py:FS_OFFSET`, `tools/verify-wokwi.sh`'s expected offsets and `docs/HARDWARE.md`, and note in `docs/DEPLOYMENT.md` that the new table is a **USB-only bootstrap** step that reflash es the whole chip. Write the measured number into `docs/codebase/CONCERNS.md`.
- [ ] **Step 7: Commit** — `fix(firmware): thermal autotune completes; release build measured`

### Task 13: Stop claiming a humidity autotune that does not exist

**Files:**
- Modify: `firmware/include/HumidityTypes.h`, `firmware/src/HumidityControl.cpp:92-156`, `firmware/src/APIHandler.cpp:355-400`, `firmware/src/main.cpp` (test hooks)
- Test: `tests/wokwi/T06_hum_autotune_stub.yaml` rewritten to expect refusal; new `tests/host/test_control.cpp` case `humidity_autotune_reports_unsupported`

- [ ] **Step 1: Rewrite the characterization test** — assert `startHumidityAutotune()` returns `false`, that `/api/autotune/humidity/status` reports `state = unsupported` with an `error` string, and that no NVS write to `hum_params` occurs.
- [ ] **Step 2: Confirm it fails** — today it returns `true` and commits the unchanged gains.
- [ ] **Step 3: Implement** — replace the stub FSM with a single explicit refusal plus the reason; delete `H_AT_*` states that no longer exist, keep `HumAutotuneResults` for the thermal side only, and delete the `TEST_START_HUM_AUTOTUNE` hook or repoint it at the thermal one. Update the contract so the humidity endpoints return 501 with a message and `check-contract` stays green.
- [ ] **Step 4: `make -C tests/host run && bash tools/run-tests.sh`** — Expected: PASS.
- [ ] **Step 5: Commit** — `fix(firmware): humidity autotune reports unsupported instead of faking success`

---

## Milestone 3 — Transport correctness

### Task 14: Handlers never mutate control state from the async task

**Files:**
- Modify: `firmware/src/WebSrv.cpp`, `firmware/src/APIHandler.{h,cpp}`, `firmware/include/APIHandler.h`, `firmware/src/main.cpp`
- Test: `tests/host/test_api_queue.cpp` (queue semantics only; the race itself is hardware Tier 3)

**Interfaces:**
- Produces: `class ApiQueue { bool push(ApiOp &&); bool pop(ApiOp &); uint32_t dropped() const; }` in `firmware/include/ApiQueue.h`; `APIHandler` parses and enqueues, `main.cpp` drains it in `loop()` before the control update.

- [ ] **Step 1: Write the failing test** — push 8 ops from one "task" and pop them all from another; assert FIFO order, the bound (16) with a `dropped()` counter, and that a full queue never overwrites.
- [ ] **Step 2: `make -C tests/host run`** — Expected: FAIL (missing).
- [ ] **Step 3: Implement** — handlers keep validation and reply generation; every mutation of `ControlLogic`, `HardwareManager`, LittleFS or the WebSocket fan-out moves into `loop()`. `api.onSyncRequired` sets a flag instead of touching I2C/MQTT/WS inline.
- [ ] **Step 4: Reassemble request bodies** — in the data-endpoint body callback, deserialize only when `index + len == total`; add a test that a JSON body split into two chunks still parses.
- [ ] **Step 5: Tier 3 note** — record in `docs/TESTING.md` that the concurrency fix is only *proven* by a 30-minute soak hammering `POST /api/presets` with a WS client attached and the autotune logging, checking for heap-corruption messages; that is a hardware run, not a simulator one.
- [ ] **Step 6: Commit** — `refactor(firmware): apply API mutations in the loop task`

### Task 15: Bound the network stalls and authenticate the socket

**Files:**
- Modify: `firmware/src/MqttManager.cpp:74-84, 129-167`, `firmware/src/NetworkManager.cpp:37-66`, `firmware/src/WebSrv.cpp:140-174, 330-339`, `firmware/include/WebSrv.h`, `firmware/include/Config.h`
- Test: `tests/wokwi/T07_ws_requires_token.yaml`, `tests/wokwi/T08_wifi_recovery_services.yaml`

- [ ] **Step 1: Write the failing scenarios** — `T07`: a WebSocket client that connects without the token receives no `update` frame (assert by the absence of the broadcast log line the current code emits). `T08`: not simulable headlessly; instead assert in `docs/TESTING.md` Tier 2 the checklist item "after the AP comes back up, `fermentation-chamber.local` resolves and `getApiTime()` is not 1970".
- [ ] **Step 2: Confirm `T07` fails** — today `/ws` streams to anyone on the LAN.
- [ ] **Step 3: Implement** — `_mqttClient.setSocketTimeout(2)`; reconnect backoff `10 → 20 → 40 … 300 s` with ±20 % jitter, reset on success; subscribe at QoS 1 with a non-clean session and publish an ack on `chamber/<id>/set/ack` carrying the command's `msgId`. Factor mDNS/NTP init into `NetworkManager::onConnected()` called on the disconnected→connected edge in `update()`. Add a `server.addMiddleware` that rejects `RCT_WS` upgrades lacking the token and enforce `WS_MAX_CLIENTS`.
- [ ] **Step 4: Headers and truthfulness** — gate the `.gz` path on `Accept-Encoding: gzip`; send `Cache-Control: no-cache` for `index.html` and `boot.js`, long max-age only for content-hashed assets; report `active:false` in the status payload once a program expires (the loop already calls `update()` every second).
- [ ] **Step 5: `bash tools/run-tests.sh T07 && pio run -e esp32dev && pio run -e wokwi`** — Expected: PASS.
- [ ] **Step 6: Commit** — `fix(firmware): bounded mqtt retries, authenticated websocket, correct cache headers`

---

## Milestone 4 — Persistence with explicit re-arm

### Task 16: Persist setpoints and mode, but never re-energize without a human

**Files:**
- Create: `firmware/include/PendingState.h` if needed; otherwise modify `ControlLogic.{h,cpp}`
- Modify: `firmware/src/ControlLogic.cpp`, `firmware/include/Config.h`, `firmware/src/main.cpp`, `firmware/src/APIHandler.cpp` (status gains `pending_rearm`), `webapp/src/components/Dashboard.tsx`, `firmware/src/DisplayManager.cpp`
- Test: `tests/host/test_persistence.cpp` — `setpoints_and_mode_survive_reboot_but_outputs_stay_off`, `rearm_restores_control`, `rearm_is_required_again_after_each_boot`; `tests/wokwi/T09_rearm.yaml`

**Interfaces:**
- Produces: `bool ControlLogic::saveConfig()`, `bool ControlLogic::loadConfig()`, `bool ControlLogic::isAwaitingRearm() const`, `void ControlLogic::confirmRearm()`, and REST `POST /api/rearm`. NVS namespace `ctrl_cfg` holding `tsp, hsp, mode, armed, crc`.

- [ ] **Step 1: Write the failing test** — set 30 °C / 75 % / AUTO, tick past the debounce, create a second `ControlLogic` and `begin()` it: assert the setpoints and mode come back, `isAwaitingRearm()` is `true`, and `update()` returns `heater == false && humidifier == false` for as long as the flag is set; after `confirmRearm()` the loop drives again.
- [ ] **Step 2: `make -C tests/host run`** — Expected: FAIL.
- [ ] **Step 3: Implement** — debounced save on any setpoint/mode change (same pattern as the PID save), CRC32 like the existing stores, and a refusal to arm when the CRC mismatches (fall back to "no stored setpoint", not to zero-then-heat). `loop()` gates the outputs on `!isAwaitingRearm()`. The Wokwi anti-goal test still passes because `armed` is persisted `false` unless a human confirmed it and even then a reboot re-arms the prompt.
- [ ] **Step 4: Provision identity, not just setpoints** — `DEVICE_ID`, broker host and the WiFi credentials move to the same persisted config with compile-time values as fallback only, so one clean binary can be installed on two boards that keep their own identity. This is the update mechanism's prerequisite: the manifest is addressed to a device id that must be per-unit, not baked in.
- [ ] **Step 5: Surface it everywhere** — `/api/status` gains `pending_rearm`, the dashboard shows a single explicit button, the TFT shows "PREMI PER RIATTIVARE", and MQTT publishes it too, so a remote operator sees the same truth.
- [ ] **Step 6: `make -C tests/host run && bash tools/run-tests.sh && node tools/check-contract.js`** — Expected: PASS.
- [ ] **Step 7: Commit** — `feat(firmware): persisted setpoints behind an explicit re-arm`

### Task 17: Unify the "0 means off" rule across both transports

**Files:**
- Modify: `firmware/src/APIHandler.cpp:120-128`, `firmware/src/MqttManager.cpp`, `shared/api-contract.json`, `webapp/src/components/SliderControl.tsx`, `webapp/src/components/Dashboard.tsx`, `webapp/src/components/Presets.tsx`, `webapp/src/lib/ranges.ts` (new)
- Test: `tests/host/test_persistence.cpp` — `zero_disables_on_both_paths`; `tests/wokwi/T10_range_consistency.yaml`

- [ ] **Step 1: Write the failing test** — a setpoint of `0` through the REST path must disable the loop exactly like the MQTT path; `5` must be rejected with 400 instead of silently clamped to 15.
- [ ] **Step 2: Confirm it fails** — REST rejects 0 today; MQTT accepts it; both silently clamp in-range-but-invalid values.
- [ ] **Step 3: Implement** — one validation helper used by both entry points: `0` disables, otherwise the value must be inside `[TEMP_MIN, TEMP_MAX]` / `[HUMIDITY_MIN, HUMIDITY_MAX]` or the request is refused with a message. `webapp/src/lib/ranges.ts` exports the same four numbers and every slider/modal/`CONFIG` import reads them, killing the 10-40 / 10-45 / 15-40 disagreement.
- [ ] **Step 4: Update the contract and docs** — `docs/API.md` documents the disable value and the 400 body.
- [ ] **Step 5: Verify** — `make -C tests/host run && node tools/check-contract.js && cd webapp && npx tsc --noEmit`.
- [ ] **Step 6: Commit** — `fix: one setpoint validation for both transports`

### Task 18: Stop losing data silently in the preset and program stores

**Files:**
- Modify: `firmware/src/APIHandler.cpp:427-516, 632-637`, `firmware/src/ControlLogic.cpp:497-555`, `firmware/include/Config.h`
- Test: `tests/host/test_persistence.cpp` — `preset_store_reports_capacity_instead_of_lying`, `preset_ids_are_unique`, `program_file_survives_a_partial_write`

- [ ] **Step 1: Write the failing tests** — fill the store past its document capacity and assert the API answers `success:false` with `error:"presets_full"` and that the file is unchanged; creating a duplicate id must fail; a truncated `/active_program.json` must fall back to "no program" and be deleted, never resurrect setpoints.
- [ ] **Step 2: Confirm they fail** — today the nested object is null, the API says "Preset created", and a partial file parses to zeros.
- [ ] **Step 3: Implement** — check `isNull()`/`serializeJson` return size, enforce a hard preset count with an explicit error, enforce unique ids, write both files as `name.tmp` then `LittleFS.rename`, and add a `remaining <= duration` sanity bound on load so a corrupt program cannot compute a start time in the past by years.
- [ ] **Step 4: Do not format away a corrupt filesystem in silence** — `main.cpp` calls `LittleFS.begin(true)`, which wipes presets, the active program and the log when mounting fails. Report the outcome (`fs_ok`, `fs_formatted`) in `/api/status`, over MQTT and in the boot log, and put `formatOnFail` behind a config macro so a field unit fails loudly instead of losing data silently.
- [ ] **Step 5: `make -C tests/host run`** — Expected: PASS.
- [ ] **Step 6: Commit** — `fix(firmware): atomic, bounded, honest preset and program stores`

---

## Milestone 5 — Remote firmware updates (device pull)

Task order matters here: 19-21 prove the mechanism pieces on the host before 22-25 put them on the board.

### Task 19: Publish signed releases from CI

**Files:**
- Create: `.github/workflows/firmware-release.yml`, `tools/sign-release.js`, `templates/manifest.json` (in `docs/` if the repo has no templates dir)
- Modify: `.github/workflows/ci.yml` (artifact size gate from Task 12's number)

- [ ] **Step 1: Define the manifest exactly** — `{ "schema": 1, "deviceId": "chamber-001", "releaseId": "1.1.0", "version": "1.1.0", "chip": "esp32", "minVersion": "1.0.4", "url": "…", "size": 1234567, "sha256": "…", "issuedAt": 1764… , "expiresAt": 1764…, "signature": "base64" }` with `signature` = ECDSA-P256-SHA256 over the canonical JSON of all other fields, key generated once and stored as a repository secret, public key committed.
- [ ] **Step 2: Write the workflow** — `workflow_dispatch` with `releaseId`, target `deviceId`, and a `dry_run` input; pin the platform and toolchain from `platformio.ini`; build `esp32dev` release; compute SHA-256; sign with the secret; upload both `firmware.bin` and `manifest.json` to a GitHub Release; require manual approval of an environment named `firmware-release` so publishing is itself the human gate.
- [ ] **Step 3: Least privilege** — the workflow declares `permissions: contents: write` and nothing else, the signing key comes only from an environment-scoped secret, and no step echoes the key, the manifest signature inputs or the binary. The `dry_run` input produces and validates the manifest without publishing.
- [ ] **Step 4: Verify offline** — run the signing step locally against a dummy binary, then recompute the signature and hash and assert they match; assert `size` equals the file length.
- [ ] **Step 5: Commit** — `build(ci): signed firmware release pipeline`

### Task 20: Parse and validate a manifest with no I/O

**Files:**
- Create: `firmware/include/ReleaseManifest.h`, `firmware/src/ReleaseManifest.cpp`
- Test: `tests/host/test_update.cpp` — `manifest_rejects_bad_signature`, `manifest_rejects_wrong_device`, `manifest_rejects_expired_or_pre_min_version`, `manifest_rejects_size_mismatch`, `manifest_accepts_a_good_release`

**Interfaces:**
- Produces: `struct ReleaseManifest { … }; enum class ManifestStatus { OK, BAD_JSON, BAD_SIGNATURE, WRONG_DEVICE, EXPIRED, TOO_OLD, INCOMPATIBLE }; ManifestStatus validateReleaseManifest(const char *json, size_t len, const uint8_t *pubkeyPem, size_t pubkeyLen, uint32_t nowEpoch, ReleaseManifest &out);`

- [ ] **Step 1: Write the failing tests** — one per status above, built from a fixture manifest signed in-test with a throwaway key pair; the `INCOMPATIBLE` case carries `chip: "esp32c3"`.
- [ ] **Step 2: `make -C tests/host run`** — Expected: FAIL.
- [ ] **Step 3: Implement** — pure function, no network, no flash; uses mbedtls PK/MD for verification and the same canonical serialization as `tools/sign-release.js` (a byte-identical golden fixture, asserted in both places, is the contract).
- [ ] **Step 4: `make -C tests/host run`** — Expected: PASS.
- [ ] **Step 5: Commit** — `feat(update): signed manifest validation`

### Task 21: Keep a durable journal of update attempts

**Files:**
- Create: `firmware/include/UpdateJournal.h`, `firmware/src/UpdateJournal.cpp`
- Test: `tests/host/test_update.cpp` — `journal_records_every_state_transition`, `journal_bounds_boot_attempts`, `journal_recovers_after_reboot_mid_update`

**Interfaces:**
- Produces: `enum class UpdateState { IDLE, PENDING, DEFERRED, DOWNLOADING, VERIFYING, STAGED, REBOOTING, CONFIRMING, SUCCEEDED, FAILED, CANCELLED, ROLLED_BACK };` and `class UpdateJournal { bool load(); bool transition(UpdateState, const char *releaseId, const char *reason); UpdateState state() const; uint8_t bootAttempts() const; bool markBootConfirmed(); }` backed by NVS namespace `upd`.

- [ ] **Step 1: Write the failing tests** — assert a crash-and-reload between `STAGED` and `CONFIRMING` lands in `CONFIRMING` with `bootAttempts() == 1`, that a third unconfirmed attempt refuses further boot attempts of that image, and that every transition is readable afterward.
- [ ] **Step 2: `make -C tests/host run`** — Expected: FAIL.
- [ ] **Step 3: Implement** — small fixed struct in NVS, no JSON, written only on state change (flash wear, not telemetry). It also carries the in-flight request: `requestId`, `releaseId`, `leaseExpiresAt`. A second request with a different id while a lease is live is refused, and an expired lease releases itself on the next poll, so a device that was offline when the operator clicked cannot install something hours later.
- [ ] **Step 4: `make -C tests/host run`** — Expected: PASS, including `duplicate_request_is_refused_while_lease_is_live` and `expired_lease_releases_without_installing`.
- [ ] **Step 5: Commit** — `feat(update): persisted update journal with boot attempts`

### Task 22: Install and roll back, on hardware

**Files:**
- Create: `firmware/include/FirmwareUpdateManager.h`, `firmware/src/FirmwareUpdateManager.cpp`
- Modify: `firmware/src/main.cpp`, `firmware/src/MqttManager.cpp` (handles `OTA_REQUEST`), `firmware/src/APIHandler.cpp` (`GET /api/update/status`), `firmware/include/Config.h` (URL, anchors, poll interval), `firmware/certs/`
- Test: hardware Tier 3, plus `tests/host/test_update.cpp` for the state machine transitions with transport injected

**Interfaces:**
- Produces: `class FirmwareUpdateManager { void begin(UpdateJournal &, ControlLogic &, SafetyManager &); void request(const char *releaseId); void update(unsigned long nowMs); UpdateState state() const; void confirmBoot(); }`

- [ ] **Step 1: Write the deferral rule** — an update is deferred while `control.isProgramActive()` is true, while either autotune is running, or while the safety latch is set; a deferred request keeps its lease and retries on the next poll instead of being dropped. Assert all three cases in a host test before touching the transport.
- [ ] **Step 2: Implement the fetch** — outbound HTTPS `GET` of the manifest from the pinned anchor list, then a streamed `GET` of the asset written straight into the inactive slot with `Update.begin(size)` at the declared size, `Update.write()` per chunk, bounded retry with resume from `Update.getProgress()`, never buffering the image in RAM.
- [ ] **Step 3: Enter a maintenance state before writing** — outputs forced off and held off, MQTT and REST and TFT commands for actuators refused with a clear message, `safety` informed, and only then `Update.end(true)`.
- [ ] **Step 4: Boot confirmation and rollback, on the board** — at `setup()`, if the journal says `CONFIRMING`, run the self-test (valid sensor read within N seconds, LittleFS mounted, one control cycle completed, NVS readable) and then `confirmBoot()`; otherwise call `esp_ota_set_boot_partition(esp_ota_get_next_update_partition(NULL))` and reboot back to the previous image, incrementing `bootAttempts()`. If Task 12 proved bootloader rollback is available, prefer it and keep this as a belt-and-braces check.
- [ ] **Step 5: Tier 3 on the bench board with actuators disconnected** — power-cut at 10 %, 50 %, 95 % of a download; a manifest with a broken signature; a mismatched length; an image that fails self-test (deliberate) — each must end with the chamber booting a valid image and the journal naming the cause.
- [ ] **Step 6: Commit** — `feat(update): device-pull signed updates with rollback`

### Task 23: Ask for an update from the dashboard

**Files:**
- Modify: `webapp/src/components/Settings.tsx`, new `webapp/src/components/UpdatePanel.tsx`, `webapp/src/api/client.ts`, `webapp/src/context/MqttContext.tsx`, `shared/api-contract.json`, `shared/types.ts`, `docs/API.md`
- Test: Playwright (device mode, through the gateway) and a Wokwi scenario for the state text

- [ ] **Step 1: Define the two operations separately** — "available release" comes from the device's own poll and is shown read-only; "install" sends `{ deviceId, releaseId, requestId }` where `requestId` is generated once per user click; a second click with a different `requestId` while one is in flight is refused by the device.
- [ ] **Step 2: Implement the panel** — version installed, last device contact, offered release, state, attempt history, a disabled control with the reason while `DEFERRED`/`DOWNLOADING`/`CONFIRMING`, and an explicit cancel only until the device accepts.
- [ ] **Step 3: Surface the truth** — a UI timeout means *state unknown*, not success: the panel keeps showing the last device-reported state and says so.
- [ ] **Step 4: Prove two roles, not two checkboxes** — with the operator credential the dashboard can set temperature and humidity and read update state but its `ota/request` publish is refused by the broker ACL; with the maintainer credential the request lands and the device journal records which username arrived. Record the ACL text in `docs/DEPLOYMENT.md` next to the credential rotation steps.
- [ ] **Step 5: Contract** — topics `chamber/<id>/ota/request` and retained `chamber/<id>/ota/status` enter `shared/api-contract.json` as a `topics` section (first time the MQTT surface is in any contract file); `node tools/check-contract.js` learns to check topics.
- [ ] **Step 6: Commit** — `feat(webapp): firmware updates from the dashboard`

---

## Milestone 6 — Contract, docs, and the webapp's remaining lies

### Task 24: Catch field-level drift, not just paths

**Files:**
- Modify: `tools/check-contract.js`, `shared/api-contract.json`, `tests/fixtures/status.json` (new, captured from Wokwi)
- Test: the script itself, run in CI

- [ ] **Step 1: Extract key sets** — from `APIHandler.cpp`/`MqttManager.cpp` by matching `doc["<key>"]` within each function, from `shared/types.ts` by matching `SystemStatus` members, and from `api-contract.json` per endpoint schema; stop discarding the HTTP method at `check-contract.js:42`.
- [ ] **Step 2: Fail on all three drifts** — documented-but-unemitted, emitted-but-undocumented, typed-but-absent. This must fail on the current tree: `fan`, `timestamp`, `wifi.rssi` vs flat `rssi`, `pid:{Kp,Ki,Kd}` vs flat, `state` number vs string, `presets` object vs bare array, 403/503, and the differing message strings. Each becomes a one-line contract or firmware correction in this task.
- [ ] **Step 3: Capture a golden fixture** — extend `tools/verify-wokwi.sh` step 5 to write `GET /api/status` into `tests/fixtures/status.json` when the gateway is reachable, and validate the fixture against the schema in CI (skipped, loudly, when it is absent).
- [ ] **Step 4: `node tools/check-contract.js`** — Expected: green, with the 11 known drifts now resolved rather than suppressed.
- [ ] **Step 5: Commit** — `test(tools): field-level contract checking`

### Task 25: Fix the webapp's silent failures

**Files:**
- Modify: `webapp/src/context/MqttContext.tsx`, `webapp/src/api/mode.ts`, `webapp/src/api/websocket.ts`, `webapp/src/hooks/useWebSocket.ts`, `webapp/src/App.tsx`, `webapp/src/components/PIDControlCard.tsx`, `webapp/src/components/Presets.tsx`, `webapp/src/components/Logs.tsx`, `webapp/src/components/TokenPrompt.tsx`
- Test: Playwright specs under `webapp/tests/` (new) plus a unit test for `mode.ts`

- [ ] **Step 1: Broker credentials are not persisted** — keep them in memory for the session; wrap both `JSON.parse` calls so a corrupt entry cannot white-screen the app; reconnect only after an explicit user action in that session.
- [ ] **Step 2: Never command into the void** — `publish()` returns `boolean`; `PIDControlCard` uses the shared `deviceId()` helper from `Dashboard.tsx` and disables commands until `device_id` is known; every success toast becomes conditional on a real send.
- [ ] **Step 3: Transport can be corrected** — `detectTransportMode()` becomes a function, is re-evaluated on navigation, and `?transport=device|remote` plus a Settings control override it; the header states which transport is live and why.
- [ ] **Step 4: One status store** — a reducer `applyStatus(prev, partial, source, receivedAt)` with per-source freshness and a visible "dati vecchi di Ns" badge; `connected` propagates from WS `onclose`; reconnect uses backoff and honours a manual close; `MqttContext` cleans up its client on unmount.
- [ ] **Step 5: Stop dropping device-originated PID changes** — `MqttManager::publishPIDParameters()` sends `ver = 0`, the UI compares it against a `Date.now()` watermark and rejects it forever, so a tuning change made on the panel or over REST never updates an open cloud tab. Make the device stamp a monotonic version (its `fw_seq`) and make the UI's staleness test relative to a short pending window rather than to wall-clock. Test: change PID on the device, assert the tab follows within one publish.
- [ ] **Step 6: Finish the honest small things** — device mode reads presets and logs over REST; `POST /api/presets` includes `id` and handles the response shape; `errors` is published over MQTT so a remote operator sees a latch; REST-only actions are hidden in cloud mode; `navigator.clipboard` gets a fallback; `TokenPrompt` validates the token with an authenticated call and renders at app root.
- [ ] **Step 7: Accessibility pass** — labelled sliders and checkboxes, `role="dialog"` with focus trap and Escape on the two modals, `aria-live` on toasts, the PowerMonitor tooltip reachable by keyboard, numeric inputs clamped to the shared ranges.
- [ ] **Step 8: Verify** — `cd webapp && npx tsc --noEmit && npm run build`, then `npx playwright test webapp/tests --workers=1 --timeout=300000` against the gateway.
- [ ] **Step 9: Commit** — `fix(webapp): no silent command loss, one status store, honest connection state`

### Task 26: Make the documentation match the code

**Files:**
- Modify: `AGENTS.md` (commit it), `docs/ARCHITECTURE.md`, `docs/API.md`, `docs/HARDWARE.md`, `docs/codebase/CONCERNS.md`, `README.md`, `QUICK_START.md`, `webapp/index.html`, `webapp/src/components/ConnectionSettings.tsx`, delete `firmware/src/WebSrv copy.cpp.backup`

- [ ] **Step 1: Fix the counter-facts** — sensor interval 5000 ms not 500; MQTT is shipped, not "future work"; `WS_MAX_CLIENTS` is enforced now; no `fan` until one exists; `timestamp` only once added to the payload; no `pong` until the server answers one; error codes that actually occur; message strings as emitted; `axios` not `fetch`; LiveChart title says 60 seconds; the UI label stops claiming v1.2 against `FIRMWARE_VERSION 1.0.4`.
- [ ] **Step 2: Commit the project instructions** — `AGENTS.md` goes into git, with its three stale claims corrected (`.pio` untracked, no `upload_port`, `Config.h` holds no credentials) and with `make -C tests/host run` added to "Done means".
- [ ] **Step 3: Delete the leftovers and the small time bombs** — the `.cpp.backup`, the dead `ili9488` npm script, the unused `CONFIG`/`types` exports, `isConnected()` which has no declaration-only definition, the `long now = millis()` sign conversion in `MqttManager::update()`, the VLA `char jsonBuffer[length+1]` in the MQTT receive path, `uptime = millis()/1000` which resets at 49.7 days, and the `h_ver`/`chVer` locals that are read and thrown away.
- [ ] **Step 4: Verify** — `bash tools/run-tests.sh && bash tools/verify-wokwi.sh` and the ledger note.
- [ ] **Step 5: Commit** — `docs: make the documentation match the code`

---

## Milestone 7 — Ship it

### Task 27: Real-hardware bring-up and the branch landing

- [ ] **Step 1: Bench Tier 2 with actuators disconnected** — every checkbox in `docs/TESTING.md` Tier 2, plus the two new ones from Tasks 15 and 16 (WS 401, re-arm prompt). Record results in the ledger.
- [ ] **Step 2: Rotate credentials before anything else goes out** — new HiveMQ device and operator credentials with per-topic ACLs, new WiFi passphrase, `.env` updated, `npm run secrets`, reflash, confirm the device connects, revoke the old credential, and check the old one is refused.
- [ ] **Step 3: Bench Tier 3** — heater duty observed at the pin, safety latch and reset, watchdog, power-cut during update, rollback from a bad image.
- [ ] **Step 4: Field Tier 4** — one release pushed from the dashboard over 4G, and a 24-hour band check.
- [ ] **Step 5: Land the branch** — push `hardening/security-transport-safety`, open the PR against `main`, close PR #3 with a link to this plan and the merge commit, and get the human sign-off required by the Global Constraints for `Config.h`, the control files and `shared/`.

## Review Focus

The tests above prove the numeric and stateful behaviour. These five classes are implied by the system but not exercised by any single task's tests, and each gets its pinning test in the task named:

1. **A page served over HTTPS that is actually the device** (TLS proxy, Tailscale Serve, `.lan`/`.home.arpa`, IPv6 literal) → the device must still be controllable, and the UI must state which transport it chose and let the user override it (Task 25 Step 3).
2. **Malformed or hostile payloads** on either transport — wrong types, missing keys, oversized bodies, non-JSON, unknown device id → refuse and keep running, never a reboot (Task 3, Task 20).
3. **Power loss at the worst moment** — mid flash write, mid preset save, mid program-state save → the device boots a valid image, the file is either old or new but never half (Task 18 Step 3, Task 22 Step 5).
4. **`millis()` rollover at 49.7 days** in every elapsed-time comparison, including the runtime guards, program expiry, autotune phases and the re-arm prompt → unsigned subtraction plus a test that jumps the clock to just under rollover (Task 6, Task 8, Task 12).
5. **A stuck actuator that the software cannot see** — the GPIO says OFF, the SSR is closed → the duty-window guard is the only defence, so it must fire within one window and the panel must show it (Task 11's min-on/min-off, Task 16's re-arm, Tier 3 measurement in Task 27 Step 3).
