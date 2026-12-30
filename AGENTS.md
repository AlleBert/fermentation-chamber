# AGENTS.md

ESP32 fermentation-chamber controller: firmware serves a React UI from LittleFS; the browser talks to it over HTTP/WebSocket (and MQTT for telemetry).

## Layout

- `firmware/` — ESP32 firmware, PlatformIO + Arduino/C++. Headers in `include/`, impl in `src/`.
- `webapp/` — Vite + React 18 + TypeScript UI; built output is deployed into the ESP32 filesystem.
- `shared/` — API types shared by both sides as three parallel copies kept in sync **by hand**: `types.ts` (webapp), `types.h` (firmware), `api-contract.json` (docs). There is no codegen — editing one means editing all three.
- `tools/` — build/deploy + Wokwi verification scripts. `docs/` — architecture/API/hardware/deploy.

## Commands

Webapp (run in `webapp/`):
- `npm ci` — use this on Linux; Rollup optional native deps are platform-specific.
- `npm run dev` — dev server on :3000, proxies `/api` + `/ws` to `VITE_API_TARGET` (default `http://192.168.1.18`).
- `npm run dev:sim` — same, targets `http://localhost:8180` (Wokwi gateway).
- `npm run build` — runs `tsc` then `vite build`; fails on unused locals/params.
- `npm run deploy` — `build` + copies artifacts into `firmware/data` via `tools/build-and-deploy.js`.

