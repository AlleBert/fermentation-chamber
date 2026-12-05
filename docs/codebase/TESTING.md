# Testing Patterns

> Staging: destinazione finale `docs/codebase/TESTING.md`.

## Core Sections (Required)

### 1) Test Stack and Commands

- Primary test framework: **none** (no unit/integration test framework declared). Evidence: `webapp/package.json` (no test script/dep), `firmware/platformio.ini` (no `test_*`).
- Assertion/mocking tools: none in-repo. Ad-hoc probes were run from `/tmp/opencode/*.cjs` (Playwright, Node) during the 2026-10-18 functional test.
- Commands:

```bash
# type/lint gate for the UI (only automated gate in the repo)
cd webapp && npm run build        # tsc && vite build

# firmware compile
cd firmware && pio run -e wokwi

# end-to-end-ish device verification (Wokwi simulation)
bash tools/verify-wokwi.sh        # add --no-build to skip rebuild
```

### 2) Test Layout

- Test file placement pattern: **no test files in the repo**. `tools/verify-wokwi.sh` is the only automated verification.
- Naming convention: n/a.
- Setup files: n/a. Custom Wokwi chips under `firmware/chips/` act as sim fixtures.

### 3) Test Scope Matrix

| Scope | Covered? | Typical target | Notes |
|-------|----------|----------------|-------|
| Unit | no | ControlLogic, SafetyManager, APIHandler | pure logic, host-testable, absent |
| Integration | no | REST + WS + MQTT round-trips | exercised manually via probes |
| E2E | partial | boot + UI asset serving + sensor + display | Wokwi host-tier only |

### 4) Mocking and Isolation Strategy

- Main approach: **device simulation** (Wokwi CLI) with custom chips:
  - `firmware/chips/ili9488.chip.c` — TFT stream renderer.
  - `firmware/chips/sht4x.chip.c` — I2C sensor with interactive controls (sliders).
- Isolation: `firmware/wokwi.toml` + `firmware/diagram.json`; `merge_firmware.py` (wokwi env) builds `firmware.merged.bin`; FS offset `0x310000` must match `firmware/partitions_ota.csv`.
- Common failure mode: simulation requires a Wokwi CI token and is subject to a monthly CI-minute quota (was exhausted 2026-10-18 → `verify-wokwi.sh` step 4 failed; not an app defect).

### 5) Coverage and Quality Signals

- Coverage tool + threshold: **none**.
- Current reported coverage: **[TODO]** unknown.
- Test-tier gaps (per the ESP32 skill's tier model — Host/Target/Bench/Field):
  - Host tier: covered by Wokwi (does **not** establish pin timing, electrical behavior, real flash persistence, field behavior).
  - Target tier: missing (needs real hardware: boot, I2C `0x44`, SHT40 read, SSR off with load disconnected).
  - Bench tier: missing (SSR + mains load + instruments) — required before shipping the 230 V path.
  - Field tier: missing.

### 6) Evidence

- `webapp/package.json` (scripts), `firmware/platformio.ini`
- `tools/verify-wokwi.sh`, `firmware/wokwi.toml`, `firmware/diagram.json`, `firmware/merge_firmware.py`
- `firmware/chips/*.chip.c`
- `AGENTS.md` ("Verification (no test suite exists)")
- scan: "PERFORMANCE & TESTING" → "No performance testing configs detected"

## Extended Sections (Optional)

- Functional-test evidence captured 2026-10-18 (Wokwi, base `d2c5be8`): REST `POST /api/setpoints` + `/api/mode` → 200 and state change; WS push arrives before the HTTP response; periodic WS broadcast ~1.2 s; multi-client fan-out OK; browser (Playwright Chromium) on `http://localhost:3000`: 0 page errors, 0 failed requests.
- **[ASK USER]** Which real hardware (SSR, mains load, SHT40, TFT) is available and when, to create the Target/Bench tiers?
