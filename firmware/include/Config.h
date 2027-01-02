// Configuration file for Fermentation Chamber ESP32 Firmware
// Pin definitions, WiFi credentials, and system parameters

#ifndef CONFIG_H
#define CONFIG_H

#include <Arduino.h>

// ============================================
// Secrets (git-ignored)
// ============================================
// Real WiFi/MQTT credentials and the API token live in include/secrets.h,
// which is git-ignored and generated from .env by tools/gen-secrets.js
// (cp .env.example .env && npm run secrets). Without it every credential below
// defaults to the empty string and the firmware stays deliberately offline.
#if __has_include("secrets.h")
#include "secrets.h"
#else
#warning "firmware/include/secrets.h not found - the device will not connect (run: npm run secrets)"
#endif

// Test overrides (git-ignored, written by tools/run-tests.sh). Included before
// every tunable below so the simulation suite can compress timings without
// changing production values. Absent in normal and CI builds.
#if __has_include("test_overrides.h")
#include "test_overrides.h"
#endif

// ============================================
// WiFi Configuration
// ============================================
// Every default is EMPTY on purpose: an unset credential must be provably
// inert, not a half-configured attempt. NetworkLink::connect() refuses to
// start the radio when WIFI_SSID is empty and MqttManager::update() returns
// early when MQTT_BROKER_URL is empty, so a build that forgot
// `npm run secrets` boots into a documented offline state instead of
// retrying a network named REPLACE_ME.
#ifndef WIFI_SSID
#define WIFI_SSID ""
#endif
#ifndef WIFI_PASSWORD
#define WIFI_PASSWORD ""
#endif
#ifndef WIFI_HOSTNAME
#define WIFI_HOSTNAME "fermentation-chamber"
#endif
#ifndef SETUP_AP_AFTER_MS
#define SETUP_AP_AFTER_MS 120000 // ms of failed association before the portal AP
#endif
#ifndef WIFI_TIMEOUT_MS
#define WIFI_TIMEOUT_MS 15000
#endif

// ============================================
// Time/NTP Configuration
// ============================================
#define NTP_SERVER "pool.ntp.org"
#define TZ_INFO "CET-1CEST,M3.5.0,M10.5.0/3" // Italy Timezone

// Bumped for the hardened build. The previous value stayed 1.0.4 across the
// whole hardening branch, so a flashed device reported the same version before
// and after an update: there was no way to tell from the status payload whether
// a flash had actually taken.
#define FIRMWARE_VERSION "1.1.13"

// ============================================
// MQTT Configuration (HiveMQ Cloud)
// ============================================
#ifndef MQTT_BROKER_URL
#define MQTT_BROKER_URL ""
#endif
#ifndef MQTT_BROKER_PORT
#define MQTT_BROKER_PORT 8883
#endif
#ifndef MQTT_USERNAME
#define MQTT_USERNAME ""
#endif
#ifndef MQTT_PASSWORD
#define MQTT_PASSWORD ""
#endif
#define DEVICE_ID "chamber-001"
#define MQTT_STATUS_INTERVAL 5000 // ms - Synced with SENSOR_READ_INTERVAL

// ============================================
// Hardware Pin Definitions
// ============================================
// I2C pins for SHT40 sensor
#define I2C_SDA 21
#define I2C_SCL 22

// Actuator control pins
#define PIN_SSR_HEATER 26           // SSR for 230V heating element
#define PIN_MOSFET_HUMIDIFIER 25    // MOSFET for 5V humidifier
#define HUMIDIFIER_ACTIVE_LOW false // Set to true if module is Active Low

// Status LED (optional)
#define PIN_STATUS_LED 2 // Moved from GPIO2 (used by display DC)

// Display dimensions
#define DISP_WIDTH 480
#define DISP_HEIGHT 320

// ============================================
// Control Parameters
// ============================================
// Temperature control
#ifndef TEMP_SETPOINT_DEFAULT
#define TEMP_SETPOINT_DEFAULT 0.0f // °C
#endif
#ifndef TEMP_MIN
#define TEMP_MIN 15.0f
#endif
#ifndef TEMP_MAX
#define TEMP_MAX 40.0f
#endif
#ifndef TEMP_HYSTERESIS
#define TEMP_HYSTERESIS 0.5f // °C for ON/OFF control
#endif

