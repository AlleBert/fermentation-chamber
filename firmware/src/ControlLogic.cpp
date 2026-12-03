#include "ControlLogic.h"
#include "HumidityControl.h"
#include <ArduinoJson.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <rom/crc.h>

ControlLogic::ControlLogic()
    : tempSetpoint(TEMP_SETPOINT_DEFAULT),
      humiditySetpoint(HUMIDITY_SETPOINT_DEFAULT), mode(MODE_AUTO),
      pidKp(PID_KP), pidKi(PID_KI), pidKd(PID_KD), pidLastError(0.0f),
      pidLastTime(0), manualHeater(false),
      manualHumidifier(false), autotuneOverride(false),
      autotuneHeaterState(false), lastControlUpdate(0), programActive(false),
      programName(""), programStartTime(0), programDurationSec(0),
      lastAppliedVersion(0), currentFwSeq(0), isPidDirty(false),
      lastPidUpdateMillis(0) {
  humidityControl = new HumidityControl();
}

void ControlLogic::begin() {
  DEBUG_PRINTLN("Initializing Control Logic...");

  // Load PID parameters with CRC32 validation
  loadPIDParametersFromFlash();

  loadConfig();

  _thermal.begin(makeThermalConfig(pidKp, pidKi, pidKd));
  _thermal.setpoint(tempSetpoint);
  pidLastTime = millis();

  // Load saved program if exists
  loadProgramState();

  DEBUG_PRINTF("Setpoints: Temp=%.1f°C, Humidity=%.1f%%\n", tempSetpoint,
               humiditySetpoint);
  DEBUG_PRINTF("PID: Kp=%.2f, Ki=%.2f, Kd=%.2f (fw_seq=%u)\n", pidKp, pidKi,
               pidKd, currentFwSeq);

  // Initialize humidity control
  humidityControl->begin();
}

bool ControlLogic::setTemperatureSetpoint(float temp) {
  // SECURITY GATE: Prevent changes during autotune
  if (autotuneOverride ||
      (humidityControl && humidityControl->isAutotuneRunning())) {
    DEBUG_PRINTLN("[SEC] Command Rejected: Autotune Active");
    return false;
  }

  // 0.0 is the documented "off" value; anything else must be in range. The
  // constrain() that used to live here silently turned a 5 into a 15 and still
  // answered 200.
  if (temp < 0.1f) {
    tempSetpoint = 0.0f;
  } else if (temp < TEMP_MIN || temp > TEMP_MAX) {
    DEBUG_PRINTF("[SET] temperature setpoint %.1f outside %.0f-%.0f, refused\n",
                 temp, (double)TEMP_MIN, (double)TEMP_MAX);
    return false;
  } else {
    tempSetpoint = temp;
  }
  DEBUG_PRINTF("Temperature setpoint: %.1f°C\n", tempSetpoint);

  // setpoint() zeroes the integral: a step of several degrees is a new goal,
  // not an error to remember.
  _thermal.setpoint(tempSetpoint);
  saveConfigDebounced();
  return true;
}

bool ControlLogic::setHumiditySetpoint(float humidity) {
  // SECURITY GATE: Prevent changes during autotune
  if (autotuneOverride ||
      (humidityControl && humidityControl->isAutotuneRunning())) {
    DEBUG_PRINTLN("[SEC] Command Rejected: Autotune Active");
    return false;
  }

  if (humidity < 0.1f) {
    humiditySetpoint = 0.0f;
  } else if (humidity < HUMIDITY_MIN || humidity > HUMIDITY_MAX) {
    DEBUG_PRINTF("[SET] humidity setpoint %.1f outside %.0f-%.0f, refused\n",
                 humidity, (double)HUMIDITY_MIN, (double)HUMIDITY_MAX);
    return false;
  } else {
    humiditySetpoint = humidity;
  }
  DEBUG_PRINTF("Humidity setpoint: %.1f%%\n", humiditySetpoint);
  saveConfigDebounced();
  return true;
}

