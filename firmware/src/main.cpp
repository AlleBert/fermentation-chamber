// Main Firmware Entry Point
// Fermentation Chamber Control System - ESP32

#include "APIHandler.h"
#include "BootReporter.h"
#include "BootView.h"
#include "Config.h"
#include "ControlLogic.h"
#include "DisplayManager.h"
#include "HardwareManager.h"
#include "MqttManager.h"
#include "NetworkLink.h"
#include "RuntimeConfig.h"
#include "FirmwareUpdateManager.h"
#include "FirmwareUpdateTransport.h"
#ifdef TLS_PROBE_TEST
#include "TlsProbe.h"
#endif
#include "UpdateJournal.h"
#include <time.h>

#ifdef ARDUINO_ARCH_ESP32
#include <esp_ota_ops.h>
#include <esp_partition.h>
#endif
#include "PIDAutotune.h"
#include "TelemetryGuard.h"
#include "SafetyManager.h"
#include "WebSrv.h"
#include <Arduino.h>
#include <LittleFS.h>
#include <esp_task_wdt.h>


// Global component instances
HardwareManager hardware;
ControlLogic control;
SafetyManager safety;
NetworkLink network;
APIHandler api(&hardware, &control, &safety);
WebServerManager webServer(&network, &api);
MqttManager mqtt(&control, &hardware, &api, &safety);
DisplayManager display;
PIDAutotune autotune;

// System state
float currentTemperature = 0.0f;
float currentHumidity = 0.0f;
bool heaterOutput = false;
bool humidifierOutput = false;
bool systemOperational = false;
bool fsMounted = false;
bool fsFormatted = false;
// Raised by the API sync callback (any task), consumed in loop().
volatile bool syncRequested = false;
UpdateJournal updateJournal;
FirmwareUpdateManager updateManager;
// Last safety verdict from safety.tick(); persists between loops (tick
// self-throttles to 1 Hz and returns its last computed result when skipped).
bool safetyOk = true;

