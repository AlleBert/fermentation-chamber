# Testing

There is no automated test suite for the control logic. What exists is a set of
tiers; each tier answers a different question. Do not promote a tier's result to
another tier's claim — a green Wokwi run says nothing about the real SSR.

## Tier 1 — Host (Wokwi simulation)

Question: does the firmware boot, talk to the sensor/display/webapp, and sync
state end to end?

Simulator definition: `firmware/diagram.json` (scripted sensor) plus the
`wokwi` PlatformIO environment. Custom chips live in `firmware/chips/`.

```bash
# Control-loop / failsafe / persistence suite (local, token required)
bash tools/run-tests.sh            # or: bash tools/run-tests.sh T01 T02
bash tools/run-tests.sh --list

# Boot + verify (builds first; use --no-build to reuse the last build)
bash tools/verify-wokwi.sh
```

`tools/run-tests.sh` and the scenarios are documented in
[tests/wokwi/README.md](../tests/wokwi/README.md). Two limits shape that suite:
headless `wokwi-cli` exposes no HTTP port (REST, WebSocket and token auth are
therefore Tier 1 *live*, via the VS Code gateway on `:8180`), and simulated NVS
does not survive between runs (a write → reboot → read round trip is Tier 2).

Known limits:

- The Wokwi **free plan caps CI minutes per month**. When the cap is hit,
  `verify-wokwi.sh` step 4 (`--no-build` headless run) fails with a quota error
  while steps 1–3 stay green. That is a quota failure, not a regression.
- The simulated MQTT broker is dead on purpose (`127.0.0.1:1`), so the remote
  path cannot be exercised here. Only REST + WebSocket are covered.
- `tools/verify-wokwi.sh` is not executable in a fresh worktree; run it with
  `bash`.

## Tier 2 — Target (real board, no load)

Question: does the real hardware boot and read the real sensor?

Checklist:

- [ ] `pio run -e esp32dev -t upload` succeeds, board reboots
- [ ] Serial shows `API token protection enabled` (or the loud warning)
- [ ] I2C scan finds the SHT40 at `0x44`
- [ ] Temperature/humidity stay plausible (not `0.0` / not `nan`)
- [ ] SSR and MOSFET pins read LOW with no command issued
      (measure GPIO 26 / GPIO 25 — **actuators disconnected**)
- [ ] `http://<device-ip>/` loads and the dashboard appears without a login
- [ ] A write without `X-Api-Token` returns 401
- [ ] The same write with the token succeeds and the setpoint changes
- [ ] `GET /api/status` over a phone on the same WiFi works

## Tier 3 — Bench (real board, SSR + load + meter)

Question: does the control loop actually drive the actuator, and do the safety
limits stop it?

Checklist:

- [ ] Heater turns on in auto mode above/below the setpoint as expected
- [ ] Heater runtime limit (`MAX_HEATER_ON_TIME`) trips and latches emergency
- [ ] `POST /api/safety/reset` clears the latch without a reboot
- [ ] Temperature above `TEMP_SAFETY_MAX` latches emergency
- [ ] Temperature below `TEMP_SAFETY_MIN` logs a warning **and** heating stays
      possible (regression guard for the old blocking behaviour)
- [ ] Task watchdog: block the loop artificially for > 30 s → the board resets
- [ ] Sensor disconnected → actuators stop and stay off
- [ ] No network firmware-update path exists: `POST /api/ota` answers 404,
      `ArduinoOTA` (UDP 8266) is gone, and the boot line says
      `Update path: usb-only (no LAN ota)`
- [ ] Signed device-pull update (download → verify → install → rollback) —
      **pending, lands with Task 22**

## Tier 4 — Field (chamber in service)

Question: does it hold the process?

- [ ] 24 h log of temperature/humidity stays inside the band
- [ ] Remote command from 4G (cloud UI over MQTT) changes the setpoint
- [ ] Broker ACL: the browser credential cannot publish to another device's topics

## Browser/UI verification

The Vite dev server proxies `/api` and `/ws` (`VITE_API_TARGET`), so the
device-served path can be tested without the device:

```bash
cd webapp && VITE_API_TARGET=http://localhost:8180 npm run dev:sim
```

The UI mode is chosen by origin (`webapp/src/api/mode.ts`): `localhost` and
private addresses use REST + WebSocket, anything else uses MQTT. When testing
the cloud path, remember it cannot reach a LAN-only device.

Playwright is available through the npx cache. For iOS WebKit audit runs, always
pass `--workers=1` (parallel workers drop the browser connection):

```bash
npx playwright test <spec> --workers=1 --timeout=300000
```

## Contract drift

`tools/check-contract.js` cross-checks the documented contract, the firmware
route table and the client calls:

```bash
cd webapp && npm run contract
```

It is path-level only. Field-level drift (payload shape) is not checked yet.

## Tier 2 — dopo il riavvio dell'access point

Con il firmware corrente (Task 15) verificare sul banco:

1. Spegnere l'AP, attendere 60 s, riaccenderlo.
2. `ping fermentation-chamber.local` deve risolvere di nuovo (mDNS riparte
   sull'edge disconnected→connected, `NetworkManager::onConnected`).
3. `curl -s http://<ip>/api/status | jq .uptime` e poi, dal browser,
   `getApiTime()` non deve dare 1970: l'NTP viene riavviato sullo stesso edge.
4. Il MQTT deve riconnettersi con backoff 10→20→40…300 s (osservabile dal
   `pio device monitor`): un broker spento per 10 minuti deve produrre ~15 tentativi,
   non 60.
5. `ws://<ip>/ws` aperto senza token non deve ricevere alcun frame `update`;
   dopo `{"type":"auth","token":"..."}` i frame arrivano.
