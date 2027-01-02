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

#### When the fetch actually runs, and why a request reboots the chamber

HTTPS on this board is a one-shot resource, and the numbers are from the device:

| moment | free heap | largest free block | can a TLS handshake run? |
| --- | --- | --- | --- |
| boot, before any TLS | ~100 KB | 57-59 KB | yes |
| while a session is open | ~54 KB | 38.9 KB | no |
| after the session is closed | ~99 KB | 40-51 KB | it fits, barely, once |
| same, with the 4 KB Updater page buffer held | ~94 KB | 53 KB | no (`manifest GET=-1`) |

Three consequences, each of them measured after being guessed wrong:

1. **One session carries both files.** `fetchManifest()` leaves the TLS connection
   open and the image is requested over it (`Connection: keep-alive`), because a
   second handshake on the fragmented heap fails X509. Reusing the session streamed
   all 1 296 080 bytes without a new handshake.
2. **`Update.begin()` is not used at all.** The arduino Updater mallocs a 4096-byte
   page buffer; that allocation is unavailable while a session is alive
   (`malloc(4096) == NULL` although the allocator reports a 38.9 KB largest free
   block, while `malloc(2048)` succeeds), and taking it *before* the handshake
   starves the handshake instead. The two do not coexist in this DRAM. The
   transport therefore writes with `esp_ota_begin`/`esp_ota_write`/`esp_ota_end`
   directly: a few hundred bytes, no page buffer, no race.
3. **A request that arrives while a session exists reboots the device.** `loop()`
   never does HTTPS. `update/request` is journalled (NVS) with its lease and acked
   `accepted:true`; `loop()` then reboots once the chamber is quiescent (the same
   `deferralReason()` gate that refuses an install during a program, an autotune or
   a safety latch), and `setup()` fetches and stages **before** `mqtt.begin()`.
   Two reboots per update; the chamber is disarmed afterwards either way, which is
   the standing post-reboot rule, not a cost of this design.

4. **`STAGED` must be left behind deliberately.** It existed only as a state until
   2026-12-28: `update()` returned early for any state that was not PENDING or
   DEFERRED, so a fully downloaded, signature-verified, digest-verified image sat
   in the inactive slot with otadata pointing at it while the device kept booting
   the old firmware and the dashboard read "slot written, reboot pending" forever.
   Now the next `loop()` moves `STAGED -> REBOOTING` once the chamber is quiescent
   (`applyBlocked()`: emergency, program, autotune) and reboots. That gate is
   deliberately NOT keyed on the lease - the bytes are already verified and the
   slot already selected, so an expiring timer must not strand them. The first boot
   of the new image maps `REBOOTING -> CONFIRMING` *before* the self-test, so a
   crash or watchdog reset inside the test is charged against the boot budget
   instead of looking clean; then `SUCCEEDED` or `ROLLED_BACK`.
5. **The reboot brake is per requestId, not per boot.** A request that already
   failed a fetch does not earn a second reboot (a reboot cannot fix a wrong
   release, and without that brake a 404 would reboot-loop the chamber). Keying it
   to the boot was tonight's bug: after one attempt died on a transient radio drop,
   every later request parked as DEFERRED behind a live 30-minute lease - nine
   consecutive `lease vivo di un'altra richiesta` refusals - and the update could
   not be retried at all. A new `update/request` is a new human decision and gets a
   new reboot.

6. **A journal restored mid-transfer is reconciled, not obeyed.** `DOWNLOADING`
   and `VERIFYING` describe a live transfer; after a reset there is no socket, no
   TLS session and no partial write anyone will finish. Left alone that state owns
   the lease, and every later request is refused for the whole TTL - reached by
   accident when a USB flash landed 2 s into a download: thirteen refusals in one
   second, `state=3`, update machine dead for 30 minutes. `update()` now fails such
   a journal (`reset during download`), releases the lease, and accepts a new
   request immediately. A power cut during an update is an ordinary event for a
   device on a household socket, so this is not a corner case.

