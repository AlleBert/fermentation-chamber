// Safety Manager Implementation
// Monitors system safety and prevents dangerous conditions

#include "SafetyManager.h"

namespace {

// Wrap-safe elapsed-time delta (R6). Both stamps are millis() values; 32-bit
// unsigned wraparound yields the correct positive difference across rollover,
// including a cycle that starts exactly at millis() == 0 or at 0xFFFFFFxx.
unsigned long elapsedMs(unsigned long now, unsigned long since) {
  return (unsigned long)((uint32_t)now - (uint32_t)since);
}

} // namespace

SafetyManager::SafetyManager()
    : emergencyState(false), lastError(""), errorCount(0), heaterOnTime(0),
      heaterStartTime(0), lastHeaterState(false), humidifierOnTime(0),
      humidifierStartTime(0), lastHumidifierState(false) {}

void SafetyManager::begin() {
  DEBUG_PRINTLN("Initializing Safety Manager...");
  _heaterAccum.begin(MAX_HEATER_ON_TIME);
  _humidifierAccum.begin(MAX_HUMIDIFIER_ON_TIME);
  _runtimeTickStarted = false;
  emergencyState = false;
  errorCount = 0;
  hasEvaluated = false;
  lastSafetyOk = true;
  consecutiveSensorFaults = 0;
}

bool SafetyManager::tick(float temperature, float humidity, bool sensorHealthy,
                         unsigned long nowMs) {
  (void)humidity; // safety bounds are on temperature; humidity is unused here

  // Self-throttle (R1): evaluate at most once per SAFETY_INTERVAL_MS. When a
  // call is skipped, return the last computed result. First call always runs.
  // Wrap-safe: `nowMs - lastEvalMs` is computed on 32-bit unsigned values.
  if (hasEvaluated && elapsedMs(nowMs, lastEvalMs) < SAFETY_INTERVAL_MS) {
    return lastSafetyOk;
  }
  hasEvaluated = true;
  lastEvalMs = nowMs;

  lastSafetyOk = evaluateSafety(temperature, sensorHealthy, nowMs);
  return lastSafetyOk;
}

// Deprecated: prefer tick(); kept as a one-line wrapper for existing callers.
bool SafetyManager::checkSafety(float temperature, float humidity,
                                bool sensorHealthy) {
  return tick(temperature, humidity, sensorHealthy, millis());
}

bool SafetyManager::evaluateSafety(float temperature, bool sensorHealthy,
                                   unsigned long nowMs) {
  bool ok = true;

  // --- Thermal runaway (blocking) ------------------------------------------
  const bool overTemp = temperature > TEMP_SAFETY_MAX;
  if (overTemp) {
    lastError = "CRITICAL: Temperature too high (" + String(temperature, 1) + "°C)";
    if (!overTempActive) { // rising edge -> count one event
      overTempActive = true;
      errorCount++;
    }
    logThrottled(logOverTemp, lastError, nowMs);
    emergencyShutdown();
    ok = false;
  } else {
    overTempActive = false;
  }

  // --- Below the floor is a warning, not a blocking condition ---------------
  // A cold chamber must still be able to heat up. (Implausible values are
  // rejected earlier by HardwareManager::validateReading(); a dead sensor by
  // isSensorHealthy().) First occurrence logs immediately, then every
  // SAFETY_LOG_INTERVAL_MS; nothing is swallowed at startup.
  if (!overTemp && temperature < TEMP_SAFETY_MIN) {
    lastError = "WARNING: Temperature too low (" + String(temperature, 1) + "°C)";
    logThrottled(logLowTemp, lastError, nowMs);
  }

  // --- Sensor health --------------------------------------------------------
  // consecutiveSensorFaults counts evaluations, not calls at loop rate; it is
  // reset on a healthy reading. Latch emergency after SENSOR_ERROR_THRESHOLD
  // consecutive faults. A sensor fault makes the system not-safe immediately,
  // and the fault event is counted once on its rising edge.
  if (!sensorHealthy) {
    if (consecutiveSensorFaults < 0xFF)
      consecutiveSensorFaults++;
    lastError = "Sensor malfunction detected";
    if (!sensorFaultActive) { // rising edge -> count one event
      sensorFaultActive = true;
      errorCount++;
    }
    // per-class 60 s throttle; once latched, this class stops re-logging (R3).
    if (consecutiveSensorFaults < SENSOR_ERROR_THRESHOLD)
      logThrottled(logSensor, lastError, nowMs);
    if (consecutiveSensorFaults >= SENSOR_ERROR_THRESHOLD) {
      emergencyShutdown(); // allow a few retries before emergency shutdown
    }
    ok = false;
  } else {
    consecutiveSensorFaults = 0;
    sensorFaultActive = false;
  }

  // --- Heater runtime -------------------------------------------------------
  if (isHeaterRuntimeExceededAt(nowMs)) {
    lastError = "Heater runtime exceeded - possible malfunction";
    if (!heaterRuntimeFaultActive) { // rising edge -> count one event
      heaterRuntimeFaultActive = true;
      errorCount++;
    }
    logThrottled(logHeaterRuntime, lastError, nowMs);
    emergencyShutdown();
    ok = false;
  } else {
    heaterRuntimeFaultActive = false;
  }

  // --- Humidifier runtime (Safety Parity) -----------------------------------
  if (isHumidifierRuntimeExceededAt(nowMs)) {
    lastError = "Humidifier runtime exceeded - possible empty tank or leak";
    if (!humidifierRuntimeFaultActive) { // rising edge -> count one event
      humidifierRuntimeFaultActive = true;
      errorCount++;
    }
    logThrottled(logHumidifierRuntime, lastError, nowMs);
    emergencyShutdown();
    ok = false;
  } else {
    humidifierRuntimeFaultActive = false;
  }

  return ok && !emergencyState;
}