// Energy Calculation
#define HEATER_METERS 8.0f       // Metri totali serpentina
#define HEATER_W_PER_METER 17.0f // Potenza Watt per metro
#define HEATER_TOTAL_POWER (HEATER_METERS * HEATER_W_PER_METER)
#define ENERGY_COST_KWH 0.25f // Costo medio Euro al kWh

// Humidity control
#ifndef HUMIDITY_SETPOINT_DEFAULT
#define HUMIDITY_SETPOINT_DEFAULT 0.0f // %
#endif
#ifndef HUMIDITY_MIN
#define HUMIDITY_MIN 40.0f
#endif
#ifndef HUMIDITY_MAX
#define HUMIDITY_MAX 90.0f
#endif
// HUMIDITY_HYSTERESIS was read by ControlLogic::computeHumidityControl(), a
// second humidity on/off law that nothing called: the piezo is driven by the
// duty window in HumidityControl. Both are gone.
#ifndef HUM_PI_KP
#define HUM_PI_KP 5.0f
#endif
#ifndef HUM_PI_KI
#define HUM_PI_KI 0.1f
#endif

// Humidity autotune phase durations. These were literals inside
// HumidityControl::handleAutotune(); named so the suite can compress them.
// HUM_AT_* phase timings were removed with the stub humidity autotune they
// drove: the feature reports "unsupported" instead of running them.

// PID parameters (for temperature control)
#ifndef PID_KP
#define PID_KP 2.0f
#endif
#ifndef PID_KI
#define PID_KI 0.5f
#endif
#ifndef PID_KD
#define PID_KD 1.0f
#endif
#define PID_OUTPUT_MIN 0.0f
#define PID_OUTPUT_MAX 100.0f
#define PID_SAMPLE_TIME 1000 // ms

// ============================================
// PID Autotune Configuration
// ============================================
#ifndef AUTOTUNE_SAMPLE_INTERVAL
#define AUTOTUNE_SAMPLE_INTERVAL 5000     // ms - sample every 5 seconds
#endif
#ifndef AUTOTUNE_STABILITY_TIME
#define AUTOTUNE_STABILITY_TIME 120000    // ms - 2 minutes stability check
#endif
#ifndef AUTOTUNE_STABILITY_THRESHOLD
#define AUTOTUNE_STABILITY_THRESHOLD 0.1f // °C - max variation for stability
#endif
#ifndef AUTOTUNE_STEP_DELTA
// 5 °C, was 10: the step defines how far the open-loop excursion runs from the
// operating point. The chamber works 22-30 C, and a tune wants its model where
// the loop will live; a shorter step also costs less heating time and less
// residual overshoot. FOPDT is fitted on rise slope, not step size, so the
// information lost is second-order curvature.
#define AUTOTUNE_STEP_DELTA 5.0f          // °C - target temperature rise
#endif
#ifndef AUTOTUNE_VALIDATION_TIME
// 5 minutes, was 15: the overshoot guard (AUTOTUNE_MAX_OVERSHOOT) and the
// oscillation detector act inside the window, so the check that matters is
// "does it cross the setpoint badly", and that reveals itself in the first
// minutes. 15 bought no additional protection, only waiting.
#define AUTOTUNE_VALIDATION_TIME 300000   // ms - 5 minutes validation
#endif
#ifndef AUTOTUNE_OSC_DEADBAND_C
#define AUTOTUNE_OSC_DEADBAND_C 0.15f    // °C - swing that counts as real motion
#endif
#ifndef AUTOTUNE_OSC_WINDOW_S
#define AUTOTUNE_OSC_WINDOW_S 60         // s - reversal must happen inside this
#endif
#ifndef AUTOTUNE_MAX_RATE_C_PER_MIN
#define AUTOTUNE_MAX_RATE_C_PER_MIN 8.0f // °C/min - runaway, not a strong heater
#endif
#ifndef AUTOTUNE_MIN_COOL_MS
#define AUTOTUNE_MIN_COOL_MS AUTOTUNE_SAMPLE_INTERVAL // s - divisor floor
#endif
#ifndef AUTOTUNE_DEADTIME_RATE_C_PER_MIN
#define AUTOTUNE_DEADTIME_RATE_C_PER_MIN 0.5f // °C/min that means the step landed
#endif
#ifndef AUTOTUNE_MAX_OVERSHOOT
#define AUTOTUNE_MAX_OVERSHOOT 0.5f       // °C - max acceptable overshoot
#endif
#ifndef AUTOTUNE_SAFETY_FACTOR
#define AUTOTUNE_SAFETY_FACTOR 0.7f       // Safety factor for Kp calculation
#endif
#ifndef AUTOTUNE_MAX_DURATION
// 20 minutes, was 45: with step 5 °C and validation 5 min, a chamber that has
// not committed by here is fighting its own heater, and a bounded global
// timeout is the difference between "the tune is taking long" and "the SSR is
// cycled by a stuck state machine". The host suite runs the FSM against this
// exact constant, so the budget is a tested property, not a comment.
#define AUTOTUNE_MAX_DURATION 1200000     // ms - 20 minutes max total time
#endif
#ifndef AUTOTUNE_LOG_FILE
#define AUTOTUNE_LOG_FILE "/autotune_log.csv"
#endif