void setup() {
  // Initialize serial communication
  Serial.begin(SERIAL_BAUD_RATE);
  delay(1000);
#ifdef ARDUINO_ARCH_ESP32
  // One line, and it is the difference between "the board rebooted" and
  // "the board rebooted because the loop task stack overflowed". Every
  // field mystery reboot starts by reading this back. Since 1.1.13 the same
  // truth reaches the broker (status.reset_reason / status.reboot_count), not
  // just whoever held a serial cable: the autotune-start reboot of 2027-01-02
  // was invisible for exactly this reason.
  bootReporter.begin();
  DEBUG_PRINTF("[BOOT] reset reason: %s (boot #%lu)\n", bootReporter.reason(),
               (unsigned long)bootReporter.count());
#endif

  // Initialize LittleFS for logging and data
  // LittleFS.begin(true) formatted the partition whenever a mount failed: the
  // presets, the running program and the autotune log were gone, and the only
  // trace was one serial line nobody was watching. Formatting is now opt-in at
  // build time, and the outcome is reported.
  fsMounted = LittleFS.begin(LITTLEFS_FORMAT_ON_FAIL != 0);
#if LITTLEFS_FORMAT_ON_FAIL
  fsFormatted = !LittleFS.exists("/.provisioned");
#endif
  if (!fsMounted) {
    Serial.println("ERROR: LittleFS mount failed - NOT formatting; presets and "
                   "program left untouched");
  } else if (fsFormatted) {
    Serial.println("WARNING: LittleFS was formatted - all stored data is gone");
  } else {
    Serial.println("LittleFS mounted successfully");
  }
  api.setFsStatus(fsMounted, fsFormatted);

  DEBUG_PRINTLN("\n\n========================================");
  DEBUG_PRINTLN("  Fermentation Chamber Control System");
  DEBUG_PRINTLN("  ESP32 Firmware v1.0");
  DEBUG_PRINTLN("========================================\n");

  netconf.begin();

  // Initialize hardware
  DEBUG_PRINTLN("Step 1/5: Initializing hardware...");
  if (!hardware.begin()) {
    DEBUG_PRINTLN(
        "WARNING: Hardware initialization failed! (Continuing anyway)");
  }

  // Seed the loop's view from begin()'s test read. readSensor() bypasses its
  // rate limiter only on the first call, and begin() already consumed it, so
  // the first loop() iterations can be skipped while isSensorHealthy() is
  // already true. Without this the control loop would act on the 0.0 C
  // placeholder for up to SENSOR_READ_INTERVAL.
  currentTemperature = hardware.getLastTemperature();
  currentHumidity = hardware.getLastHumidity();

  // Initialize Display
  DEBUG_PRINTLN("Step 2/5: Initializing display...");
  display.begin();
  BootView::show(display.getTft());
  BootView::setProgress(10, "Avvio display...");

  // Initialize control logic
  DEBUG_PRINTLN("Step 3/5: Initializing control logic...");
  BootView::setProgress(30, "Logica di controllo...");
  control.begin();

#ifdef WOKWI_SIM
  // The simulator has no panel to press and no reachable HTTP port, so the
  // scenarios would all see a permanently disarmed chamber. This is compiled
  // only for the wokwi environment; a real build keeps the human gate.
  control.confirmRearm();
  DEBUG_PRINTLN("[TEST] auto re-arm (simulation build only)");
#endif

  // Initialize safety manager
  DEBUG_PRINTLN("Step 4/5: Initializing safety manager...");
  BootView::setProgress(50, "Sicurezza e Watchdog...");
  safety.begin();

  // Initialize web server
  DEBUG_PRINTLN("Step 5/5: Initializing web server...");
  if (!webServer.begin()) {
    DEBUG_PRINTLN("WARNING: Web server initialization failed!");
    DEBUG_PRINTLN("System will continue without web interface.");
  }
  BootView::setProgress(80, "Server Web...");

  // The journal must be loaded BEFORE the broker connects: reconnect() publishes
  // the retained update/status, and an unloaded journal would announce idle.
  // ---------------- update path ----------------
  char manifestUrl[256];
  snprintf(manifestUrl, sizeof(manifestUrl), UPDATE_MANIFEST_URL,
           netconf.deviceId());
  updateManager.begin(&updateJournal, &control, &safety,
                      createUpdateTransport(manifestUrl),
                      verifyReleaseSignature, nullptr);
  updateJournal.load();

  // Coming up in REBOOTING means this is the first boot of a freshly staged
  // image: mark it unconfirmed BEFORE the self-test, so a crash in the test (or a
  // watchdog reset on a bad image) is charged against the boot budget on the next
  // boot rather than looking like a clean one.
  if (updateJournal.state() == UpdateState::REBOOTING) {
    updateJournal.transition(UpdateState::CONFIRMING, updateJournal.releaseId(),
                             "first boot of the staged image");
    DEBUG_PRINTF("[UPDATE] booting unconfirmed release %s\n",
                 updateJournal.releaseId());
  }
  // Coming back up inside CONFIRMING means the previous boot staged an image.
  // Self-test first; on failure, roll the boot partition back and reboot.
  if (updateJournal.state() == UpdateState::CONFIRMING) {
#ifdef ARDUINO_ARCH_ESP32
    if (!updateManager.resumeAfterReboot()) {
      DEBUG_PRINTLN("[UPDATE] self-test failed - rolling back to the previous image");
      // Roll back only into a partition that is not the one currently booting:
      // with otadata empty, esp_ota_get_next_update_partition(nullptr) can answer
      // with the running slot, and that "rollback" reboots into the same broken
      // image while the boot-attempt budget quietly counts down to nothing.
      const esp_partition_t *running = esp_ota_get_running_partition();
      const esp_partition_t *next = esp_ota_get_next_update_partition(running);
      if (next != nullptr && next != running &&
          esp_ota_set_boot_partition(next) == ESP_OK) {
        delay(200);
        ESP.restart();
      }
    }
#else
    updateManager.resumeAfterReboot();
#endif
  }
#ifdef TLS_PROBE_TEST
  // Diagnostic env: this never returns, so the broker is never contacted and no
  // actuator can be energized by a probe build.
  runTlsProbe();
#endif
  // ---------------- the clean TLS window ----------------
  // setup() is the only place this boot can afford an HTTPS fetch, and it is
  // also the only place it has a chance to: measured on the board, the OTA
  // host's chain needs ~47 KB of contiguous heap to verify and the first TLS
  // session of a boot leaves 38.9 KB permanently. That is why a request that
  // arrives later is carried here by a reboot instead of being attempted in
  // loop(). See docs/DEPLOYMENT.md and env:tlsprobe for the numbers.
  //
  // The clock first: a manifest is validated against issuedAt/expiresAt, and an
  // unsynced SNTP would fail a perfectly good release (and release the lease,
  // which is the difference between "retry me" and "give up").
  // DOWNLOADING joins the wait for the same reason PENDING and DEFERRED have it:
  // this is a job that needs the clock to be judged correctly. Without it a boot
  // that resumes a chunked download judged its own lease with epoch=10 (see
  // FirmwareUpdateManager::update) - the "download not resumable" failure of
  // 2027-01-02 was that verdict.
  if (updateManager.state() == UpdateState::PENDING ||
      updateManager.state() == UpdateState::DEFERRED ||
      updateManager.state() == UpdateState::DOWNLOADING) {
    // 45 s, was 25. Measured on the chamber 2027-01-02: SNTP started landing at
    // 30-45 s, the 25 s wait expired on every boot, the loop then rebooted as soon
    // as the clock DID arrive - and the cycle never converged (online ~40 s,
    // offline ~25 s, indefinitely): a livelock where every boot reboots to get a
    // window and every window dies waiting for a clock that lands just after it.
    // 45 s covers the observed arrivals; the chamber is disarmed during a reboot
    // cycle anyway, and this wait only happens when an update is pending.
    const unsigned long t0 = millis();
    while (!UpdateJournal::clockIsValid((uint32_t)time(nullptr)) &&
           millis() - t0 < 45000) {
      network.update();  // SNTP completes on the WiFi task; service it
      delay(100);
    }
    if (!UpdateJournal::clockIsValid((uint32_t)time(nullptr))) {
      DEBUG_PRINTLN("[UPD] no clock in the boot window - keeping the request");
      // A skipped window must not be free. The manager's stall budget only sees
      // boots whose fetch RAN; a boot that never reached the fetch because SNTP
      // was dead charged nothing, so a network with slow NTP could cycle the
      // chamber for the whole lease without ever deciding anything. Charge it one
      // zero-progress boot: after UPDATE_MAX_RESUME_STALLS of them the job fails
      // loudly ("no clock at fetch time") instead of livelocking quietly.
      if (updateJournal.bumpResumeStall() >= UPDATE_MAX_RESUME_STALLS)
        updateJournal.transition(UpdateState::FAILED, updateJournal.releaseId(),
                                 "no clock at fetch time");
    }

    // Clock is not the only thing that has to be up. One attempt failed in 0 ms
    // (GET=-1 in the same second as the open): the window had opened ~4 s after
    // association, when DNS resolution was still dead, and that burned the boot's
    // one TLS session for nothing. Resolve the manifest host before spending it -
    // the same lookup HTTPClient would do, done where a failure costs nothing.
    if (UpdateJournal::clockIsValid((uint32_t)time(nullptr))) {
      char host[128] = {0};
      {
        char url[256];
        snprintf(url, sizeof(url), UPDATE_MANIFEST_URL, netconf.deviceId());
        const char *scheme = strstr(url, "://");
        const char *rest = (scheme != nullptr) ? scheme + 3 : url;
        const char *slash = strchr(rest, '/');
        snprintf(host, sizeof(host), "%.*s",
                 (int)((slash != nullptr ? (size_t)(slash - rest) : strlen(rest))),
                 rest);
      }
      IPAddress addr;
      const unsigned long dnsStart = millis();
      while (!WiFi.isConnected() || !WiFi.hostByName(host, addr)) {
        network.update();
        if (millis() - dnsStart > 10000) {
          DEBUG_PRINTF("[UPD] %s not resolvable in the boot window\n", host);
          break;
        }
        delay(200);
      }
      if (WiFi.isConnected() && WiFi.hostByName(host, addr))
        DEBUG_PRINTF("[UPD] network ready: %s -> %s\n", host,
                     addr.toString().c_str());
    }
  }
  if (UpdateJournal::clockIsValid((uint32_t)time(nullptr))) {
    // The UI server is deliberately NOT stopped to free heap for the handshake:
    // measured on the board, server.up maxblock=59380, server.down
    // maxblock=59380 - AsyncTCP holds nothing worth having. Killing it would cost
    // the local panel's HTTP API for the duration of the update and buy 124 bytes.
    updateManager.update(millis(), (uint32_t)time(nullptr));
  }

  // Initialize MQTT
  mqtt.begin();

  // Initialize PID Autotune
  autotune.begin();

#ifdef TEST_START_PID_AUTOTUNE
  DEBUG_PRINTLN("[TEST] starting thermal autotune");
  autotune.startAutotune();
#endif

  BootView::setProgress(100, "Sistema Pronto!");
  delay(500); // Mostra il 100% per un istante

  // Connect API trigger to MQTT and WebSocket broadcasts for real-time sync
  // The callback runs on whichever task changed a value: the AsyncTCP network
  // task via drainQueue(), or the MQTT client task from callback(). Doing I2C,
  // MQTT and WebSocket work there races the control loop, so it only raises a
  // flag and loop() performs the publish.
  api.onSyncRequired([&]() { syncRequested = true; });

  // Activate the system
  systemOperational = true;
  DEBUG_PRINTLN("\n>>> SYSTEM STATUS: OPERATIONAL <<<");

  DEBUG_PRINTLN("\n========================================");
  DEBUG_PRINTLN("  System Ready (Waiting for first sensor read)...");
  DEBUG_PRINTLN("========================================\n");

  // Hardware task watchdog: the only watchdog that can recover a hung loop.
  // The previous software watchdog was fed unconditionally and never expired.
#if ENABLE_TASK_WATCHDOG
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  esp_task_wdt_config_t twdtConfig = {};
  twdtConfig.timeout_ms = WATCHDOG_TIMEOUT_S * 1000;
  twdtConfig.idle_core_mask = 0;
  twdtConfig.trigger_panic = true;
  esp_err_t wdtResult = esp_task_wdt_reconfigure(&twdtConfig);
#else
  esp_err_t wdtResult = esp_task_wdt_init(WATCHDOG_TIMEOUT_S, true);
#endif
  if (wdtResult != ESP_OK) {
    DEBUG_PRINTF("WARNING: task watchdog init returned %d\n", (int)wdtResult);
  }
  esp_err_t wdtAdd = esp_task_wdt_add(NULL);
  if (wdtAdd != ESP_OK && wdtAdd != ESP_ERR_INVALID_ARG) {
    DEBUG_PRINTF("WARNING: task watchdog add returned %d\n", (int)wdtAdd);
  }
  DEBUG_PRINTF("Task watchdog armed: %d s\n", WATCHDOG_TIMEOUT_S);
#else
  DEBUG_PRINTLN("Task watchdog disabled (ENABLE_TASK_WATCHDOG 0)");
#endif
}

