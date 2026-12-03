#include "HumidityControl.h"
#include <Preferences.h>
#include <algorithm>
#include <rom/crc.h>

HumidityControl::HumidityControl()
    : _kp(HUM_PI_KP), _ki(HUM_PI_KI), _integral(0.0f), _lastFilteredRH(0.0f),
      _lastUpdateTime(0), _currentVersion(0), _sampleIdx(0),
      _currentDutyCycle(0.0f), _windowStartTime(0), _atState(H_AT_IDLE) {
  for (int i = 0; i < 3; i++)
    _samples[i] = 0.0f;
  // The struct's own default members already zero this; the assignment states
  // the intent at the site that a caller would trust.
  _results = HumAutotuneResults{};
}

void HumidityControl::begin() {
  DEBUG_PRINTLN("[HUM] Initializing Humidity Control...");
  loadParams();
  _lastUpdateTime = millis();
}

bool HumidityControl::update(float rawHumidity, float setpoint, bool &output) {
  float filteredRH = applyMedianFilter(rawHumidity);
  unsigned long now = millis();
  float dt = (float)(now - _lastUpdateTime) / 1000.0f;
  _lastUpdateTime = now;

  // Input Sanitization / Firewall
  if (isnan(rawHumidity) || rawHumidity < 0.0f || rawHumidity > 100.0f) {
    DEBUG_PRINTLN("[HUM] Error: Invalid sensor reading, forcing OFF safely.");
    _currentDutyCycle = 0.0f;
    _integral = 0.0f; // Reset integral to prevent windup during sensor outage
    output = false;   // Fail-safe state
    return false;
  }

  if (isAutotuneRunning()) {
    handleAutotune(filteredRH);
    // In autotune, handleAutotune sets _currentDutyCycle
  } else {
    // PI Control Logic
    if (setpoint < 0.1f) {
      _currentDutyCycle = 0.0f;
      _integral = 0.0f;
    } else {
      float error = setpoint - filteredRH;

      // 1% Deadband
      if (abs(error) > 1.0f) {
        // Integral with Anti-Windup (conditional integration)
        if (_currentDutyCycle > 0.0f && _currentDutyCycle < 100.0f) {
          _integral += error * dt;
        }
        _integral = constrain(_integral, -25.0f, 25.0f);

        _currentDutyCycle = (_kp * error) + (_ki * _integral);
        _currentDutyCycle = constrain(_currentDutyCycle, 0.0f, 100.0f);
      }
    }
  }

  // Actuation via Temporal PWM
  output = computeTemporalPWM(_currentDutyCycle);
  return output;
}

float HumidityControl::applyMedianFilter(float raw) {
  _samples[_sampleIdx] = raw;
  _sampleIdx = (_sampleIdx + 1) % 3;

  float sorted[3] = {_samples[0], _samples[1], _samples[2]};
  std::sort(sorted, sorted + 3);
  return sorted[1];
}

bool HumidityControl::computeTemporalPWM(float dutyCycle) {
  unsigned long now = millis();
  if (now - _windowStartTime >= TW_DURATION) {
    _windowStartTime = now;
  }

  unsigned long onTime = (dutyCycle / 100.0f) * TW_DURATION;

  // Safety: Min 500ms pulse, but only if DC > 0
  if (dutyCycle > 0.0f && onTime < 500)
    onTime = 500;
  // Safety: If DC is 100%, allow full window, but main update should handle max
  // pulse logic elsewhere

  return (now - _windowStartTime < onTime);
}

void HumidityControl::handleAutotune(float filteredRH) {
  unsigned long now = millis();
  unsigned long elapsed = now - _atStateStartTime;

  switch (_atState) {
  case H_AT_BASELINE:
    _currentDutyCycle = 0.0f;
    if (elapsed > HUM_AT_BASELINE_MS) {
      _atState = H_AT_STEP_ON;
      _atStateStartTime = now;
      DEBUG_PRINTLN("[HUM-AT] Baseline OK, starting STEP_ON");
    }
    break;

  case H_AT_STEP_ON:
    _currentDutyCycle = 100.0f;
    if (elapsed > HUM_AT_STEP_ON_MS) {
      _atState = H_AT_OBSERVE;
      _atStateStartTime = now;
      _currentDutyCycle = 0.0f;
      DEBUG_PRINTLN("[HUM-AT] Pulse finished, observing rise");
    }
    break;

  case H_AT_OBSERVE:
    _currentDutyCycle = 0.0f;
    // Sampling for analysis would happen here
    if (elapsed > HUM_AT_OBSERVE_MS) {
      _atState = H_AT_CALCULATE;
      _atStateStartTime = now;
    }
    break;

  case H_AT_CALCULATE:
    // Simplified calculation for now
    _results.success = true;
    _atState = H_AT_COMMIT;
    break;

  case H_AT_COMMIT:
    saveParams();
    _atState = H_AT_IDLE;
    break;

  case H_AT_ABORT:
    _currentDutyCycle = 0.0f;
    _atState = H_AT_IDLE;
    break;

  default:
    break;
  }
}