Two clock rules, both from the same night: `setup()` waits up to 25 s for SNTP
before using its window (6 s was not enough - `epoch=10` was observed twice, the
window was skipped and the request just parked), and `loop()` will not reboot for a
fetch while the clock is still invalid, because a reboot whose boot cannot see the
clock skips the window and asks for the same reboot again.

`UpdateJournal::kMinValidEpoch` (2023-11-14) is the single floor for "this device
has a clock". An ESP32 before SNTP reads seconds since boot (`epoch=13` was
observed), so a lease taken then expires the moment the real time arrives: the
request was acked and then cancelled itself after the reboot it had caused. Such a
request is now **refused** with `clock not synced yet` instead of being accepted.

`UPDATE_MIN_RSSI` (-75 dBm) blocks the *reboot* on a signal too weak to carry the
image: the fetch cannot be resumed, and burning a lease plus two reboots on a
link that drops 12 s in is worse than waiting.

#### The image digest is actually checked

The manifest's `sha256` field used to be parsed, format-validated and then never
compared with the downloaded bytes - while the failure string claimed "sha256
mismatch". The transport now computes SHA-256 over exactly the bytes handed to
`esp_ota_write` (the 4-byte flash padding is excluded) and **the manager** compares
it against the signed manifest before anything is made bootable:

```
endImage()        flush partial block, esp_ota_end, report the digest
digestsMatch()    64 hex nibbles, case-insensitive, no early exit
markBootable()    esp_ota_set_boot_partition  <-- only on a match
```

`esp_ota_set_boot_partition` is never reached for an image that does not hash to
what the signed manifest promised, so the bytes may sit in the inactive slot and
cannot boot. Four host tests cover it (`update_boots_only_after_a_matching_digest`,
`update_refuses_to_boot_a_slot_whose_digest_differs`,
`update_never_bootable_when_the_digest_cannot_be_read`,
`digest_compare_is_case_insensitive_and_exact_length`).

#### How a 1.3 MB image crosses a 12-second link

The update path is chunked across boots, because on this board two hard limits meet:

- **one TLS handshake per boot** (see the memory table above: after the first
  session the largest free block drops to 38.9 KB and a second handshake fails), and
- **~10-13 s of sustained radio** before `BEACON_TIMEOUT` at -65 to -77 dBm, which at
  ~30 kB/s is roughly 300-400 KB.

A 1 296 016-byte image needs ~45 s, so no single boot can carry it. Each boot instead:

1. reads the journal: offset, stall count and the **cached signed manifest** (a
   resumed boot cannot re-fetch it without spending the handshake it needs for data),
2. opens one `Range: bytes=<offset>-<offset+UPDATE_CHUNK_BYTES-1>` request on the
   session the manifest already owns,
3. stages bytes in a 4096-byte buffer and writes **whole sectors** with
   `esp_partition_erase_range` + `esp_partition_write`, erasing each sector
   immediately before writing it, so re-fetching a sector is a rewrite and never a
   mix of two images,
4. persists `imageOffset` only at a **sector boundary** - anything still in the
   partial sector dies with the reboot and is simply re-fetched,
5. closes the stream and asks for another boot, until the byte count is complete.

Then, once: the tail sector is padded with 0xFF (outside the declared length, so it
never enters the hash), the slot is **read back** and hashed in flash, the digest is
compared with the signed manifest, and only then `esp_ota_set_boot_partition`. A
partial slot is never bootable, so an interrupted update can be resumed, retried or
abandoned without any risk of booting half an image.

Guards that exist because of measured failures, not theory:

- `UPDATE_CHUNK_BYTES` (327680) is the per-boot budget: the session is closed on
  purpose rather than waiting for the radio to kill it mid-sector.
- `UPDATE_MAX_RESUME_STALLS` (4) counts boots that committed **zero** bytes. Any
  progress resets it, so a slow-but-moving download is never abandoned, while a dead
  host or a 404 asset cannot reboot the chamber forever.