float ControlLogic::getTemperatureSetpoint() { return tempSetpoint; }
float ControlLogic::getHumiditySetpoint() { return humiditySetpoint; }

bool ControlLogic::setMode(ControlMode newMode) {
  // SECURITY GATE: Prevent changes during autotune
  if (autotuneOverride ||
      (humidityControl && humidityControl->isAutotuneRunning())) {
    DEBUG_PRINTLN("[SEC] Command Rejected: Autotune Active");
    return false;
  }

  if (mode != newMode) {
    mode = newMode;
    DEBUG_PRINTF("Control mode: %s\n", mode == MODE_AUTO ? "AUTO" : "MANUAL");

    // Reset PID when switching to auto
    if (mode == MODE_AUTO)
      _thermal.setpoint(tempSetpoint);
    saveConfigDebounced();
  }
  return true;
}

ControlMode ControlLogic::getMode() { return mode; }

void ControlLogic::update(float currentTemp, float currentHumidity,
                          bool &heaterOutput, bool &humidifierOutput) {
  // Rate limiting for control updates
  if (millis() - lastControlUpdate < CONTROL_UPDATE_INTERVAL) {
    return;
  }
  lastControlUpdate = millis();

  // Check program expiration
  if (programActive) {
    unsigned long elapsed = (millis() - programStartTime) / 1000;
    if (elapsed >= programDurationSec) {
      DEBUG_PRINTF("Program '%s' finished!\n", programName.c_str());
      stopProgram();
    } else {
      // Periodic save every 5 minutes (300 seconds)
      static unsigned long lastSave = 0;
      if (millis() - lastSave > 300000) {
        lastSave = millis();
        saveProgramState();
      }
    }
  }

  // Asynchronous PID persistence (debounced)
  if (isPidDirty && (millis() - lastPidUpdateMillis > PID_SAVE_DEBOUNCE_MS)) {
    savePIDParametersToFlash();
    isPidDirty = false;
  }

  // Same debounce pattern as the PID store: a slider drag is one write, not 40.
  if (_cfgDirty && (millis() - _lastCfgChangeMs > PID_SAVE_DEBOUNCE_MS))
    saveConfig();

  // The re-arm gate: outputs stay off, but only after the bookkeeping above has
  // run. Putting it first (as it was) meant a chamber waiting to be armed never
  // expired its program, never flushed the debounced PID save and never wrote
  // the config namespace - so setpoints an operator typed while it waited were
  // silently lost on the next reboot, which is the exact opposite of what Task 16
  // is for.
  if (_awaitingRearm) {
    heaterOutput = false;
    humidifierOutput = false;
    return;
  }

  // Check for autotune override first
  if (autotuneOverride) {
    heaterOutput = autotuneHeaterState;
    humidifierOutput = false; // Always off during thermal autotune
    return;
  }

  // Humidity Autotune Override
  if (humidityControl->isAutotuneRunning()) {
    // Temperature PID still runs, but humidity is locked to autotune logic
    heaterOutput = computeTemperatureControl(currentTemp, tempSetpoint);
    humidityControl->update(currentHumidity, humiditySetpoint,
                            humidifierOutput);
    return;
  }

  if (mode == MODE_AUTO) {
    // Automatic control - Temperature uses PID
    heaterOutput = computeTemperatureControl(currentTemp, tempSetpoint);
    // Humidity uses Temporal PI Control
    humidityControl->update(currentHumidity, humiditySetpoint,
                            humidifierOutput);
  } else {
    // Manual control
    heaterOutput = manualHeater;
    humidifierOutput = manualHumidifier;
  }
}

