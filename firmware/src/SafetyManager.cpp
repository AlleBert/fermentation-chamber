// Safety Manager Implementation
// Monitors system safety and prevents dangerous conditions

#include "SafetyManager.h"

SafetyManager::SafetyManager()
    : emergencyState(false), lastError(""), errorCount(0), heaterOnTime(0),
      heaterStartTime(0), lastHeaterState(false), humidifierOnTime(0),
      humidifierStartTime(0), lastHumidifierState(false), lastWatchdogFeed(0) {}

void SafetyManager::begin() {
  DEBUG_PRINTLN("Initializing Safety Manager...");
  lastWatchdogFeed = millis();
  emergencyState = false;
  errorCount = 0;
}

bool SafetyManager::checkSafety(float temperature, float humidity,
                                bool sensorHealthy) {
  // Check temperature safety limits
  if (!checkTemperatureSafety(temperature)) {
    return false;
  }

  // Check sensor health
  if (!checkSensorHealth(sensorHealthy)) {
    return false;
  }

  // Check watchdog
  if (isWatchdogExpired()) {
    lastError = "Watchdog timeout - system not responding";
    errorCount++;
    emergencyShutdown();
    return false;
  }

  // Check heater runtime
  if (isHeaterRuntimeExceeded()) {
    lastError = "Heater runtime exceeded - possible malfunction";
    errorCount++;
    emergencyShutdown();
    return false;
  }

  // Check humidifier runtime (Safety Parity)
  if (isHumidifierRuntimeExceeded()) {
    lastError = "Humidifier runtime exceeded - possible empty tank or leak";
    errorCount++;
    emergencyShutdown();
    return false;
  }

  return true;
}

bool SafetyManager::checkTemperatureSafety(float temp) {
  // Check for thermal runaway (too hot)
  if (temp > TEMP_SAFETY_MAX) {
    lastError = "CRITICAL: Temperature too high (" + String(temp, 1) + "°C)";
    errorCount++;
    emergencyShutdown();
    DEBUG_PRINTLN(lastError);
    return false;
  }

  // Check for freezing (too cold - sensor might be broken)
  if (temp < TEMP_SAFETY_MIN) {
    lastError = "WARNING: Temperature too low (" + String(temp, 1) + "°C)";
    errorCount++;
    DEBUG_PRINTLN(lastError);
    return false;
  }

  return true;
}

bool SafetyManager::checkSensorHealth(bool healthy) {
  if (!healthy) {
    lastError = "Sensor malfunction detected";
    errorCount++;
    DEBUG_PRINTLN(lastError);

    // Don't immediately shutdown, but flag the error
    // Allow a few retries before emergency shutdown
    if (errorCount > SENSOR_ERROR_THRESHOLD * 2) {
      emergencyShutdown();
      return false;
    }
  }

  return true;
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
  errorCount = 0;
  lastError = "";
  DEBUG_PRINTLN("Emergency state reset");
}

void SafetyManager::updateHeaterRuntime(bool heaterState) {
  unsigned long now = millis();

  // Detect heater state change
  if (heaterState && !lastHeaterState) {
    // Heater just turned ON - START OF NEW CYCLE
    heaterStartTime = now;
    heaterOnTime = 0;
    DEBUG_PRINTLN("Heater ON - new cycle tracking start");
  } else if (!heaterState && lastHeaterState) {
    // Heater just turned OFF
    if (heaterStartTime > 0) {
      unsigned long runtime = now - heaterStartTime;
      DEBUG_PRINTF("Heater OFF - runtime: %lu ms\n", runtime);
      heaterStartTime = 0;
    }
  } else if (heaterState && lastHeaterState) {
    // Heater still ON - update total runtime
    heaterOnTime = now - heaterStartTime;
  }

  lastHeaterState = heaterState;
}

bool SafetyManager::isHeaterRuntimeExceeded() {
  if (lastHeaterState && heaterStartTime > 0) {
    unsigned long runtime = millis() - heaterStartTime;
    if (runtime > MAX_HEATER_ON_TIME) {
      DEBUG_PRINTF("Heater runtime exceeded: %lu ms\n", runtime);
      return true;
    }
  }
  return false;
}

void SafetyManager::feedWatchdog() { lastWatchdogFeed = millis(); }

void SafetyManager::updateHumidifierRuntime(bool state) {
  if (state && !lastHumidifierState) {
    humidifierStartTime = millis();
  } else if (!state && lastHumidifierState) {
    if (humidifierStartTime > 0) {
      humidifierOnTime += (millis() - humidifierStartTime);
      humidifierStartTime = 0;
    }
  }
  lastHumidifierState = state;
}

bool SafetyManager::isHumidifierRuntimeExceeded() {
  if (humidifierStartTime == 0)
    return false;

// Define MAX_HUMIDIFIER_ON_TIME here if not in config
#ifndef MAX_HUMIDIFIER_ON_TIME
#define MAX_HUMIDIFIER_ON_TIME 1800000 // 30 minutes
#endif

  return (millis() - humidifierStartTime) > MAX_HUMIDIFIER_ON_TIME;
}

bool SafetyManager::isWatchdogExpired() {
  return (millis() - lastWatchdogFeed > WATCHDOG_TIMEOUT_MS);
}

String SafetyManager::getLastError() { return lastError; }

uint8_t SafetyManager::getErrorCount() { return errorCount; }