Firmware (run in `firmware/`):
- `pio run -e esp32dev`, `pio run -e esp32dev -t upload`, `pio run -e esp32dev -t uploadfs`, `pio device monitor`
- There is deliberately **no `default_envs`**: `-e esp32dev` is the flashable build, `-e wokwi` is simulation. A bare `pio run` fails until you name one, which is the point.
- Full flash order: `npm run deploy` (webapp) -> `pio run -e esp32dev -t uploadfs` -> `pio run -e esp32dev -t upload`. `uploadfs` matters: the settings page lives in LittleFS, and an old one still posts to routes that no longer exist.
- **otadata lives at 0xD000 in `partitions_ota.csv`, but the uploader writes `boot_app0.bin` to 0xE000** (the table's second copy). A USB flash can report SUCCESS and still boot the old slot, because copy 1 at 0xD000 wins. After flashing a base that must take, write `boot_app0.bin` at 0xD000 with esptool (docs/DEPLOYMENT.md has the command). `esp_ota_set_boot_partition` — the OTA path — resolves offsets from the table and is unaffected.
- There is **no network firmware update**. The only way to change the program is USB (`pio run -e esp32dev -t upload`) or, once a signing key exists, the device pulling a signed manifest (see "Updates" below).

Verification (a test suite does exist):
- `make -C tests/host run` — native unit tests for the control, safety, auth, update and API-queue layers against a fake clock. Fast, no hardware.
- `node tools/check-contract.js` — routes, MQTT topics and status **fields** compared across firmware / webapp / contract.
- `node tools/sign-release.js --self-test` — the manifest canonicalization image and digest both signers must agree on.
- `bash tools/run-tests.sh [T01..T06]` — headless Wokwi scenarios (needs `wokwi-cli`, `WOKWI_CLI_TOKEN`, and CI quota).
- Webapp: `cd webapp && npx tsc --noEmit` and `npm run build`.
- Wokwi stack: `tools/verify-wokwi.sh` (needs `wokwi-cli` + `WOKWI_CLI_TOKEN`; `--no-build` skips rebuild). Asserts merged-image offsets, chip-wasm reproducibility, and headless boot log.

## Non-obvious wiring

- Production serves `webapp/public/boot.js` first (pure JS, not bundled); it reads `/.vite/manifest.json` to load the app bundle. Vite's `devEntry` plugin swaps it for `/src/index.tsx` in dev. Build must keep `manifest: true` and the single `app` bundle (`manualChunks` intentionally undefined) to minimize requests to the ESP32.
- `tools/build-and-deploy.js` copies uncompressed `boot.js` from `public/` and `.gz` from `dist/`, skipping `boot.js.gz` to avoid duplication.
- `webapp/src` imports shared types via relative paths (`../../shared/types`), not a path alias.
- `merge_firmware.py` (only in the `wokwi` env) merges bootloader+app+LittleFS into `.pio/build/wokwi/firmware.merged.bin`; the FS offset `0x310000` must match `firmware/partitions_ota.csv`.
- Custom Wokwi chips are in `firmware/chips/`. After editing `*.chip.c`, recompile: `wokwi-cli chip compile chips/<n>.chip.c -o chips/<n>.chip.wasm` (wasm basename must match the `.chip.json`; `wokwi-api.h` is auto-downloaded and gitignored). `.pio/` is gitignored, so build it before simulating.
- `wokwi-cli lint` prints a known `[unsupported-part]` info for the ESP32 devkit — not an error.

## Maintenance matrix

| Change | Also update |
| --- | --- |
| API request/response shape | `firmware/include/APIHandler.h` + `firmware/src/APIHandler.cpp`, `firmware/src/WebSrv.cpp`, all three `shared/` copies, `webapp/src/api/client.ts` |
| Pin or tuning constant in `firmware/include/Config.h` | `README.md`, `docs/HARDWARE.md`, `docs/ARCHITECTURE.md`, `firmware/diagram.json` |
| Partition table, filesystem offset, or merged image | `firmware/partitions_ota.csv`, `firmware/merge_firmware.py`, `tools/verify-wokwi.sh` |
| A Wokwi chip in `firmware/chips/*.chip.c` | recompile `chips/<n>.chip.wasm` (basename must match the `.chip.json`) |
| Web UI assets | rebuild via `npm run deploy` before `pio run -e esp32dev -t uploadfs` |
| A status payload field | `firmware/src/APIHandler.cpp`, `firmware/src/MqttManager.cpp`, `shared/types.ts`, `shared/api-contract.json` (`GET /api/status` **and** the `topics` section) — `node tools/check-contract.js` fails otherwise |
| An MQTT topic | `firmware/src/MqttManager.cpp` and `shared/api-contract.json` `topics` |
| A `root_ca` anchor | `node tools/check-ca-bundle.js` (no RSA > 2048 on this core); `firmware/src/TlsProbe.cpp` re-measures it on silicon via `pio run -e tlsprobe -t upload` |
| A manifest field | `firmware/src/ReleaseManifest.cpp`, `tools/sign-release.js`, and the pinned golden image/digest in both |

## Adding a new API endpoint

1. `firmware/src/APIHandler.cpp` — add the handler; declare it in `firmware/include/APIHandler.h`.
2. `firmware/src/WebSrv.cpp` — register the route with `server.on(...)` inside `begin()`.
3. `shared/types.ts`, `shared/types.h`, `shared/api-contract.json` — update all three copies.
4. `webapp/src/api/client.ts` — add the client call; wire it into the component that needs it.
5. Verify: `npm run build`, then `tools/verify-wokwi.sh`.

## Network settings, provisioning, re-arm

`RuntimeConfig` (`net_cfg`) holds SSID, WiFi password, broker, port, MQTT
user/password and device id in NVS; the compiled `secrets.h` values are fallback
only. **NVS survives an app update** — that is what makes a CI-built release
installable, because CI must not know any real credential. If there is no usable
SSID, or association fails for `SETUP_AP_AFTER_MS`, the device opens
`CHAMBER-SETUP-<last4>` (passphrase = `API_TOKEN`) and serves `GET /setup`;
`POST /api/config` writes the block (never `GET` a password back — the read view
reports booleans). Re-arm after a reboot: 3 s on the panel, `Riattiva` in the
device UI, or `{"confirm":true}` on `chamber/<id>/rearm/request`. From the
Vercel page the button in `Dashboard.tsx` uses the MQTT path (the device's HTTP
port is unreachable there by design) and reports the ack from
`chamber/<id>/rearm/ack`.

Signing key: `node tools/init-signing.js` (idempotent; never regenerates the pair).
`check-contract.js` fails if `keys/release.pub.pem` and
`firmware/include/ReleasePublicKeyData.h` disagree.

## Updates (device pull, signed)

`chamber/<id>/update/request` -> device polls its manifest -> ECDSA-P256/SHA-256
verify against `RELEASE_PUBLIC_KEY_PEM` (compiled in, empty by default: with no key
nothing installs) -> size + SHA-256 + chip + version monotonicity -> inactive slot
-> reboot -> self-test -> confirm or roll back. `UpdateJournal` (NVS `upd`) is the
memory across that reboot, including the 3-lease boot-attempt budget and the request
lease that expires instead of installing hours later.

## Done means

- `make -C tests/host run` passes, and any behaviour you changed had a test that you
  watched fail first.
- `pio run -e esp32dev` **and** `pio run -e wokwi` both succeed.
- `node tools/check-contract.js` and `node tools/sign-release.js --self-test` pass.
- `cd webapp && npx tsc --noEmit` and `npm run build` pass.
- `gitleaks dir . --config .gitleaks.toml --redact` exits 0.
- Any change to the API shape updates all three `shared/` copies.

## Never merges without a human

A person has to have **read this diff** before it lands. Telling an agent "merge it when you're done" is approving a goal, not this change — so it does not count for anything on this list. Everywhere else it counts fine, which is the point of having a list.

- Anything changing pins, safety limits, or credentials in `firmware/include/Config.h`
- Anything changing actuator or safety logic: `firmware/src/SafetyManager.cpp`, `firmware/src/ControlLogic.cpp` (230V heater)
- Anything changing the published contract shape: `shared/api-contract.json`, `shared/types.ts`, `shared/types.h`

## Gotchas and conventions

- `firmware/include/Config.h` is the source of truth for pins and tuning. `README.md`, `docs/`, and `docs/ARCHITECTURE.md` still show the older swapped mapping (`Config.h`: SSR=26, MOSFET=25; docs say 25/26). Trust `Config.h`.
- **`Config.h` holds no credentials.** Every secret defaults to the empty string there; the real values live in `.env` (git-ignored) and are turned into the git-ignored `firmware/include/secrets.h` by `node tools/gen-secrets.js`. An `esp32dev` build **refuses to compile** without an `API_TOKEN` of at least 32 characters. Never print, echo or commit a secret; `.github/workflows/ci.yml` runs gitleaks on the tree, and `node tools/gen-secrets.js --ephemeral` is what CI uses to build without real values.
- The update download is **chunked across boots** (`UPDATE_CHUNK_BYTES`, sector-aligned `imageOffset` + cached signed manifest in the `upd` NVS namespace): one TLS handshake per boot and ~10-13 s of sustained radio make a 1.3 MB image impossible in one session. Never write the inactive slot outside whole 4096-byte sectors, never mark it bootable before the read-back SHA-256 matches the manifest, and never splice a response that ignored `Range`.
- The update fetch runs **only in the boot window** (in `setup()`, before `mqtt.begin()`). One TLS handshake needs ~47 KB of contiguous heap here, and the first handshake of a boot leaves 38.9 KB for the rest of that boot; a fetch from `loop()` fails with `BIGNUM - Memory allocation failed`, which reaches the broker as the generic "manifest fetch failed". So `update/request` journals the request and reboots instead of fetching. Every anchor in `root_ca` must also be RSA-2048 or smaller: an RSA-4096 verification never completes on this core (that is why GitHub release assets are unreachable) - `node tools/check-ca-bundle.js` enforces it, `pio run -e tlsprobe -t upload` re-measures it.
- `readSensor()` is rate-limited and returns **without writing the caller's variables** when it skips. Never publish or act on locals filled by it; read `hardware.getLastTemperature()/getLastHumidity()` and gate on `telemetryIsPublishable()`. `/status` is a retained MQTT topic, so one bad publish greets every future subscriber.
- There is no `upload_port`: PlatformIO auto-detects it.
- Debug logging goes through the `DEBUG_PRINT*` macros gated by `ENABLE_DEBUG_LOGS` in `Config.h`; don't add raw `Serial.print`.
- `firmware/.pio/` and `firmware/data/` are git-ignored and **not** tracked. Do not add them.
- Do not add `.cpp.backup` files; the last one was deleted.
- Commits use Conventional Commits (`fix(firmware):`, `build:`, `wokwi:`, `docs:`); changes land via feature branches + PRs into `main`.
