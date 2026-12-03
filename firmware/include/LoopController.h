// LoopController - one PID/PI law driving a windowed temporal output.

#ifndef LOOP_CONTROLLER_H
#define LOOP_CONTROLLER_H

#include "LoopConfig.h"
#include "TemporalPwm.h"

class LoopController {
public:
  void begin(const LoopConfig &cfg);

  // Setting a new setpoint zeroes the integral and the derivative history: a
  // step of several degrees is a change of goal, not an error to remember.
  void setpoint(float value);
  void tune(float kp, float ki, float kd);

  // Feeds one sample. Returns false when the sample was rejected (non-finite or
  // outside the configured input range); a rejected sample leaves the filter
  // ring, the integral and the derivative history untouched and forces the
  // output off for this tick only.
  bool sample(float value, unsigned long nowMs, float &outDuty);

  // Advances the actuator stage.
  void outputs(bool &on, unsigned long nowMs);

  float integral() const { return _integral; }
  float duty() const { return _duty; }
  float realizedDuty() const { return _pwm.realizedDuty(); }
  float pTerm() const { return _p; }
  float iTerm() const { return _i; }
  float dTerm() const { return _d; }
  float output() const { return _duty; }
  float currentSetpoint() const { return _setpoint; }

  // Clears integrator, derivative history and the actuator stage. Called when
  // control resumes after a latch: a wind-up collected while the heater was
  // forbidden must not be paid for once it is allowed again.
  void resetState();

private:
  float median(const float *v, unsigned char n);

  LoopConfig _cfg;
  TemporalPwm _pwm;

  float _setpoint = 0.0f;
  float _integral = 0.0f;
  float _lastError = 0.0f;
  float _duty = 0.0f;
  float _p = 0.0f, _i = 0.0f, _d = 0.0f;

  unsigned long _lastSampleMs = 0;
  bool _hasSample = false;
  bool _inputFault = false;

  float _ring[3] = {0.0f, 0.0f, 0.0f};
  unsigned char _ringIdx = 0;
  unsigned char _ringFill = 0;
};

#endif // LOOP_CONTROLLER_H