void loop() {
  // Feed the hardware task watchdog
#if ENABLE_TASK_WATCHDOG
  esp_task_wdt_reset();
#endif

  // 0. Apply HTTP mutations. The AsyncTCP task only parses and queues; control
  // state, NVS and LittleFS are touched here, on the loop task.
  if (api.drainQueue() > 0) {
    const String &rejection = api.lastRejection();
    if (rejection.length() > 0)
      mqtt.publishLog("warn", "API", rejection.c_str());
  }

  // 0b. Perform the real-time sync that a write requested.
  if (syncRequested) {
    syncRequested = false;
    mqtt.publishPIDParameters();
    const float t = hardware.getLastTemperature();
    const float h = hardware.getLastHumidity();
    if (telemetryIsPublishable(hardware.isSensorHealthy(), t, h)) {
      mqtt.publishStatus(t, h, hardware.getHeaterState(),
                         hardware.getHumidifierState(),
                         control.getMode() == MODE_AUTO ? "auto" : "manual");
    } else {
      DEBUG_PRINTLN("[MAIN] Sync: no valid measurement yet, status not "
                    "published");
    }
    // Arguments are ignored: the frame is built from api->getStatusJson().
    webServer.broadcastUpdate(t, h);
    DEBUG_PRINTLN("[MAIN] Real-time sync triggered by API change");
  }

  // 0b½. Service the radio: SNTP re-arm, recovery-AP start/stop and reconnect
  // attempts all live in NetworkLink::update(). This call was missing once in
  // the field and every symptom was downstream of it: the portal never opened
  // after two minutes of association failures, a boot-time SNTP miss left the
  // clock at 1970 forever (so the update lease refused every request), and
  // recovery after the router came back depended on luck at boot instead of
  // the loop. If the loop returns early somewhere above, this is why.
  network.update();

  // 0c. Drive the update state machine.
  updateManager.update(millis(), (uint32_t)time(nullptr));

  // A request that arrived after the boot window closed: the journal already
  // holds it and its lease, so a reboot is the whole delivery mechanism. Only
  // once the chamber is quiescent (deferralReason is empty for the same reasons
  // an in-place install would refuse), and after the status has been published
  // so the dashboard shows why the device is about to vanish.
  // A verified image is staged and the chamber is quiescent: boot into it. The
  // status is published first because this topic is retained, and an operator
  // watching the update would otherwise see the last state freeze mid-air.
  if (updateManager.rebootToApply()) {
    DEBUG_PRINTLN("[UPDATE] staged image verified - rebooting to apply");
    mqtt.publishUpdateStatus();
    delay(400);
    ESP.restart();
  }

  // Without the clock check this is a reboot loop: the boot window needs a valid
  // epoch to fetch, and if SNTP had not landed when setup() ran, the window was
  // skipped, loop() then sees a closed TLS window and asks for the very reboot
  // whose boot just failed for the same reason. Observed on the device: three
  // reboots, request r1-3 parked, no ack ever delivered.
  const uint32_t nowEpoch = (uint32_t)time(nullptr);
  if (updateManager.rebootForFetch() && UpdateJournal::clockIsValid(nowEpoch) &&
      updateManager.deferralReason(nowEpoch)[0] == '\0') {
    // The link has to hold for the whole image, and the fetch cannot be resumed:
    // one TLS session per boot is all this board has. Starting it on a signal
    // that has already been measured dropping mid-download would consume the
    // lease and reboot the chamber for nothing.
    const int rssi = WiFi.RSSI();
    if (rssi != 0 && rssi < UPDATE_MIN_RSSI) {
      DEBUG_PRINTF("[UPD] rssi=%d below UPDATE_MIN_RSSI - not rebooting yet\n",
                   rssi);
    } else {
      DEBUG_PRINTLN("[UPD] rebooting into the clean TLS window");
      mqtt.publishUpdateStatus();
      delay(400);
      ESP.restart();
    }
  }

  // Maintenance gate: while an image is being fetched, staged or awaiting
  // confirmation, the actuators are held off. Writing flash next to a 230 V load
  // that is switching is not a combination to leave to chance.
  const UpdateState ustate = updateManager.state();
  const bool updating = ustate == UpdateState::DOWNLOADING ||
                        ustate == UpdateState::VERIFYING ||
                        ustate == UpdateState::STAGED ||
                        ustate == UpdateState::REBOOTING ||
                        ustate == UpdateState::CONFIRMING;

  // 0d. Remote re-arm (MQTT). Same semantics as the 3 s hold on the panel: the
  // latch and the disarm flag are cleared, the targets are kept, and the
  // integrators are dropped so the chamber does not restart with stale wind-up.
  char rearmId[32] = {0};
  if (mqtt.consumeRearmRequest(rearmId, sizeof(rearmId))) {
    const bool wasWaiting = control.isAwaitingRearm() || safety.isEmergencyShutdown();
    control.resetControlState();
    control.confirmRearm();
    safety.resetEmergency();
    mqtt.publishRearmAck(rearmId, true,
                         wasWaiting ? "riarmato da remoto" : "gia attivo");
    DEBUG_PRINTLN("[MAIN] Riarmo remoto applicato");
  }

  // 1. Update Hardware Manager
  hardware.update();

  // 2. Read sensor
  bool newReading = hardware.readSensor(currentTemperature, currentHumidity);

  // 3. Process safety and control logic
  // safety.tick() self-throttles to SAFETY_INTERVAL_MS and is called
  // unconditionally every loop; it returns its last computed result when a
  // call is skipped. The real sensor-health flag is passed so the sensor-fault
  // branch is live. safetyOk persists between loops.
  safetyOk = safety.tick(currentTemperature, currentHumidity,
                         hardware.isSensorHealthy(), millis());

  if (updating) {
    heaterOutput = false;
    humidifierOutput = false;
    hardware.setHeater(false);
    hardware.setHumidifier(false);
    safety.updateHeaterRuntime(false);
    safety.updateHumidifierRuntime(false);
  } else if (systemOperational && safetyOk && !safety.isEmergencyShutdown()) {
    // Update autotune
    autotune.update(currentTemperature);

    // Check for autotune override
    bool overrideState;
    if (autotune.getHeaterOverride(overrideState)) {
      control.setAutotuneOverride(true, overrideState);
    } else {
      control.setAutotuneOverride(false);
    }

    control.update(currentTemperature, currentHumidity, heaterOutput,
                   humidifierOutput);
    hardware.setHeater(heaterOutput);
    hardware.setHumidifier(humidifierOutput);
    safety.updateHeaterRuntime(heaterOutput);
    safety.updateHumidifierRuntime(humidifierOutput);
  } else {
    // SYSTEM OFF, SENSOR ERROR, or safety not OK
    heaterOutput = false;
    humidifierOutput = false;
    hardware.setHeater(false);
    hardware.setHumidifier(false);
    safety.updateHeaterRuntime(false);
    safety.updateHumidifierRuntime(false);

    if (!hardware.isSensorHealthy() && systemOperational) {
      static unsigned long lastErrorLog = 0;
      if (millis() - lastErrorLog > 10000) {
        DEBUG_PRINTLN("ERROR: Sensor hardware communication failed.");
        mqtt.publishLog("error", "SHT40", "Errore di comunicazione hardware");
        lastErrorLog = millis();
      }
    }
  }

  // 4. Update Web Server, MQTT & Display
  webServer.update(currentTemperature, currentHumidity);

  const bool latched = safety.isEmergencyShutdown();
  String latchReason = latched ? safety.getLastError() : String("");
  display.setData(currentTemperature, currentHumidity,
                  control.getTemperatureSetpoint(),
                  control.getHumiditySetpoint(), heaterOutput, humidifierOutput,
                  systemOperational, network.isConnected(),
                  control.getMode() == MODE_AUTO ? "auto" : "manual", latched,
                  latchReason.c_str());
  display.update();

  // The panel only raises the request; clearing the latch stays here, where
  // the actuators are actually driven. LongPressReset rate-limits it to one per
  // 10 s, so a held finger cannot re-arm repeatedly.
  if (display.consumeSafetyResetRequest()) {
    DEBUG_PRINTLN("[MAIN] Riarmo richiesto dal pannello");
    control.resetControlState();
    control.confirmRearm();
    safety.resetEmergency();
    mqtt.publishLog("warn", "Safety",
                    "Emergenza azzerata dal pannello");
    // Anti-goal: the chamber must not re-energize itself. resetEmergency()
    // clears the latch only; the operator still has to turn the system back on
    // and re-issue the setpoints.
  }

  mqtt.update();
  // Publish the hardware cache, the same source isSensorHealthy() describes,
  // and skip until a real measurement backs it: the topic is retained, so a
  // 0.0 placeholder published once would be served to every new subscriber.
  const float lastT = hardware.getLastTemperature();
  const float lastH = hardware.getLastHumidity();
  if (telemetryIsPublishable(hardware.isSensorHealthy(), lastT, lastH)) {
    mqtt.publishStatus(lastT, lastH, heaterOutput, humidifierOutput,
                       control.getMode() == MODE_AUTO ? "auto" : "manual");
  }

  delay(10);
}