LoopConfig ControlLogic::makeThermalConfig(float kp, float ki, float kd) {
  LoopConfig c;
  c.kp = kp;
  c.ki = ki;
  c.kd = kd;
  // The band `output > 0` never had: inside it the demand is met, so the SSR
  // rests instead of switching on float noise either side of the setpoint.
  c.deadband = TEMP_HYSTERESIS;
  c.outMin = PID_OUTPUT_MIN;
  c.outMax = PID_OUTPUT_MAX;
  // Slow window on purpose: the chamber's time constant is minutes, and a 2 min
  // duty window with a 10 s minimum pulse keeps the SSR from short-cycling.
  c.windowMs = TEMP_PWM_WINDOW_MS;
  c.minOnMs = TEMP_MIN_ON_MS;
  c.minOffMs = TEMP_MIN_OFF_MS;
  c.medianTaps = 1;
  c.inputMin = -40.0f;
  c.inputMax = 125.0f;
  c.gateIntegralAtSaturation = true;
  c.useDerivative = true;
  c.integralLimit = 50.0f;
  return c;
}

bool ControlLogic::computeTemperatureControl(float current, float setpoint) {
  if (setpoint < 0.1f) {
    if (_thermal.currentSetpoint() >= 0.1f)
      _thermal.setpoint(0.0f);
    return false; // OFF
  }

  if (fabsf(setpoint - _thermal.currentSetpoint()) > 0.001f)
    _thermal.setpoint(setpoint);

  float duty = 0.0f;
  _thermal.sample(current, millis(), duty);
  bool on = false;
  _thermal.outputs(on, millis());
  return on;
}

float ControlLogic::computePID(float current, float setpoint) {
  // Debug/autotune view of the demanded duty. It runs the same LoopController,
  // so there is one law and one integral, not a second copy that can drift.
  float duty = 0.0f;
  if (setpoint >= 0.1f &&
      fabsf(setpoint - _thermal.currentSetpoint()) > 0.001f)
    _thermal.setpoint(setpoint);
  _thermal.sample(current, millis(), duty);
  return duty;
}

// PID Validation
bool ControlLogic::validatePID(float kp, float ki, float kd) {
  // Check for NaN
  if (isnan(kp) || isnan(ki) || isnan(kd)) {
    DEBUG_PRINTLN("[PID] Validation failed: NaN detected");
    return false;
  }
  // Check range 0-100
  if (kp < 0 || kp > 100 || ki < 0 || ki > 100 || kd < 0 || kd > 100) {
    DEBUG_PRINTLN("[PID] Validation failed: Out of range (0-100)");
    return false;
  }
  return true;
}

// CRC32 Checksum Calculation
uint32_t ControlLogic::calculatePIDChecksum(float kp, float ki, float kd) {
  float params[3] = {kp, ki, kd};
  // Using ESP32's built-in CRC32 function
  return crc32_le(0, (uint8_t *)params, sizeof(params));
}

// Async PID Save to Flash
void ControlLogic::savePIDParametersToFlash() {
  static int retryCount = 0;
  Preferences prefs;

  if (prefs.begin("pid_params", false)) {
    uint32_t crc = calculatePIDChecksum(pidKp, pidKi, pidKd);
    prefs.putFloat("kp", pidKp);
    prefs.putFloat("ki", pidKi);
    prefs.putFloat("kd", pidKd);
    prefs.putUInt("crc", crc);
    prefs.putUInt("fw_seq", currentFwSeq);
    prefs.end();

    metrics.totalWrites++;
    retryCount = 0;
    DEBUG_PRINTF("[PID] Saved to Flash: Kp=%.2f, Ki=%.2f, Kd=%.2f (CRC=0x%08X, "
                 "seq=%u)\n",
                 pidKp, pidKi, pidKd, crc, currentFwSeq);
  } else {
    retryCount++;
    metrics.failedWrites++;
    DEBUG_PRINTF("[PID] Flash write failed (retry %d/3)\n", retryCount);

    if (retryCount >= 3) {
      DEBUG_PRINTLN("[PID] CRITICAL: Flash failure after 3 retries");
      // Error will be published via MQTT by MqttManager
      retryCount = 0;
    }
  }
}