// ============================================
// Safety Parameters
// ============================================
// These are *safety* bounds, not user setpoint bounds (those are TEMP_MIN/MAX
// and HUMIDITY_MIN/MAX above). Exceeding TEMP_SAFETY_MAX latches an emergency
// shutdown; going below TEMP_SAFETY_MIN only logs a warning, because a cold
// chamber must still be able to heat up. Sensor faults are caught separately
// by HardwareManager::isSensorHealthy().
#ifndef TEMP_SAFETY_MAX
#define TEMP_SAFETY_MAX 45.0f       // Emergency shutdown temperature
#endif
#ifndef TEMP_SAFETY_MIN
#define TEMP_SAFETY_MIN 10.0f       // Warning-only low-temperature threshold
#endif
#ifndef SENSOR_ERROR_THRESHOLD
#define SENSOR_ERROR_THRESHOLD 5    // Number of consecutive errors before alarm
#endif
#ifndef SENSOR_HEALTH_TIMEOUT
#define SENSOR_HEALTH_TIMEOUT 10000 // ms - wait 10s before health alarm
#endif
#ifndef WATCHDOG_TIMEOUT_MS
#define WATCHDOG_TIMEOUT_MS 30000   // Software watchdog timeout (legacy, unused)
#endif
#ifndef WATCHDOG_TIMEOUT_S
#define WATCHDOG_TIMEOUT_S 30       // Hardware task watchdog timeout (seconds)
#endif
// Emergency escape hatch: set to 0 to skip arming the task watchdog entirely.
// Use it if a blocking library ever trips the watchdog on real hardware; the
// timeout is deliberately generous (30 s) so only a real hang should trip it.
#ifndef ENABLE_TASK_WATCHDOG
#define ENABLE_TASK_WATCHDOG 1
#endif
#ifndef MAX_HEATER_ON_TIME
#define MAX_HEATER_ON_TIME 3600000 // Max continuous heater time (1 hour)
#endif
#ifndef MAX_HUMIDIFIER_ON_TIME
#define MAX_HUMIDIFIER_ON_TIME 1800000 // Max continuous humidifier time (30 min)
#endif
#ifndef MQTT_RECONNECT_BASE_MS
#define MQTT_RECONNECT_BASE_MS 10000 // first retry after a failure
#endif
#ifndef MQTT_RECONNECT_MAX_MS
#define MQTT_RECONNECT_MAX_MS 300000 // backoff ceiling (5 min)
#endif
#ifndef UPDATE_MANIFEST_URL
// %s is the device id. GitHub's /latest/download form keeps the URL stable while
// the manifest carries the version, so a release does not need a device-side
// config change. The release must be anonymously downloadable: the device has no
// GitHub credential, so a PRIVATE repository makes this whole path dead (404).
// The asset in the release MUST be named manifest-<deviceId>.json to match.
#define UPDATE_MANIFEST_URL                                                              \
  "https://fermentation-chamber-ota.vercel.app/manifest-%s.json"
#endif
#ifndef UPDATE_MIN_RSSI
// dBm. Below this the board does not even reboot to fetch an image: on the
// chamber's link (measured -62 to -75 dBm) every sustained TLS transfer died with
// BEACON_TIMEOUT ~12 s in, at ~30 kB/s, so a 1.3 MB image needs a ~45 s window the
// link is not giving it. Rebooting into that repeatedly burns the request's lease
// and takes the chamber down for nothing; refusing and saying so is recoverable,
// and the operator can bring the device closer to the router.
#define UPDATE_MIN_RSSI -75
#endif

