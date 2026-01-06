// Humidity Control - Temporal PI and Autotune for humidity management
// Optimized for piezo atomizers and SHT40 sensors

#ifndef HUMIDITY_CONTROL_H
#define HUMIDITY_CONTROL_H

#include "Config.h"
#include "HumidityTypes.h"
#include <Arduino.h>
#include <vector>

class HumidityControl {
public:
  HumidityControl();

  void begin();

  // Control Interface
  bool update(float rawHumidity, float setpoint, bool &output);

  // Tuning Interface
  void setPIParameters(float kp, float ki, uint64_t version = 0);
  void getPIParameters(float &kp, float &ki, uint64_t &version);

  // Autotune Control
  bool startAutotune();
  void abortAutotune();
  HumAutotuneState getAutotuneState() const { return _atState; }
  bool isAutotuneRunning() const {
    return _atState != H_AT_IDLE && _atState != H_AT_ABORT;
  }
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

  // Autotune State
  HumAutotuneState _atState;
  unsigned long _atStartTime;
  unsigned long _atStateStartTime;
  std::vector<HumDataPoint> _atData;
  HumAutotuneResults _results;

  // Internal methods
  float applyMedianFilter(float raw);
  bool computeTemporalPWM(float dutyCycle);
  void handleAutotune(float filteredRH);

  // Persistence
  void saveParams();
  void loadParams();
  uint32_t calculateChecksum(float kp, float ki);
};

#endif // HUMIDITY_CONTROL_H