// Load PID from Flash with CRC32 validation
void ControlLogic::loadPIDParametersFromFlash() {
  Preferences prefs;
  if (prefs.begin("pid_params", true)) { // Read-only
    float k[3];
    k[0] = prefs.getFloat("kp", PID_KP);
    k[1] = prefs.getFloat("ki", PID_KI);
    k[2] = prefs.getFloat("kd", PID_KD);
    uint32_t savedCrc = prefs.getUInt("crc", 0);
    uint32_t seq = prefs.getUInt("fw_seq", 0);

    uint32_t calculatedCrc = calculatePIDChecksum(k[0], k[1], k[2]);

    if (savedCrc != 0 && calculatedCrc == savedCrc) {
      // CRC match - data is valid
      pidKp = k[0];
      pidKi = k[1];
      pidKd = k[2];
      currentFwSeq = seq;
      DEBUG_PRINTF("[PID] Loaded from Flash: Kp=%.2f, Ki=%.2f, Kd=%.2f (CRC "
                   "OK, seq=%u)\n",
                   pidKp, pidKi, pidKd, currentFwSeq);
    } else if (savedCrc == 0) {
      // No stored CRC means the namespace was never written: a fresh board,
      // not a corrupted one. It is not a CRC error.
      pidKp = PID_KP;
      pidKi = PID_KI;
      pidKd = PID_KD;
      DEBUG_PRINTLN("[PID] NVS namespace empty - using defaults from Config.h");
    } else {
      // CRC mismatch - the stored gains do not match their own checksum
      metrics.crcErrors++;
      pidKp = PID_KP;
      pidKi = PID_KI;
      pidKd = PID_KD;
      DEBUG_PRINTLN("[PID] Flash corrupted (CRC mismatch) - using defaults");
    }
    prefs.end();
  } else {
    // begin() failing printed nothing at all, so an operator could not tell
    // "restored from flash" from "silently reset to defaults" after a power cut.
    pidKp = PID_KP;
    pidKi = PID_KI;
    pidKd = PID_KD;
    DEBUG_PRINTLN(
        "[PID] NVS namespace empty or unavailable - using defaults from "
        "Config.h");
  }
}

// Set PID Parameters with versioning
bool ControlLogic::setPIDParameters(float kp, float ki, float kd,
                                    uint64_t version) {
  // Validation
  if (!validatePID(kp, ki, kd)) {
    DEBUG_PRINTLN("[PID] setPIDParameters rejected: validation failed");
    return false;
  }

  // Version check: reject if older than last applied (unless version is 0 = no
  // versioning)
  if (version != 0 && version < lastAppliedVersion) {
    DEBUG_PRINTF("[PID] Rejected obsolete version: %llu < %llu\n", version,
                 lastAppliedVersion);
    return false;
  }

  // Apply to RAM immediately
  pidKp = kp;
  pidKi = ki;
  pidKd = kd;
  lastAppliedVersion = version;
  currentFwSeq++;

  // Mark as dirty for async save
  isPidDirty = true;
  lastPidUpdateMillis = millis();

  // tune() drops the integral too: the accumulated error is no longer a
  // meaningful contribution under different gains.
  _thermal.tune(kp, ki, kd);

  DEBUG_PRINTF(
      "[PID] Updated (RAM): Kp=%.2f, Ki=%.2f, Kd=%.2f (ver=%llu, fw_seq=%u)\n",
      pidKp, pidKi, pidKd, version, currentFwSeq);
  return true;
}

// Get PID Parameters (original signature)
void ControlLogic::getPIDParameters(float &kp, float &ki, float &kd) {
  kp = pidKp;
  ki = pidKi;
  kd = pidKd;
}

// Humidity PI Interface
bool ControlLogic::setHumidityPIParameters(float kp, float ki,
                                           uint64_t version) {
  // The sequence used to advance before the update was even attempted, so a
  // rejected write still moved a visible counter.
  if (!humidityControl->setPIParameters(kp, ki, version)) {
    return false;
  }
  currentFwSeq++; // Increment global sequence for unified versioning
  return true;
}