bool HumidityControl::startAutotune() {
  if (isAutotuneRunning())
    return false;
  _atState = H_AT_BASELINE;
  _atStartTime = millis();
  _atStateStartTime = _atStartTime;
  _atData.clear();
  return true;
}

void HumidityControl::abortAutotune() { _atState = H_AT_ABORT; }

bool HumidityControl::setPIParameters(float kp, float ki, uint64_t version) {
  // These gains drive the piezo duty cycle and are persisted to NVS. Nothing
  // checked them before: -1 and NaN were accepted and stored.
  if (isnan(kp) || isnan(ki) || kp < 0.0f || ki < 0.0f || kp > 1000.0f ||
      ki > 1000.0f) {
    DEBUG_PRINTLN("[HUM] PI parameters rejected: out of range 0..1000");
    return false;
  }
  if (version != 0 && version < _currentVersion)
    return false;
  _kp = kp;
  _ki = ki;
  _currentVersion = version;
  _integral = 0.0f; // Reset integral to prevent windup on parameter change
  saveParams();
  return true;
}

void HumidityControl::getPIParameters(float &kp, float &ki, uint64_t &version) {
  kp = _kp;
  ki = _ki;
  version = _currentVersion;
}

uint32_t HumidityControl::calculateChecksum(float kp, float ki) {
  float params[2] = {kp, ki};
  return crc32_le(0, (uint8_t *)params, sizeof(params));
}

void HumidityControl::saveParams() {
  Preferences prefs;
  if (!prefs.begin("hum_params", false)) {
    DEBUG_PRINTLN("[HUM] NVS Error: Could not open preferences for writing!");
    return;
  }

  // existing put logic follows...
  prefs.putFloat("kp", _kp);
  prefs.putFloat("ki", _ki);
  prefs.putUInt("crc", calculateChecksum(_kp, _ki));
  prefs.putULong64("ver", _currentVersion);
  prefs.end();
  DEBUG_PRINTF("[HUM] Params saved: Kp=%.2f, Ki=%.2f\n", _kp, _ki);
}

void HumidityControl::loadParams() {
  Preferences prefs;
  // Defensive NVS: If begin() fails (e.g. partition error), strict fallback to
  // defaults
  if (!prefs.begin("hum_params", true)) {
    DEBUG_PRINTLN(
        "[HUM] NVS namespace empty or unavailable - using defaults");
    _kp = HUM_PI_KP;
    _ki = HUM_PI_KI;
    return;
  }

  if (true) { // scoping block to match previous logic structure if needed, or
              // just proceed
    float k[2];
    k[0] = prefs.getFloat("kp", HUM_PI_KP);
    k[1] = prefs.getFloat("ki", HUM_PI_KI);
    uint32_t savedCrc = prefs.getUInt("crc", 0);
    _currentVersion = prefs.getULong64("ver", 0);

    if (savedCrc != 0 && calculateChecksum(k[0], k[1]) == savedCrc) {
      _kp = k[0];
      _ki = k[1];
      // _currentVersion = prefs.getULong64("ver", 0); // DISABLED: Start with 0
      // (RAM logic)
      _currentVersion = 0;
      DEBUG_PRINTF("[HUM] Params loaded (CRC OK): Kp=%.2f, Ki=%.2f\n", _kp,
                   _ki);
    } else if (savedCrc == 0) {
      _kp = HUM_PI_KP;
      _ki = HUM_PI_KI;
      DEBUG_PRINTLN("[HUM] NVS namespace empty - using defaults");
    } else {
      _kp = HUM_PI_KP;
      _ki = HUM_PI_KI;
      DEBUG_PRINTLN("[HUM] CRC mismatch - using defaults");
    }
    prefs.end();
  }
}