- A resumed request answered with HTTP 200 (Range ignored) is **refused**, not spliced:
  bytes from the start written at an offset further along would produce an image that
  is neither the old prefix nor the new release.
- The manifest is cached only after the signature check, and a different `releaseId`
  clears the offset - a new release can never resume on top of the previous one's
  bytes (a bug the host suite caught while this section was being written).

Compression was evaluated and rejected: 37% at best, and the inflate state (~15 KB)
cannot be allocated next to a TLS session on a board where even a 4 KB block fails.
Chunking costs nothing in RAM and is strictly more robust, because it survives the
link dying at any byte.

#### Progress and reboot telemetry (since 1.1.13)

`update/status` now carries `image_offset`, `image_size` and `stall_count`: the
chunked download is a number on the dashboard, not a spinner. `image_size` is 0 on
a boot that never validated a manifest (e.g. the window was skipped for lack of a
clock) - the UI must not divide by it, and does not. `status` carries
`reset_reason` (string: `poweron`, `sw_cpu`, `panic`, `task_wdt`, `brownout`, ...)
and `reboot_count` (NVS `sys` namespace; 0 if NVS is unwritable, which is itself
the finding). The autotune-start crash of 2027-01-02 reboots invisible-from-network
is exactly what this closes: the next such event names itself in one broker read.

#### USB flash silently keeps booting the OLD slot (otadata offset trap)

`partitions_ota.csv` starts `nvs` at 0x9000 with size 0x4000, which places **otadata
at 0xD000**, but PlatformIO's uploader writes `boot_app0.bin` at the hardcoded
**0xE000** - which is the second copy of this table's otadata, not the first. Result,
measured the hard way: `pio run -t upload` reported SUCCESS, wrote a perfectly valid
new image to `ota_0`, and the board kept booting the stale `ota_1`, because copy 1 at
0xD000 (still pointing at ota_1 with a higher seq) wins. After any USB flash that must
change the boot slot, write the boot decision where this table says it lives:

```
python -m esptool --chip esp32 -p /dev/ttyUSB0 write_flash 0xd000 \
  ~/.platformio/packages/framework-arduinoespressif32/tools/partitions/boot_app0.bin
```

The device's own `esp_ota_set_boot_partition()` is unaffected - it resolves the offset
from the table - which is exactly why the OTA path switches slots reliably while the
USB path appeared not to. The durable fix is to move `nvs` to 0x5000 so otadata lands
at 0xe000 where the tooling assumes it; that shifts both app partitions and every
hardcoded offset in `merge_firmware.py`, the Wokwi chip setup and this document, so it
must be one deliberate change, not a drive-by.

#### Radio quality is the current limit

With the software path proven end to end, the failures left are the link: the
chamber's association drops with `BEACON_TIMEOUT` 12-22 s into a sustained
download at ~6 kB/s (RSSI -65 to -72 dBm on this ISP hub). That is physical -
supply and position, not code. The device reports it honestly now
(`download interrupted`, `link closed at N/1296080 bytes`) rather than
after two minutes of empty reads.

#### Why the OTA host is Vercel, and why the bundle anchors on an intermediate

Two independent constraints live in `root_ca`, both measured with
`pio run -e tlsprobe -t upload` (see `firmware/src/TlsProbe.cpp`):

| anchor | chain | result on the board |
| --- | --- | --- |
| GTS Root R1 (RSA-4096) | `*.vercel.app <- WR1 <- R1` | `X509 - Certificate verification failed`, ~120 ms |
| GTS WR1 (RSA-2048) | same leaf, same server | trusted, `GET 200` |
| Amazon Root CA 1 (RSA-2048) | `s3.amazonaws.com <- M01 <- CA1` | trusted, `GET 307` |
| GTS WE1 (ECDSA) | `unpkg.com <- WE1 <- R4` | trusted, `GET 200` |

