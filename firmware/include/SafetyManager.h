// Safety Manager - Watchdog and thermal protection
// Monitors system health and prevents dangerous conditions

#ifndef SAFETY_MANAGER_H
#define SAFETY_MANAGER_H

#include "Config.h"
#include <Arduino.h>

// ON time accumulated over a sliding window, in a fixed number of buckets.
//
// "Time since the last rising edge" stopped being a meaningful guard the moment
// the actuators became duty-cycled: a piezo that pulses every 10 s resets its own
// 30 minute watchdog on every falling edge, so a stuck-at-90 % duty could run for
// hours without latching. This measures the fraction of the window during which
// the actuator was actually on.
//
// Bounded memory: RUNTIME_GUARD_BUCKETS unsigned longs per actuator.
class RuntimeAccumulator {
public:
  static const unsigned char kBuckets = RUNTIME_GUARD_BUCKETS;

  void begin(unsigned long windowMs) {
    for (unsigned char i = 0; i < kBuckets; i++)
      _bucket[i] = 0;
    // kBuckets - 1, not kBuckets: the oldest bucket is zeroed at the boundary
    // that ends its span, so with `windowMs / kBuckets` the measured window came
    // out one bucket short (3150 s instead of 3600 s on the heater).
    _bucketLenMs = windowMs / (kBuckets - 1);
    if (_bucketLenMs == 0)
      _bucketLenMs = 1;
    _bucketStart = 0;
    _started = false;
  }

  // Rolls the window forward. Call every tick with the current clock.
  void advance(unsigned long nowMs) {
    if (!_started) {
      _started = true;
      _bucketStart = nowMs;
      return;
    }
    while ((uint32_t)(nowMs - _bucketStart) >= _bucketLenMs) {
      // The head bucket covers [bucketStart, bucketStart+bucketLen); by the time
      // it comes round again it is outside the window.
      _head = (unsigned char)((_head + 1) % kBuckets);
      _bucket[_head] = 0;
      _bucketStart += _bucketLenMs;
    }
  }

  void addOn(unsigned long ms) { _bucket[_head] += ms; }

  // ON time inside the last `windowMs`.
  unsigned long total() const {
    unsigned long sum = 0;
    for (unsigned char i = 0; i < kBuckets; i++)
      sum += _bucket[i];
    return sum;
  }

private:
  unsigned long _bucket[kBuckets] = {0};
  unsigned long _bucketLenMs = 1;
  unsigned long _bucketStart = 0;
  unsigned char _head = 0;
  bool _started = false;
};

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
  // ON time actually accumulated inside each actuator's observation window.
  unsigned long heaterWindowOnTime() const { return _heaterAccum.total(); }
  unsigned long humidifierWindowOnTime() const { return _humidifierAccum.total(); }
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

  // Duty-cycle accounting over each actuator's own window, which is what the
  // guard measures now: `heaterActive` replaces the old `startTime > 0`
  // sentinel and `heaterStartTime` is the start of the current ON pulse.
  RuntimeAccumulator _heaterAccum;
  RuntimeAccumulator _humidifierAccum;
  unsigned long _lastRuntimeTickMs = 0;
  bool _runtimeTickStarted = false;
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