void ControlLogic::getHumidityDebug(float &dc, float &integral) {
  if (humidityControl) {
    dc = humidityControl->getDutyCycle();
    integral = humidityControl->getIntegral();
  } else {
    dc = 0;
    integral = 0;
  }
}

void ControlLogic::getHumidityPIParameters(float &kp, float &ki,
                                           uint64_t &version) {
  humidityControl->getPIParameters(kp, ki, version);
}

bool ControlLogic::startHumidityAutotune() {  // always false, see below
  if (mode != MODE_AUTO)
    return false;
  return humidityControl->startAutotune();
}

void ControlLogic::abortHumidityAutotune() { humidityControl->abortAutotune(); }

void ControlLogic::resetControlState() {
  _thermal.resetState();
  _thermal.setpoint(tempSetpoint);
  if (humidityControl)
    humidityControl->resetControlState();
}

bool ControlLogic::isHumidityAutotuneRunning() {
  return humidityControl->isAutotuneRunning();
}

HumAutotuneResults ControlLogic::getHumidityAutotuneResults() {
  if (humidityControl) {
    return humidityControl->getResults();
  }
  // Value-initialized: every member defaults to zero/false, not to the stack.
  return HumAutotuneResults{};
}

// Get PID Parameters with version
void ControlLogic::getPIDParameters(float &kp, float &ki, float &kd,
                                    uint64_t &version) {
  kp = pidKp;
  ki = pidKi;
  kd = pidKd;
  version = lastAppliedVersion;
}

bool ControlLogic::setManualHeater(bool state) {
  // SECURITY GATE
  if (autotuneOverride ||
      (humidityControl && humidityControl->isAutotuneRunning())) {
    DEBUG_PRINTLN("[SEC] Command Rejected: Autotune Active");
    return false;
  }

  if (mode != MODE_MANUAL) {
    return false;
  }
  manualHeater = state;
  return true;
}

bool ControlLogic::setManualHumidifier(bool state) {
  // SECURITY GATE
  if (autotuneOverride ||
      (humidityControl && humidityControl->isAutotuneRunning())) {
    DEBUG_PRINTLN("[SEC] Command Rejected: Autotune Active");
    return false;
  }

  if (mode != MODE_MANUAL) {
    return false;
  }
  manualHumidifier = state;
  return true;
}

void ControlLogic::setAutotuneOverride(bool enable, bool heaterState) {
  autotuneOverride = enable;
  autotuneHeaterState = heaterState;
}

bool ControlLogic::startProgram(const String &name, float temp, float humidity,
                                uint32_t durationMinutes) {
  // SECURITY GATE
  if (autotuneOverride ||
      (humidityControl && humidityControl->isAutotuneRunning())) {
    DEBUG_PRINTLN("[SEC] Command Rejected: Autotune Active");
    return false;
  }

  // 0 is not a program, and 43200 minutes is 30 days. Without a bound the
  // multiply below wrapped in uint32: 71582734 minutes became a program of a
  // few seconds, which then "completed" on its own.
  if (durationMinutes == 0 || durationMinutes > 43200) {
    DEBUG_PRINTF("[PROG] rejected: duration %u min out of 1..43200\n",
                 durationMinutes);
    return false;
  }

  if (!isTemperatureSetpointValid(temp) || !isHumiditySetpointValid(humidity)) {
    DEBUG_PRINTLN("[PROG] rejected: program target outside the setpoint range");
    return false;
  }

  DEBUG_PRINTLN("--- DEBUG: startProgram called ---");
  programName = name;
  programDurationSec = (uint32_t)((uint64_t)durationMinutes * 60u);
  programStartTime = millis();
  programActive = true;

  setMode(MODE_AUTO);
  setTemperatureSetpoint(temp);
  setHumiditySetpoint(humidity);

  saveProgramState();

  DEBUG_PRINTF("Program started: %s, %.1fC, %.1f%%, %um\n", name.c_str(), temp,
               humidity, durationMinutes);
  DEBUG_PRINTF("--- DEBUG: programActive is now: %d ---\n", programActive);
  return true;
}