1. **An RSA-4096 signature verification never completes on this core.** Not a
   memory question: the R1-anchored attempt failed with more contiguous heap free
   than every passing case had. This is the same wall that made GitHub release
   assets unreachable - their Let's Encrypt "Generation Y" chain also terminates in
   an RSA-4096 root - and no bundle size or core pin fixes it. Hence WR1: mbedTLS
   stops walking the chain as soon as it finds a parent in the trusted list, so
   pinning the RSA-2048 intermediate that actually signs the leaf means the
   4096-bit root key is never used.
2. **Few anchors, because each one is parsed and held for the whole handshake.**
   The bundle is two certificates, not three: `DigiCert Global Root G2` (the EMQX
   broker: leaf <- Encrypt Everywhere DV TLS CA - G2 <- Global Root G2) and
   `GTS WR1` (`*.vercel.app`). Dropping `DigiCert Global Root CA` is what turned
   `-16 BIGNUM - Memory allocation failed` into a verified handshake. If EMQX ever
   serves its alternate DigiCert chain, that handshake fails loudly - no telemetry,
   no remote re-arm - and the anchor goes back.

`node tools/check-ca-bundle.js` runs in CI and rejects any anchor above RSA-2048,
because on this core that is a correctness bug rather than a style question.

Pinning an intermediate is a stated trade, not a hole: firmware authenticity comes
from the ECDSA manifest signature (checked before anything is written to a slot) and
now from the image digest (below); TLS only moves bytes. If Google rotates WR1 the
update fetch breaks visibly and is recoverable over USB - it can never install the
wrong thing. WR1 is valid to 2029.

The host itself is `https://fermentation-chamber-ota.vercel.app`, deployed by the
release workflow as `manifest-<deviceId>.json` + `firmware-<deviceId>.bin`.
`UPDATE_MANIFEST_URL` in `Config.h` points at it. The Vercel **app domain** is what
matters: `vercel.com` serves a Let's Encrypt chain, `*.vercel.app` serves GTS.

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

**The admin token is provisioned too.** `API_TOKEN` authorizes every write to the
local API *and* is the WPA2 passphrase of `CHAMBER-SETUP-<last4>`, so it lives in
`net_cfg` like the other credentials: `netconf.apiToken()` prefers NVS and falls back
to the compiled macro. This is not cosmetic. `tools/gen-secrets.js --ephemeral` gives
CI a random token by design, so without the NVS layer the first GitHub-built release
would rewrite the recovery passphrase of every installed device to a string nobody
recorded - a device that keeps working perfectly until the day its network wobbles
and there is no way back in except driving there with a cable.

A device provisioned before that field existed has no stored token, so check it once
per device:

```bash
TOKEN=*** -c "
import re; print(re.search(r'API_TOKEN\\s+\"([^\"]*)\"', open('firmware/include/secrets.h').read()).group(1))")
curl -s -H "X-Api-Token: $TOKEN" http://<device-ip>/api/config | grep -o '"api_token_set":[a-z]*'
# false -> store it (write-only field, never returned by any read endpoint):
curl -s -X POST -H "Content-Type: application/json" -H "X-Api-Token: $TOKEN" \
     -d "{\"apiToken\":\"$TOKEN\"}" http://<device-ip>/api/config
```

`api_token_set: true` means the value is in NVS and survives every future update.
The field is rotatable and deliberately **not clearable** through the API: clearing
it would fall back to whatever the installed binary was compiled with, which is the
failure this exists to remove. Verified on the chamber by flashing a build whose
compiled token was a random throwaway: writes still authorized with the stored token
(HTTP 200) and the throwaway one was rejected (HTTP 401).

One client note: `POST /api/config` answers **501** to a body sent without
`Content-Length` (e.g. Node's bare `http.request` with `write()`), because the body
assembler refuses streams whose total length is unknown rather than guessing. Send a
normal `curl -d`/`fetch` string body.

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
