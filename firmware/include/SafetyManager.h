// Safety Manager - Watchdog and thermal protection
// Monitors system health and prevents dangerous conditions

#ifndef SAFETY_MANAGER_H
#define SAFETY_MANAGER_H

#include "Config.h"
#include <Arduino.h>

class SafetyManager {
public:
  SafetyManager();

  // Initialization
  void begin();

  // Fixed-cadence safety supervisor. Evaluates at most once per
  // SAFETY_INTERVAL_MS of `nowMs` (the first call always evaluates); when a
  // call is skipped the last computed result is returned. Wrap-safe across
  // millis() rollover. Call this unconditionally from every loop().
  bool tick(float temperature, float humidity, bool sensorHealthy, unsigned long nowMs);

  // Deprecated: thin wrapper over tick(temperature, humidity, sensorHealthy, millis()).
  // Kept so existing callers keep compiling; new code should call tick() directly.
  bool checkSafety(float temperature, float humidity, bool sensorHealthy);

  // Emergency shutdown
  void emergencyShutdown();
  bool isEmergencyShutdown();
  void resetEmergency();

  // Heater runtime tracking
  void updateHeaterRuntime(bool heaterState);
  bool isHeaterRuntimeExceeded();
  bool isHumidifierRuntimeExceeded();
  unsigned long getHeaterOnTime() { return heaterOnTime; }
  unsigned long getHumidifierOnTime() { return humidifierOnTime; }
  void resetHeaterRuntime() {
    heaterOnTime = 0;
    heaterStartTime = millis();
    heaterActive = lastHeaterState;
  }
  void updateHumidifierRuntime(bool humidifierState);
  void resetHumidifierRuntime() {
    humidifierOnTime = 0;
    humidifierStartTime = millis();
    humidifierActive = lastHumidifierState;
  }

  // Watchdog is handled by the ESP32 task watchdog in main.cpp. The previous
  // software watchdog was fed unconditionally every loop and could never fire.

  // Error reporting
  String getLastError();
  uint32_t getErrorCount();

private:
  // Per-class log throttle state (SafetyManager members, never function-local
  // statics): a class logs on first occurrence, then at most once per
  // SAFETY_LOG_INTERVAL_MS.
  struct LogState {
    unsigned long lastMs = 0;
    bool logged = false;
  };

  // Emergency state
  bool emergencyState;
  String lastError;
  uint32_t errorCount;

  // Cadence
  unsigned long lastEvalMs = 0;
  bool hasEvaluated = false;
  bool lastSafetyOk = true;

  // Per-class log throttle
  LogState logOverTemp;
  LogState logLowTemp;
  LogState logSensor;
  LogState logHeaterRuntime;
  LogState logHumidifierRuntime;

  // Rising-edge tracking for event counting (R2): a class counts once on
  // healthy -> fault, not per sample.
  bool overTempActive = false;
  bool sensorFaultActive = false;
  bool heaterRuntimeFaultActive = false;
  bool humidifierRuntimeFaultActive = false;

  // Sensor health: consecutive unhealthy evaluations (reset on healthy),
  // latch emergency at SENSOR_ERROR_THRESHOLD.
  uint8_t consecutiveSensorFaults = 0;

  // Heater runtime tracking. `heaterActive` replaces the old `startTime > 0`
  // sentinel; `heaterStartTime` is valid iff heaterActive.
  unsigned long heaterOnTime;
  unsigned long heaterStartTime;
  bool heaterActive = false;
  bool lastHeaterState;

  // Humidifier runtime tracking. `humidifierActive` replaces `startTime == 0`.
  unsigned long humidifierOnTime;
  unsigned long humidifierStartTime;
  bool humidifierActive = false;
  bool lastHumidifierState;

  // Helper methods
  bool evaluateSafety(float temperature, bool sensorHealthy, unsigned long nowMs);
  bool isHeaterRuntimeExceededAt(unsigned long nowMs) const;
  bool isHumidifierRuntimeExceededAt(unsigned long nowMs) const;
  void logThrottled(LogState &ls, const String &msg, unsigned long nowMs);
};

#endif // SAFETY_MANAGER_H