void ControlLogic::stopProgram() {
  DEBUG_PRINTLN("--- DEBUG: stopProgram called ---");
  if (!programActive) {
    DEBUG_PRINTLN("--- DEBUG: stopProgram called but programActive was already "
                  "false ---");
    return;
  }

  programActive = false;
  // When stopping a program, we set setpoints to 0 for safety
  setTemperatureSetpoint(0.0f);
  setHumiditySetpoint(0.0f);

  clearProgramState();

  DEBUG_PRINTF("Program '%s' stopped manually.\n", programName.c_str());
}

void ControlLogic::saveProgramState() {
  // Write the temp file, then rename. A reboot in the middle of the old
  // in-place rewrite truncated /active_program.json, and the truncated parse
  // yielded a program of zeros that "restored" as an expired run.
  const char *tmp = "/active_program.json.tmp";
  File file = LittleFS.open(tmp, "w");
  if (!file)
    return;

  StaticJsonDocument<256> doc;
  doc["name"] = programName;
  doc["duration"] = programDurationSec;
  doc["remaining"] = getProgramRemainingSeconds();
  doc["temp"] = tempSetpoint;
  doc["hum"] = humiditySetpoint;

  size_t written = serializeJson(doc, file);
  file.close();
  if (written == 0) {
    LittleFS.remove(tmp);
    DEBUG_PRINTLN("[PROG] save serialized nothing - previous state kept");
    return;
  }
  LittleFS.remove("/active_program.json");
  if (!LittleFS.rename(tmp, "/active_program.json")) {
    DEBUG_PRINTLN("[PROG] rename failed - previous state kept");
    LittleFS.remove(tmp);
  }
}

void ControlLogic::loadProgramState() {
  if (!LittleFS.exists("/active_program.json"))
    return;

  File file = LittleFS.open("/active_program.json", "r");
  if (!file)
    return;

  StaticJsonDocument<256> doc;
  DeserializationError error = deserializeJson(doc, file);
  file.close();

  if (error)
    return;

  programName = doc["name"].as<String>();
  uint32_t totalDuration = doc["duration"];
  uint32_t remaining = doc["remaining"];
  float temp = doc["temp"];
  float hum = doc["hum"];

  // A corrupt file must not be able to invent a program. durationMinutes is
  // bounded at 43200 (72 h) by startProgram, so anything larger, or a remaining
  // that exceeds the total, means the bytes are not a state we wrote - and the
  // arithmetic below turns a huge `remaining` into a start time years in the
  // past, i.e. a program that never ends.
  const uint32_t kMaxProgramSeconds = 43200u * 60u;
  if (totalDuration == 0 || totalDuration > kMaxProgramSeconds ||
      remaining > totalDuration) {
    DEBUG_PRINTF("[PROG] stored program impossible (dur=%u rem=%u) - discarded\n",
                 totalDuration, remaining);
    clearProgramState();
    return;
  }

  if (remaining > 0) {
    // Restore program active state
    programDurationSec = totalDuration;
    programStartTime = millis() - ((totalDuration - remaining) * 1000);
    programActive = true;

    setMode(MODE_AUTO);
    setTemperatureSetpoint(temp);
    setHumiditySetpoint(hum);

    DEBUG_PRINTF("Restored program: %s, %us remaining\n", programName.c_str(),
                 remaining);
  } else {
    clearProgramState();
  }
}

void ControlLogic::clearProgramState() {
  if (LittleFS.exists("/active_program.json")) {
    LittleFS.remove("/active_program.json");
  }
}

uint32_t ControlLogic::getProgramRemainingSeconds() const {
  if (!programActive)
    return 0;

  unsigned long elapsed = (millis() - programStartTime) / 1000;
  if (elapsed >= programDurationSec)
    return 0;

  return programDurationSec - elapsed;
}