#ifndef MQTT_REBOOT_MIN_MAXBLOCK
// Bytes of largest free block at or below which a failed broker TLS handshake is
// treated as heap starvation rather than a configuration error, and one recovery
// reboot is spent. This must sit ABOVE the highest block that still failed: measured
// on the chamber, verification died with X509 at maxblock 47092 and connected fine at
// 53236+, so the old 47000 floor named the failure value itself and never fired -
// the device sat offline retrying into the same fragmentation. 52000 is inside that
// measured gap with margin on both sides.
#define MQTT_REBOOT_MIN_MAXBLOCK 52000
#endif

#ifndef UPDATE_CHUNK_BYTES
// Bytes of image committed per boot before the update path deliberately closes its
// TLS session and asks for another boot. Tuned against measurement, not optimism:
// the chamber's link at -65 to -77 dBm sustains ~30 kB/s and dies of BEACON_TIMEOUT
// ~10-13 s after traffic starts, so one 1 296 016-byte image needs ~45 s the network
// does not give it. 320 kB fits inside that window with margin, and the tail is
// re-fetched on the next boot from a 4096-byte sector boundary, so a chunk that
// dies mid-flight loses at most one sector of work.
#define UPDATE_CHUNK_BYTES 327680
#endif

#ifndef UPDATE_MAX_RESUME_STALLS
// Consecutive boots that commit ZERO bytes before the update is abandoned. Progress
// resets the counter, so a slow but advancing download never trips it; a dead host,
// a 404 on the asset, or a link that carries nothing stops the chamber rebooting
// forever for an update that cannot happen.
#define UPDATE_MAX_RESUME_STALLS 8
#endif

#ifndef UPDATE_LEASE_SECONDS
#define UPDATE_LEASE_SECONDS 1800 // s - how long a request stays honoured
#endif
#ifndef UPDATE_POLL_INTERVAL_MS
#define UPDATE_POLL_INTERVAL_MS 3600000 // ms - read-only availability check (1 h)
#endif
#ifndef UPDATE_CHIP_ID
#define UPDATE_CHIP_ID "esp32" // must match the manifest's chip field
#endif
#ifndef PRESET_MAX_COUNT
#define PRESET_MAX_COUNT 12 // hard ceiling; the 4 KB document cannot hold more
#endif
#ifndef LITTLEFS_FORMAT_ON_FAIL
// A field unit must not wipe presets, the running program and the log because a
// mount failed once. Set to 1 only when re-provisioning a bench board.
#define LITTLEFS_FORMAT_ON_FAIL 0
#endif
#ifndef WS_MAX_CLIENTS
#define WS_MAX_CLIENTS 4 // concurrent socket slots
#endif
#ifndef SAFETY_INTERVAL_MS
#define SAFETY_INTERVAL_MS 1000 // ms - safety supervisor evaluation cadence (1 Hz)
#endif
#ifndef SAFETY_LOG_INTERVAL_MS
#define SAFETY_LOG_INTERVAL_MS 60000 // ms - per-class fault-log throttle (60 s)
#endif

// ============================================
// Actuator stage (LoopController / TemporalPwm)
// ============================================
// One control law drives both loops; only the numbers differ. The thermal
// window is slow (2 min) because the chamber's own time constant is minutes,
// and the minimum pulse keeps the SSR from short-cycling. The humidity window
// is the piezo's own 10 s, with the 500 ms minimum pulse the atomizer needs to
// move water at all.
#ifndef TEMP_PWM_WINDOW_MS
#define TEMP_PWM_WINDOW_MS 60000 // ms - 1 min duty window (bounds overshoot)
#endif
#ifndef TEMP_MIN_ON_MS
#define TEMP_MIN_ON_MS 5000 // ms - shortest heater pulse worth making
#endif
#ifndef TEMP_MIN_OFF_MS
#define TEMP_MIN_OFF_MS 5000 // ms - shortest rest between heater pulses
#endif
#ifndef HUM_PWM_WINDOW_MS
#define HUM_PWM_WINDOW_MS 10000 // ms - piezo duty window
#endif
#ifndef HUM_MIN_ON_MS
#define HUM_MIN_ON_MS 500 // ms - below this the piezo atomizes nothing
#endif
#ifndef HUM_MIN_OFF_MS
#define HUM_MIN_OFF_MS 500 // ms
#endif
#ifndef HUM_DEADBAND_PCT
#define HUM_DEADBAND_PCT 1.0f // %RH inside which the loop coasts
#endif

