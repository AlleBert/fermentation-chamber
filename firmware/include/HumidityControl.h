// Humidity Control - Temporal PI and Autotune for humidity management
// Optimized for piezo atomizers and SHT40 sensors

#ifndef HUMIDITY_CONTROL_H
#define HUMIDITY_CONTROL_H

#include "Config.h"
#include "HumidityTypes.h"
#include "TemporalPwm.h"
#include <Arduino.h>

class HumidityControl {
public:
  HumidityControl();

  void begin();

  // Window geometry, exposed so tests and the next refactor can see it.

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
  // What the last completed window actually delivered. The PI loop needs this
  // because a duty below the minimum pulse is delivered as one minimum pulse.
  float getRealizedDuty() const { return _pwm.realizedDuty(); }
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
  TemporalPwm _pwm;
  // The window-latched actuator stage. HumidityControl used to compute the
  // pulse inline: the duty took effect mid-window, so the delivered fraction
  // depended on WHEN the loop last wrote it, and there was no minimum OFF time
  // at all (99 % duty meant a 100 ms interphase on a piezo).

  // The only autotune state is the refusal, written once in the constructor.
  HumAutotuneResults _results;

  // Internal methods
  float applyMedianFilter(float raw);


  // Persistence
  void saveParams();
  void loadParams();
  uint32_t calculateChecksum(float kp, float ki);
};

#endif // HUMIDITY_CONTROL_H