void SafetyManager::logThrottled(LogState &ls, const String &msg, unsigned long nowMs) {
  if (!ls.logged || elapsedMs(nowMs, ls.lastMs) >= SAFETY_LOG_INTERVAL_MS) {
    DEBUG_PRINTLN(msg);
    ls.logged = true;
    ls.lastMs = nowMs;
  }
}

void SafetyManager::emergencyShutdown() {
  if (!emergencyState) {
    emergencyState = true;
    DEBUG_PRINTLN("!!! EMERGENCY SHUTDOWN ACTIVATED !!!");
    DEBUG_PRINTLN("Reason: " + lastError);
  }
}

bool SafetyManager::isEmergencyShutdown() { return emergencyState; }

void SafetyManager::resetEmergency() {
  emergencyState = false;
  // A re-arm starts a fresh observation. Without this the window still holds
  // the ON time that tripped the guard and the very next tick re-latches, which
  // makes the panel's 3 s hold look broken.
  _heaterAccum.begin(MAX_HEATER_ON_TIME);
  _humidifierAccum.begin(MAX_HUMIDIFIER_ON_TIME);
  errorCount = 0;
  lastError = "";
  consecutiveSensorFaults = 0;
  sensorFaultActive = false;
  overTempActive = false;
  heaterRuntimeFaultActive = false;
  humidifierRuntimeFaultActive = false;
  DEBUG_PRINTLN("Emergency state reset");
}

void SafetyManager::updateHeaterRuntime(bool heaterState) {
  unsigned long now = millis();
  // Every call advances both windows and books the ON time since the last one,
  // so the accumulators see the real duty regardless of who toggled the pin.
  if (_runtimeTickStarted) {
    unsigned long dt = (uint32_t)(now - _lastRuntimeTickMs);
    _heaterAccum.advance(now);
    _humidifierAccum.advance(now);
    if (lastHeaterState)
      _heaterAccum.addOn(dt);
    if (lastHumidifierState)
      _humidifierAccum.addOn(dt);
  }
  _runtimeTickStarted = true;
  _lastRuntimeTickMs = now;

  // Detect heater state change
  if (heaterState && !lastHeaterState) {
    // Heater just turned ON - START OF NEW CYCLE
    heaterStartTime = now; // a cycle started at millis()==0 is still tracked
    heaterOnTime = 0;
    heaterActive = true;
    DEBUG_PRINTLN("Heater ON - new cycle tracking start");
  } else if (!heaterState && lastHeaterState) {
    // Heater just turned OFF
    if (heaterActive) {
      unsigned long runtime = elapsedMs(now, heaterStartTime);
      DEBUG_PRINTF("Heater OFF - runtime: %lu ms\n", runtime);
      heaterActive = false;
    }
  } else if (heaterState && lastHeaterState) {
    // Heater still ON - update total runtime
    heaterOnTime = elapsedMs(now, heaterStartTime);
  }

  lastHeaterState = heaterState;
}

bool SafetyManager::isHeaterRuntimeExceeded() {
  return isHeaterRuntimeExceededAt(millis());
}

bool SafetyManager::isHeaterRuntimeExceededAt(unsigned long nowMs) const {
  (void)nowMs;
  // Windowed, not "since the last rising edge": at a 90 % duty the heater used
  // to clear its own guard on every falling edge.
  unsigned long limit =
      (unsigned long)((uint64_t)MAX_HEATER_ON_TIME * HEATER_ON_LIMIT_PCT / 100u);
  return _heaterAccum.total() > limit;
}

void SafetyManager::updateHumidifierRuntime(bool state) {
  unsigned long now = millis();
  if (state && !lastHumidifierState) {
    humidifierStartTime = now; // a cycle started at millis()==0 is still tracked
    humidifierActive = true;
  } else if (!state && lastHumidifierState) {
    if (humidifierActive) {
      humidifierOnTime += elapsedMs(now, humidifierStartTime);
      humidifierActive = false;
    }
  }
  lastHumidifierState = state;
}

bool SafetyManager::isHumidifierRuntimeExceeded() {
  return isHumidifierRuntimeExceededAt(millis());
}

bool SafetyManager::isHumidifierRuntimeExceededAt(unsigned long nowMs) const {
  (void)nowMs;
  unsigned long limit = (unsigned long)((uint64_t)MAX_HUMIDIFIER_ON_TIME *
                                        HUMIDIFIER_ON_LIMIT_PCT / 100u);
  return _humidifierAccum.total() > limit;
}

String SafetyManager::getLastError() { return lastError; }

uint32_t SafetyManager::getErrorCount() { return errorCount; }