// Sliding-window runtime guard. ON time is accumulated over this window rather
// than measured as "since the last rising edge", so a duty-cycled actuator can
// no longer reset its own watchdog by toggling.
// The limit is a fraction of each actuator's own window, because duty cycling
// means "ON time since the last rising edge" no longer measures anything: a
// piezo at 90 % duty resets its own 30 minute watchdog every 10 s.
#ifndef RUNTIME_GUARD_BUCKETS
#define RUNTIME_GUARD_BUCKETS 8 // sliding-window resolution
#endif
#ifndef HEATER_ON_LIMIT_PCT
#define HEATER_ON_LIMIT_PCT 90 // % of MAX_HEATER_ON_TIME that may be ON
#endif
#ifndef HUMIDIFIER_ON_LIMIT_PCT
#define HUMIDIFIER_ON_LIMIT_PCT 50 // % of MAX_HUMIDIFIER_ON_TIME that may be ON
#endif

// ============================================
// API authentication
// ============================================
// Shared secret required by EVERY write endpoint (X-Api-Token header). It
// normally lives in include/secrets.h (git-ignored, generated from .env by
// tools/gen-secrets.js: `npm run secrets`) or is passed as a -DAPI_TOKEN
// build flag.
//
// FAIL CLOSED: a real build refuses to compile unless API_TOKEN is defined
// and at least 32 characters long. There is deliberately no escape macro -
// an accidentally missing secret must never silently expose writes on a LAN.
// [env:wokwi] injects a fixed public simulator constant; a WOKWI_SIM build
// without any token still compiles, but then every write is rejected at
// runtime and a loud boot warning is printed. tokenMatches() never matches an
// empty token and isAuthorized() returns false whenever API_TOKEN is empty.
#if !defined(WOKWI_SIM) && !defined(API_TOKEN)
#error "API_TOKEN must be a >=32-char secret (run: npm run secrets)"
#endif
#if !defined(WOKWI_SIM) && defined(API_TOKEN)
// sizeof() counts the terminating NUL, so 33 is "at least 32 characters".
static_assert(sizeof(API_TOKEN) >= 33,
              "API_TOKEN must be a >=32-char secret (run: npm run secrets)");
#endif
#ifndef API_TOKEN
// Reached only in WOKWI_SIM builds without a token; then every write is
// rejected at runtime (isAuthorized()==false) and the boot warning prints.
#define API_TOKEN ""
#endif

// Per-IP brute-force lockout on write auth. After AUTH_MAX_FAILS consecutive
// 401s from one IP the IP is refused with 429 for AUTH_LOCKOUT_MS ms; a
// successful auth resets that IP's counter. Table size is fixed in WebSrv.
#ifndef AUTH_MAX_FAILS
#define AUTH_MAX_FAILS 10
#endif
#ifndef AUTH_LOCKOUT_MS
#define AUTH_LOCKOUT_MS 60000
#endif

// ============================================
// Timing Parameters
// ============================================
#ifndef SENSOR_READ_INTERVAL
#define SENSOR_READ_INTERVAL 5000    // ms - how often to read sensor
#endif
#ifndef CONTROL_UPDATE_INTERVAL
#define CONTROL_UPDATE_INTERVAL 1000 // ms - how often to update control
#endif
#ifndef WS_BROADCAST_INTERVAL
#define WS_BROADCAST_INTERVAL 1000   // ms - WebSocket update frequency
#endif
#ifndef STATUS_LED_BLINK_INTERVAL
#define STATUS_LED_BLINK_INTERVAL 500 // ms
#endif

// ============================================
// Web Server Configuration
// ============================================
#define WEB_SERVER_PORT 80
#define WS_MAX_CLIENTS 4
#define API_RESPONSE_TIMEOUT 5000 // ms

// ============================================
// System Configuration
// ============================================
#define SERIAL_BAUD_RATE 115200
#define ENABLE_DEBUG_LOGS true // Set to false for production

// Debug logging macro
#if ENABLE_DEBUG_LOGS
#define DEBUG_PRINT(x) Serial.print(x)
#define DEBUG_PRINTLN(x) Serial.println(x)
#define DEBUG_PRINTF(...) Serial.printf(__VA_ARGS__)
#else
#define DEBUG_PRINT(x)
#define DEBUG_PRINTLN(x)
#define DEBUG_PRINTF(fmt, ...)
#endif

#endif // CONFIG_H
