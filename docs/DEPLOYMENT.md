# Deployment Guide

Step-by-step guide to build, deploy, and run the Fermentation Chamber Control System.

## Prerequisites

### Software Requirements

- **Node.js**: v18 or higher ([Download](https://nodejs.org/))
- **PlatformIO**: Latest version ([Install Guide](https://platformio.org/install))
- **Git**: For version control (optional)
- **Serial Monitor**: PuTTY, Arduino IDE, or PlatformIO built-in

### Hardware Requirements

- ESP32 board with USB cable
- All components from [HARDWARE.md](HARDWARE.md)
- Computer with USB port

---

## 🚀 Initial Setup

### 1. Install Dependencies

#### Install Node.js Dependencies

```bash
cd fermentation-chamber/webapp
npm install
```

This installs:
- React 18
- Vite
- Recharts
- TypeScript
- All dev dependencies

#### Install PlatformIO Libraries

PlatformIO will automatically install firmware dependencies on first build.

---

### 2. Configure credentials and secrets

Credentials are **not** stored in git. They live in `.env` at the repository
root (git-ignored) and a generator turns them into the firmware header:

```bash
cp .env.example .env
$EDITOR .env                # WiFi, broker, API token
cd webapp && npm run secrets
```

Keep `.env`, the generated `firmware/include/secrets.h`, **and every binary built
with them private**: the values are compiled into the image, so a shared `.bin`
leaks them as surely as a commit does.

`npm run deploy` runs the generator automatically before building. Leaving
`API_TOKEN` empty makes the generator create one and write it back into `.env`.

**Important**: Use 2.4GHz WiFi (ESP32 doesn't support 5GHz)

See [Secrets, rotation and the API token](#secrets-rotation-and-the-api-token).

---

### 3. Adjust Pin Configuration (if needed)

If your wiring differs, edit `firmware/include/Config.h`:

```cpp
#define I2C_SDA 21          // Change if needed
#define I2C_SCL 22
#define PIN_SSR_HEATER 26
#define PIN_MOSFET_HUMIDIFIER 25
#define PIN_FAN 27
```

---

## 🔨 Building the Project

### Build Webapp

```bash
cd webapp
npm run build
```

This creates optimized files in `webapp/dist/`.

**Output:**
```
dist/
├── index.html
├── assets/
│   ├── index-[hash].js
│   └── index-[hash].css
└── ...
```

---

### Build and Deploy to Firmware

Use the automated script:

```bash
cd tools
node build-and-deploy.js
```

This script:
1. ✅ Builds the webapp
2. ✅ Copies files to `firmware/data/`
3. ✅ Shows next steps

**Manual alternative:**

```bash
# Build webapp
cd webapp
npm run build

# Copy to firmware
cp -r dist/* ../firmware/data/
```

---

## 📤 Uploading to ESP32

### 1. Connect ESP32

1. Connect ESP32 to computer via USB
2. Note the COM port (Windows) or /dev/ttyUSB* (Linux/Mac)

**Find COM port:**
- Windows: Device Manager → Ports
- Linux/Mac: `ls /dev/tty*`

### 2. Update platformio.ini

Edit `firmware/platformio.ini`:

```ini
upload_port = COM3  ; Change to your port
```

### 3. Upload Filesystem (Web UI)

```bash
cd firmware
pio run -e esp32dev -t uploadfs
```

**This uploads:**
- HTML, CSS, JavaScript files
- All webapp assets
- To ESP32's LittleFS filesystem

**Expected output:**
```
Building FS image...
Uploading...
Success!
```

⏱️ **Time**: ~30-60 seconds

### 4. Upload Firmware

```bash
cd firmware
pio run -e esp32dev -t upload
```

**This compiles and uploads:**
- All C++ source files
- Libraries
- Main firmware

⏱️ **Time**: ~2-3 minutes (first time)

---

## 🔍 Verification

### 1. Monitor Serial Output

```bash
cd firmware
pio device monitor
```

**Expected output:**
```
========================================
  Fermentation Chamber Control System
  ESP32 Firmware v1.0
========================================

Step 1/4: Initializing hardware...
SHT40 sensor initialized successfully
Initial reading: 24.5°C, 58.2%

Step 2/4: Initializing control logic...
Setpoints: Temp=26.0°C, Humidity=70.0%

Step 3/4: Initializing safety manager...

Step 4/4: Initializing web server...
Connecting to WiFi...
WiFi connected!
IP Address: 192.168.1.100

========================================
  System Ready!
========================================
Web Interface: http://192.168.1.100
WebSocket: ws://192.168.1.100/ws
========================================
```

### 2. Access Web Interface

1. Note the IP address from serial output
2. Open browser
3. Navigate to `http://<ESP32_IP>`
4. You should see the dashboard

### 3. Test Functionality

**Dashboard:**
- ✅ Temperature and humidity readings update
- ✅ Connection status shows "Connected"
- ✅ Chart displays real-time data

**Controls:**
- ✅ Setpoint sliders work
- ✅ Mode toggle switches between AUTO/MANUAL
- ✅ Manual controls work in MANUAL mode

**Settings:**
- ✅ PID parameters can be adjusted
- ✅ System information displays correctly

---

## 🔄 Development Workflow

### Webapp Development

For rapid UI development:

```bash
cd webapp
npm run dev
```

**Configure proxy** in `vite.config.ts`:

```typescript
server: {
  proxy: {
    '/api': 'http://192.168.1.100',  // Your ESP32 IP
    '/ws': {
      target: 'ws://192.168.1.100',
      ws: true,
    },
  },
}
```

Access dev server at `http://localhost:3000`

**Benefits:**
- ⚡ Hot reload
- 🐛 Better debugging
- 🚀 Faster iteration

### Firmware Development

For firmware changes:

```bash
cd firmware

# Compile only (no upload)
pio run

# Upload firmware only (skip filesystem)
pio run -e esp32dev -t upload

# Monitor serial output
pio device monitor
```

**Tip**: Use `pio run -e esp32dev -t upload && pio device monitor` to upload and monitor in one command.

---

## 📦 Production Build

For final deployment:

### 1. Optimize Webapp

Edit `webapp/vite.config.ts`:

```typescript
build: {
  minify: 'terser',
  terserOptions: {
    compress: {
      drop_console: true,  // Remove console.log
    },
  },
}
```

### 2. Build and Deploy

```bash
cd tools
node build-and-deploy.js
```

### 3. Upload to ESP32

```bash
cd firmware
pio run -e esp32dev -t uploadfs
pio run -e esp32dev -t upload
```

### 4. Test in Production

- Verify all features work
- Check for errors in serial monitor
- Test from multiple devices
- Monitor for memory leaks

---

## 🐛 Troubleshooting

### Upload Failed

**Error**: `Failed to connect to ESP32`

**Solutions:**
- Check USB cable (use data cable, not charge-only)
- Try different USB port
- Hold BOOT button during upload
- Install/update USB drivers

### Filesystem Upload Failed

**Error**: `LittleFS upload failed`

**Solutions:**
- Ensure `firmware/data/` exists and contains files
- Try `pio run -e esp32dev -t erase` then upload again
- Check partition table in platformio.ini

### WiFi Connection Failed

**Error**: `WiFi connection timeout`

**Solutions:**
- Verify SSID and password
- Check WiFi is 2.4GHz (not 5GHz)
- Move ESP32 closer to router
- Check for special characters in password

### Web Interface Not Loading

**Error**: `404 Not Found` or blank page

**Solutions:**
- Verify filesystem was uploaded (`pio run -e esp32dev -t uploadfs`)
- Check serial monitor for errors
- Try accessing `/index.html` directly
- Clear browser cache

### Sensor Not Reading

**Error**: `Sensor read failed` in serial

**Solutions:**
- Check I2C wiring (SDA/SCL)
- Verify sensor power (3.3V)
- Try I2C scanner to detect sensor
- Check for damaged sensor

---

## 🔧 Advanced Configuration

### Change Web Server Port

Edit `firmware/include/Config.h`:

```cpp
#define WEB_SERVER_PORT 8080  // Default is 80
```

### Adjust Control Parameters

```cpp
#define TEMP_SETPOINT_DEFAULT 26.0f
#define HUMIDITY_SETPOINT_DEFAULT 70.0f
#define PID_KP 2.0f
#define PID_KI 0.5f
#define PID_KD 1.0f
```

### Enable Debug Logging

```cpp
#define ENABLE_DEBUG_LOGS true
```

---

## 📊 Performance Optimization

### Reduce Webapp Size

1. Remove unused dependencies
2. Enable tree-shaking
3. Compress assets
4. Use production build

### Optimize Firmware

1. Disable debug logs in production
2. Reduce WebSocket update frequency if needed
3. Optimize sensor read interval

---

## 🔄 Updating

### Firmware updates: signed OTA, device pull

The controller updates itself over HTTPS. Nothing accepts an inbound image: the
old UDP 8266 listener and the settings-page upload form are gone, and no
replacement was added. The device is the only party that starts an update, and
it installs nothing the release key has not signed.

Two paths, in order of use:

1. **Device pull** (normal, no cable, works from anywhere): request it on the
   broker.
2. **USB** (recovery only, cable on the board): `pio run -e esp32dev -t upload`
   (add `-t uploadfs` when the web UI changed).

#### Cutting a release

1. Bump `FIRMWARE_VERSION` in `firmware/include/Config.h` and merge it to `main`
   (that file is on the human-review gate).
2. Actions -> *Firmware release* -> *Run workflow* with the same `version`,
   `deviceId` (`chamber-001`), a `releaseId`, a `tag` (`v1.1.2`) and
   `dry_run: false`. The workflow builds `esp32dev`, signs
   `manifest-<deviceId>.json` with the environment's `RELEASE_SIGNING_KEY_PEM`,
   deploys manifest + `firmware-<deviceId>.bin` to the Vercel OTA project,
   verifies the public URLs, and publishes the GitHub release as a human
   archive.
3. Trigger the pull. MQTT only: the LAN HTTP API deliberately has no update
   endpoint, so a stolen dashboard token cannot flash a device that switches a
   230 V heater.

```bash
mosquitto_pub -h <broker> -p 8883 --cafile <ca.pem> \
  -u <user> -P <password> \
  -t chamber/chamber-001/update/request \
  -m '{"requestId":"<unique-id>","releaseId":"1.1.2"}'
```

`requestId` and `releaseId` are both mandatory; the request also takes a lease,
so a request that arrives while the device is offline expires instead of
installing days later. Progress and outcome are published on
`chamber/chamber-001/update/status`.

#### When the fetch actually runs

The device does not do HTTPS inside `loop()`. It cannot: the first TLS handshake
of a boot is the only one whose chain verification fits in the heap (47 KB
needed, 38.9 KB left afterwards - see the table below), and tearing the broker
session down does not give the block back. So an update is delivered in four
steps, two of them reboots:

1. `update/request` is journalled (NVS) with its lease and acked
   `accepted:true`. Nothing is fetched.
2. `loop()` notices the window is closed and reboots - but only once the chamber
   is quiescent, using the same `deferralReason()` gate that already refuses an
   install during a program, an autotune or a safety latch.
3. `setup()` waits up to 6 s for SNTP (a manifest is validated against
   `issuedAt`/`expiresAt`, and an unsynced clock would fail a good release), then
   fetches the manifest and streams the image **before** `mqtt.begin()`.
4. Staged -> reboot into the inactive slot -> self-test -> confirm or roll back.

A request whose fetch already failed once in the same boot does not ask for
another reboot: a reboot cannot fix a wrong release, and a reboot loop would take
the chamber down with it. The chamber comes back disarmed after any of this,
which is the standing post-reboot rule and not a cost of this design - re-arm
from the dashboard (`Riattiva`) or the panel.

#### What the device checks before writing anything

Manifest schema, target device id, chip, ECDSA P-256 / SHA-256 signature against
`RELEASE_PUBLIC_KEY_PEM` (compiled in, empty by default: with no key nothing
installs), `minVersion`, strict version monotonicity, image size and SHA-256,
and the request lease. Only then does it write the inactive slot, record the
attempt in `UpdateJournal` (NVS key `upd`), reboot, self-test, and confirm or
roll back on its own (three boot-attempt leases). There is no way to downgrade.

#### Why the OTA host is Vercel, and why the bundle anchors on an intermediate

This (pre-DSA) ESP32 cannot complete an RSA-4096 signature verification. It fails
as `X509 - Certificate verification failed` about 120 ms into the handshake,
**with 47 KB of contiguous heap free**, so it reads like a bad CA bundle or a
dead network. Measured on the board on 2026-12-08 with `pio run -e tlsprobe -t
upload` (see `firmware/src/TlsProbe.cpp`):

| anchor | chain | result |
| --- | --- | --- |
| GTS Root R1 (RSA-4096) | `*.vercel.app <- WR1 <- R1` | verify FAILED, 3/3, ~120 ms |
| GTS WR1 (RSA-2048) | same | **trusted, GET 200, 3/3** |
| GTS WE1 (ECDSA) | `unpkg.com <- WE1 <- R4` | trusted, GET 200 |
| none (`setInsecure`) | same | trusted, GET 200 |

Two separate facts are in that table, and only the board could separate them:

- An **RSA-4096 signature verification does not complete on this core at all**.
  The R1-anchored attempt returned `X509 - Certificate verification failed` in
  ~120 ms with more contiguous heap free than any passing case had. This is the
  same wall that made GitHub release assets unreachable: their Let's Encrypt
  "Generation Y" chain also terminates in an RSA-4096 root. No amount of memory
  and no bundle size fixes it.
- The RSA-2048 chain that *does* verify still needs roughly **47 KB of contiguous
  heap**, and after the first TLS handshake of a boot this board has 38.9 KB left
  for the rest of that boot. That failure reads `BIGNUM - Memory allocation
  failed` and is the reason for the fetch window below.

So `root_ca` holds three anchors, all RSA-2048 or smaller:

```text
DigiCert Global Root G2   - the EMQX broker
DigiCert Global Root CA   - the broker's alternate chain
GTS WR1                   - *.vercel.app, the OTA files
```

WR1 is an **intermediate**, not a root, and that is deliberate: mbedTLS stops
walking the chain as soon as it finds a parent in the trusted list, so pinning
the key that signs the leaf means the 4096-bit root key is never used. The cost
is a trust-boundary trade, not a security hole:

- firmware authenticity still comes only from the ECDSA manifest signature,
  verified before a byte reaches an app slot; TLS moves bytes, it does not
  authorize them;
- if Google rotates WR1, the update fetch breaks visibly (`manifest fetch
  failed`) and is recoverable over USB - it can never install the wrong thing.

`node tools/check-ca-bundle.js` fails CI if an anchor bigger than RSA-2048 is
added, because on this core that is a correctness bug, not a style choice.

Secrets the pipeline needs, in the `firmware-release` environment:
`RELEASE_SIGNING_KEY_PEM`, `VERCEL_TOKEN` (scoped to the `alleberts-projects`
team, Developer role - note that `vercel tokens create` refuses to run for a
team-owned project from the CLI, so it has to be made at vercel.com/account/tokens)
and `VERCEL_ORG_ID`
(`team_FrFZeLwhTtjaWfPDavSBEqa4`). Without the Vercel pair the deploy step fails
before publishing anything, so a release cannot quietly exist only on GitHub.

**Do not upgrade the core to get GitHub releases back.** Tried on silicon
(2026-12-05): `espressif32@9.0.0` (framework 4.40000) and `pioarduino 61.04`
both compile and flash, and both fail every TLS handshake on classic ESP32 -
including a `setInsecure()` probe - with `UNKNOWN ERROR CODE (0080) : UNKNOWN
ERROR CODE (000D)` and healthy heap. Stay on `espressif32@7.1.3`.

### Update Webapp Only

```bash
cd webapp
npm run build
cd ../tools
node build-and-deploy.js
cd ../firmware
pio run -e esp32dev -t uploadfs
```

### Update Firmware Only

```bash
cd firmware
pio run -e esp32dev -t upload
```

### Full Update

```bash
cd tools
node build-and-deploy.js
cd ../firmware
pio run -e esp32dev -t uploadfs
pio run -e esp32dev -t upload
```

---

## 📝 Maintenance

### Regular Tasks

- **Weekly**: Check sensor readings accuracy
- **Monthly**: Clean sensor, check connections
- **Quarterly**: Update firmware if new version available
- **Yearly**: Replace sensor if degraded

### Backup Configuration

Save your customized files (all of them contain credentials — keep them private):
- `.env` at the repository root (the only place values are typed)
- `firmware/include/secrets.h` (generated from `.env`; reproducible with `npm run secrets`)
- `webapp/vite.config.ts` (if modified)

Do **not** back up `firmware/include/Config.h` as a secrets file: it holds pins
and tuning only.

---

## 🆘 Getting Help

If you encounter issues:

1. Check serial monitor output
2. Review troubleshooting section
3. Check GitHub issues
4. Consult hardware documentation
5. Ask in community forums

---

**Deployment complete! Your fermentation chamber is ready to use! 🍞**

---

## Release signing key

`node tools/init-signing.js` has been run: the pair exists on the development
machine, `keys/release.pub.pem` and `firmware/include/ReleasePublicKeyData.h` are
committed, and the firmware build embeds the public half. What is **still missing**
is the deployment step, which only the repository owner can do:

1. Copy the contents of `keys/release_signing.key` into the **environment secret**
   `RELEASE_SIGNING_KEY_PEM` of `firmware-release`.
2. Add yourself as a **required reviewer** on that environment, so publishing a
   release is a second human action and not just a workflow run.
3. Back the private key up offline, then remove the local copy if you want. There is
   no recovery path other than reflashing every device by USB if it is lost, and no
   way to revoke it in the field.

Re-running `init-signing.js` is idempotent: it re-derives the public artifacts and
never regenerates the pair. `node tools/check-contract.js` fails if the committed
header and the committed `.pem` ever disagree.

## Network settings, provisioning and remote re-arm

Credentials are no longer compile-time-only. `RuntimeConfig` (NVS namespace
`net_cfg`, validated and CRC-guarded) holds SSID, WiFi password, broker, port, MQTT
user/password and the device id; the compiled `secrets.h` values are only the
fallback for an unprovisioned board. **NVS survives an app update**, which is what
makes a CI-built release installable at all: the binary carries no real credentials
on purpose, so a device that has been provisioned once keeps its network across
every future update, and one that has not opens the portal below instead of going
silent forever.

Three ways to provision, in order of convenience:

- **Setup access point.** If there is no SSID to try, or association keeps failing
  for `SETUP_AP_AFTER_MS` (120 s), the device opens `CHAMBER-SETUP-<last4>` with the
  API token as its WPA2 passphrase. Join it from a phone and open
  `http://192.168.4.1/setup`: the form posts to `POST /api/config`. The recovery AP
  closes itself as soon as the network comes back.
- **`POST /api/config`** on the LAN (needs `X-Api-Token`), read with
  `GET /api/config` — which never returns a password, only whether one is set.
- USB reflash, which should no longer be necessary for a network change.

**Remote re-arm.** After any reboot the chamber restores its targets and keeps the
outputs off until a human confirms. Three ways to confirm, now:

1. 3 s hold on the panel's master button (physical),
2. `Riattiva` in the device-served UI (LAN),
3. `{"confirm":true,"requestId":"..."}` on `chamber/<id>/rearm/request` (MQTT, so
   reachable from anywhere the broker is). The answer comes back on
   `chamber/<id>/rearm/ack` with `pending_rearm`, and the action is logged.

`confirm:true` is mandatory: an empty or replayed message does nothing. This is the
one path that turns 230 V back on, so it is deliberate by construction.


The device only installs firmware whose manifest it can verify, so the signing
key is the trust root of the whole update path. It is **not** in this repository
and no agent generated it: whoever owns the device creates it once.

```bash
# 1. create the pair, offline if you can
openssl ecparam -name prime256v1 -genkey -noout -out release_signing.key

# 2. the public half is committed - the firmware is built against it
openssl ecparam -keyform PEM -pubin -in release_signing.key -pubout \
  -out keys/release.pub.pem 2>/dev/null || \
  openssl pkey -in release_signing.key -pubout -out keys/release.pub.pem
```

Wait: the public key must be embedded in the firmware (compiled in), not read at
runtime - a key fetched from the network is exactly what an attacker would want.
`firmware/include/ReleasePublicKey.h` holds the PEM; commit it.

3. Store the private half as the `RELEASE_SIGNING_KEY_PEM` **environment
   secret** of `firmware-release`, and add a required reviewer to that
   environment. Publishing then needs a human twice: to run the workflow and to
   approve the environment.
4. If the private key is ever exposed, the recovery is a reflash by USB with a
   new public key compiled in - there is no way to rotate a signing key over an
   update path it already authorises. Budget for that.

## Secrets, rotation and the API token

### Where secrets live

`.env` (repository root, git-ignored) is the only place where values are typed:

| Key | Used by | Notes |
|---|---|---|
| `WIFI_SSID`, `WIFI_PASSWORD` | firmware | 2.4 GHz only |
| `MQTT_BROKER_URL`, `MQTT_BROKER_PORT` | firmware | bare hostname, no scheme |
| `MQTT_USERNAME`, `MQTT_PASSWORD` | firmware | device credential |
| `API_TOKEN` | firmware | protects write endpoints |

`firmware/include/secrets.h` is **generated** from `.env`
(`cd webapp && npm run secrets`, or automatically as the first step of
`npm run deploy`). Do not edit it by hand: it is overwritten. It is git-ignored
too, and every macro is `#ifndef`-guarded so `-D` overrides still win — that is
how the `wokwi` environment injects dummy credentials.

`firmware/include/Config.h` carries empty defaults for every secret. A real
`esp32dev` build refuses to compile without an `API_TOKEN` (it stops on `#error`),
so a checkout with neither `.env` nor `secrets.h` cannot produce flashable
firmware. Only the `wokwi` environment compiles without secrets, because it
injects a fixed public simulator token; CI builds exactly that environment and
scans the tree with gitleaks (`.gitleaks.toml`).

The generator refuses to write anything unless every required key is present, and
it rejects a broker URL that still contains a scheme, a port or a path.

### Rotation

The WiFi and MQTT credentials were committed to this repository (and its PRs),
so they must be treated as **compromised** and rotated. **Rotate before you
review or merge any diff that displays the old values**: a PR diff keeps them
readable forever, in the branch, in review comments and in every clone that
fetched it, so "merge now, rotate later" guarantees they stay live in public.
The rotation order is:

1. **EMQX Cloud** (the broker since 2026-12-04; the project was retired from
   HiveMQ Cloud, whose leaked credentials died with it): create a new user in
   the deployment console under Access Control → Authentication → Built-in
   database. Ideally one per client, see the ACL note below. This is the step
   that actually rotates the secret — it happens in the console, not in this
   repository.
2. Put the new values in `.env` (keep the hostname unchanged unless the cluster
   changed), then `cd webapp && npm run secrets`.
3. **WiFi**: change the passphrase on the access point and update `.env`.
4. Reflash (`pio run -e esp32dev -t upload`), then verify with
   `pio device monitor` that the device connects and prints
   `API token protection enabled`.
5. Delete the old EMQX user once the device is confirmed connected.
6. Never paste the new values into an issue, a commit message, or a chat.

### The API token

`API_TOKEN` is required by every write endpoint (`POST`/`PUT`/`DELETE`, sent as
the `X-Api-Token` header). Read endpoints (`GET /api/status`, presets, autotune
status) stay open.

- Generate one: leave `API_TOKEN` empty in `.env` and run `npm run secrets`
  (it uses `crypto.randomBytes(16)` and writes the value back into `.env`).
  `openssl rand -hex 16` works too.
- Read it back when needed: `grep '^API_TOKEN' .env`.
- Opening the device UI (`http://<device-ip>/`) asks for the token the first
  time a command is rejected with `401`; it is then kept in `localStorage`
  under `api_token`.
- The token is **not** needed on the cloud path: MQTT commands are
  authenticated by the broker.
- An empty `API_TOKEN` rejects **every** write (fail closed) and only a
  `WOKWI_SIM` build can reach that state; the firmware says so at boot. An
  `esp32dev` build without a >=32-character token does not compile at all.

### CORS is intentionally absent

The controller sends **no** `Access-Control-Allow-Origin` header. A page served
from another origin (for example the Vercel-hosted UI) therefore cannot read or
write the device API from a browser. This is deliberate: a page on the public
Internet must not be able to actuate the chamber through a browser that happens
to be on the home network.

### Which transport is used

| UI served by | Transport | Requirement |
|---|---|---|
| the device itself (`http://<device-ip>/`) | REST + WebSocket, same origin | `API_TOKEN` for commands |
| anywhere else (Vercel, HTTPS) | MQTT over WSS (`:8084/mqtt`, EMQX Cloud secure listener) | broker credentials |

The choice is made from the page origin, not from whether MQTT is configured,
so the dashboard is never hidden behind a login when the UI is served locally.

### Broker ACL for the browser credentials

The browser credentials are visible to anyone who can load the page (they are
entered in the UI and kept in `localStorage`). Create a dedicated EMQX
built-in-database user whose permissions (Access Control → Authorization) are
limited to this device's topics:

- publish: `chamber/chamber-001/set`, `chamber/chamber-001/preset/set`,
  `chamber/chamber-001/pid/set`, `chamber/chamber-001/pid/humidity/set`,
  `chamber/chamber-001/autotune/set`
- subscribe: `chamber/chamber-001/#`

That way a leaked browser credential cannot touch any other device or topic.