// ---------------------------------------------- persisted intent and re-arm
namespace {
const char *const CFG_NS = "ctrl_cfg";

uint32_t cfgChecksum(float tsp, float hsp, int mode, bool armed) {
  float vals[2] = {tsp, hsp};
  uint32_t crc = crc32_le(0, (const uint8_t *)vals, sizeof(vals));
  crc = crc32_le(crc, (const uint8_t *)&mode, sizeof(mode));
  const unsigned char a = armed ? 1 : 0;
  return crc32_le(crc, &a, sizeof(a));
}
} // namespace

bool ControlLogic::saveConfig() {
  Preferences prefs;
  if (!prefs.begin(CFG_NS, false)) {
    DEBUG_PRINTLN("[CFG] NVS unavailable - setpoints not persisted");
    return false;
  }
  const int modeVal = (mode == MODE_AUTO) ? 1 : 0;
  const bool armed = !_awaitingRearm;
  prefs.putFloat("tsp", tempSetpoint);
  prefs.putFloat("hsp", humiditySetpoint);
  prefs.putInt("mode", modeVal);
  prefs.putBool("armed", armed);
  prefs.putUInt("crc", cfgChecksum(tempSetpoint, humiditySetpoint, modeVal, armed));
  prefs.end();
  _cfgDirty = false;
  return true;
}

bool ControlLogic::loadConfig() { return loadConfigFromFlash(); }

bool ControlLogic::loadConfigFromFlash() {
  // The gate starts closed on every boot, whatever is stored: persisting the
  // intent to heat is not the same as being allowed to heat.
  _awaitingRearm = true;

  Preferences prefs;
  if (!prefs.begin(CFG_NS, true)) {
    DEBUG_PRINTLN("[CFG] namespace empty - compiled defaults, re-arm required");
    return false;
  }
  const float tsp = prefs.getFloat("tsp", tempSetpoint);
  const float hsp = prefs.getFloat("hsp", humiditySetpoint);
  const int modeVal = prefs.getInt("mode", mode == MODE_AUTO ? 1 : 0);
  const bool armed = prefs.getBool("armed", false);
  const uint32_t crc = prefs.getUInt("crc", 0);
  prefs.end();

  if (crc == 0 || crc != cfgChecksum(tsp, hsp, modeVal, armed)) {
    // Corrupt: keep the compiled defaults rather than restoring a half-read
    // setpoint, and above all rather than "0 then heat".
    metrics.crcErrors++;
    DEBUG_PRINTLN("[CFG] CRC mismatch - compiled defaults kept, re-arm required");
    return false;
  }

  // Range-check on the way in as well: a plausible-but-wrong stored value must
  // not become a 90 C target the moment a human presses re-arm.
  tempSetpoint = (tsp < 0.1f) ? 0.0f : constrain(tsp, TEMP_MIN, TEMP_MAX);
  humiditySetpoint =
      (hsp < 0.1f) ? 0.0f : constrain(hsp, HUMIDITY_MIN, HUMIDITY_MAX);
  mode = (modeVal == 0) ? MODE_MANUAL : MODE_AUTO;
  programActive = false; // programs are LittleFS-owned and win by themselves

  DEBUG_PRINTF("[CFG] restored tsp=%.1f hsp=%.1f mode=%s (armed=%d)\n",
               tempSetpoint, humiditySetpoint,
               mode == MODE_AUTO ? "AUTO" : "MANUAL", (int)armed);
  DEBUG_PRINTLN("[CFG] outputs stay OFF until a human re-arms");
  return true;
}

void ControlLogic::saveConfigDebounced() {
  _cfgDirty = true;
  _lastCfgChangeMs = millis();
}

void ControlLogic::confirmRearm() {
  _awaitingRearm = false;
  _thermal.setpoint(tempSetpoint); // drop anything carried across the blackout
  if (humidityControl)
    humidityControl->resetControlState();
  saveConfig();
  DEBUG_PRINTLN("[CFG] re-armed by human confirmation");
}
