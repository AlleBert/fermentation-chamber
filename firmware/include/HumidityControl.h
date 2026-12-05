// Humidity Control - PI control of the piezo atomizer
// Optimized for piezo atomizers and SHT40 sensors

#ifndef HUMIDITY_CONTROL_H
#define HUMIDITY_CONTROL_H

#include "Config.h"
#include "HumidityTypes.h"
#include "LoopController.h"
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

  // Autotune: not implemented, and no longer pretending otherwise. Every entry
  // point refuses with the same reason the API reports.
  bool startAutotune();
  void abortAutotune();
  static const char *autotuneReason() {
    return "humidity autotune unsupported: no step-response sampling is "
           "implemented";
  }
  bool isAutotuneRunning() const { return false; }
  const HumAutotuneResults &getResults() const { return _results; }

  // Telemetry
  float getDutyCycle() const { return _loop.duty(); }
  // What the last completed window actually delivered. The loop needs this
  // because a duty below the minimum pulse is delivered as one minimum pulse.
  float getRealizedDuty() const { return _loop.realizedDuty(); }
  float getIntegral() const { return _loop.integral(); }

  // Drops the integrator and the duty window. Called when control resumes after
  // an emergency latch: wind-up collected while the actuator was forbidden must
  // not be paid for once it is allowed again.
  void resetControlState() { _loop.resetState(); }

private:
  // Kept for the NVS round-trip and for setPIParameters' version logic; the
  // loop is the single consumer of the gains at run time.
  float _kp, _ki;
  uint64_t _currentVersion;

  // One control law, one actuator stage. The PI maths, the 3-tap median, the
  // input firewall and the duty window all live in LoopController, configured
  // with the humidity numbers. This class used to carry a second, divergent
  // copy of the thermal loop's job: no deadband on one side, no anti-windup
  // gate shared with the other, and a duty that took effect mid-window.
  LoopController _loop;

  // The only autotune state is the refusal, written once in the constructor.
  HumAutotuneResults _results;

  static LoopConfig makeConfig(float kp, float ki);

  // Persistence
  void saveParams();
  void loadParams();
  uint32_t calculateChecksum(float kp, float ki);
};

#endif // HUMIDITY_CONTROL_H
