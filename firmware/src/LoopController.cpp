#include "LoopController.h"

#include <cmath>

void LoopController::begin(const LoopConfig &cfg) {
  _cfg = cfg;
  if (_cfg.medianTaps < 1)
    _cfg.medianTaps = 1;
  if (_cfg.medianTaps > 3)
    _cfg.medianTaps = 3;
  _pwm.begin(_cfg.windowMs, _cfg.minOnMs, _cfg.minOffMs);
  resetState();
}

void LoopController::setpoint(float value) {
  _setpoint = value;
  // A setpoint step is a change of goal. Carrying the integral across it makes
  // the loop overshoot by however long it had been running toward the old one.
  _integral = 0.0f;
  _lastError = 0.0f;
  _hasSample = false;
}

void LoopController::tune(float kp, float ki, float kd) {
  _cfg.kp = kp;
  _cfg.ki = ki;
  _cfg.kd = kd;
}

void LoopController::resetState() {
  _integral = 0.0f;
  _lastError = 0.0f;
  _duty = 0.0f;
  _p = _i = _d = 0.0f;
  _hasSample = false;
  _inputFault = false;
  _ringIdx = 0;
  _ringFill = 0;
  _ring[0] = _ring[1] = _ring[2] = 0.0f;
  _pwm.reset();
}

float LoopController::median(const float *v, unsigned char n) {
  if (n <= 1)
    return v[0];
  if (n == 2)
    return (v[0] + v[1]) * 0.5f;
  float a = v[0], b = v[1], c = v[2];
  if (a > b) {
    float t = a;
    a = b;
    b = t;
  }
  if (b > c) {
    float t = b;
    b = c;
    c = t;
  }
  if (a > b) {
    float t = a;
    a = b;
    b = t;
  }
  return b;
}

bool LoopController::sample(float value, unsigned long nowMs, float &outDuty) {
  // Firewall FIRST. A rejected sample must not enter the median ring, or one
  // bad reading poisons the next two good ones.
  if (!std::isfinite(value) || value < _cfg.inputMin || value > _cfg.inputMax) {
    _inputFault = true;
    _duty = 0.0f;
    _p = _i = _d = 0.0f;
    _pwm.setDuty(0.0f);
    outDuty = 0.0f;
    return false;
  }
  _inputFault = false;

  _ring[_ringIdx] = value;
  _ringIdx = (unsigned char)((_ringIdx + 1) % 3);
  // Fill one entry at a time. Pretending the ring already holds
  // medianTaps samples made the median of {88, 0, 0} come out as 0 - a cold
  // loop saw a reading of 0 %RH and answered with full demand.
  if (_ringFill < _cfg.medianTaps)
    _ringFill++;

  float filtered;
  if (_cfg.medianTaps <= 1) {
    filtered = value;
  } else {
    filtered = median(_ring, _ringFill);
  }

  float error = _setpoint - filtered;

  if (!_hasSample) {
    // First sample after a start or a setpoint step: seed the clock and the
    // error history, and publish the proportional term. Not integrating over an
    // unknown dt is the point; returning stale terms is not.
    _hasSample = true;
    _lastSampleMs = nowMs;
    _lastError = error;
    _integral = 0.0f;
    _p = _cfg.kp * error;
    _i = 0.0f;
    _d = 0.0f;
    if (_cfg.deadband > 0.0f && std::fabs(error) <= _cfg.deadband) {
      _p = 0.0f;
      _duty = _cfg.outMin;
    } else {
      _duty = _p;
      if (_duty > _cfg.outMax)
        _duty = _cfg.outMax;
      if (_duty < _cfg.outMin)
        _duty = _cfg.outMin;
    }
    _pwm.setDuty(_duty);
    outDuty = _duty;
    return true;
  }

  float dt = (float)(uint32_t)(nowMs - _lastSampleMs) / 1000.0f;
  if (dt < _cfg.minStepSeconds) {
    // Too soon to say anything about the derivative; hold the previous duty
    // rather than integrate a fraction of a second repeatedly.
    outDuty = _duty;
    return true;
  }

  if (_cfg.deadband > 0.0f && std::fabs(error) <= _cfg.deadband) {
    // Inside the band the goal is met: demand goes to the bottom of the range
    // and the stale integral is dropped. This is what the thermal loop never
    // did - it compared `output > 0`, so at exactly the setpoint it switched
    // the SSR on float noise, and the integral it had wound up during the
    // approach kept pushing heat into a chamber that needed none.
    //
    // Dropping the integral (rather than freezing it) is also what stops the
    // overshoot: a frozen I would still be driving the output after the
    // crossing.
    _integral = 0.0f;
    _p = _i = _d = 0.0f;
    _duty = _cfg.outMin;
    _lastError = error;
    _lastSampleMs = nowMs;
    _pwm.setDuty(_duty);
    outDuty = _duty;
    return true;
  }

  bool saturatedHigh = _duty >= _cfg.outMax - 0.001f;
  bool saturatedLow = _duty <= _cfg.outMin + 0.001f;
  bool windingWorse = (saturatedHigh && error > 0.0f) || (saturatedLow && error < 0.0f);

  if (!(_cfg.gateIntegralAtSaturation && windingWorse)) {
    _integral += error * dt;
    if (_integral > _cfg.integralLimit)
      _integral = _cfg.integralLimit;
    if (_integral < -_cfg.integralLimit)
      _integral = -_cfg.integralLimit;
  }

  _p = _cfg.kp * error;
  _i = _cfg.ki * _integral;
  _d = _cfg.useDerivative ? _cfg.kd * ((error - _lastError) / dt) : 0.0f;

  _duty = _p + _i + _d;
  if (_duty > _cfg.outMax)
    _duty = _cfg.outMax;
  if (_duty < _cfg.outMin)
    _duty = _cfg.outMin;

  _lastError = error;
  _lastSampleMs = nowMs;
  _pwm.setDuty(_duty);
  outDuty = _duty;
  return true;
}

void LoopController::outputs(bool &on, unsigned long nowMs) {
  if (_inputFault) {
    // Fail-safe for this tick only; the stage keeps its window state and resumes
    // with the next accepted sample.
    _pwm.setDuty(0.0f);
    on = false;
    return;
  }
  on = _pwm.update(nowMs);
}
