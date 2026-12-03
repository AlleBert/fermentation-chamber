// Humidity Control - Temporal PI and Autotune for humidity management
// Optimized for piezo atomizers and SHT40 sensors

#ifndef HUMIDITY_CONTROL_H
#define HUMIDITY_CONTROL_H

#include "Config.h"
#include "HumidityTypes.h"
#include <Arduino.h>

class HumidityControl {
public:
  HumidityControl();

  void begin();

  // Control Interface
  bool update(float rawHumidity, float setpoint, bool &output);

  // Tuning Interface
  bool setPIParameters(float kp, float ki, uint64_t version = 0);
  void getPIParameters(float &kp, float &ki, uint64_t &version);

  // Autotune: not implemented, and no longer pretending otherwise. Every
  // entry point refuses with the same reason the API reports.
  bool startAutotune();
  void abortAutotune();
  static const char *autotuneReason() {
    return "humidity autotune unsupported: no step-response sampling is "
           "implemented";
  }
  bool isAutotuneRunning() const { return false; }
  const HumAutotuneResults &getResults() const { return _results; }

  // Telemetry
  float getDutyCycle() const { return _currentDutyCycle; }
  float getIntegral() const { return _integral; }

private:
  // Control Parameters
  float _kp, _ki;
  float _integral;
  float _lastFilteredRH;
  unsigned long _lastUpdateTime;
  uint64_t _currentVersion;

  // Filtering (Median 3)
  float _samples[3];
  uint8_t _sampleIdx;

  // Temporal PWM (Tw=10s)
  float _currentDutyCycle;
  unsigned long _windowStartTime;
  static const unsigned long TW_DURATION = 10000; // 10s Window

  // The only autotune state is the refusal, written once in the constructor.
  HumAutotuneResults _results;

  // Internal methods
  float applyMedianFilter(float raw);
  bool computeTemporalPWM(float dutyCycle);

  // Persistence
  void saveParams();
  void loadParams();
  uint32_t calculateChecksum(float kp, float ki);
};

#endif // HUMIDITY_CONTROL_H
