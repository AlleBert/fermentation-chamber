#include "HumidityControl.h"
#include <Preferences.h>
#include <algorithm>
#include <rom/crc.h>

HumidityControl::HumidityControl()
    : _kp(HUM_PI_KP), _ki(HUM_PI_KI), _currentVersion(0) {
  _results = HumAutotuneResults{};
  // The refusal has to be readable by whoever asks for the results, not only by
  // whoever tries to start it.
  strncpy(_results.errorMessage, autotuneReason(),
          sizeof(_results.errorMessage) - 1);
}

LoopConfig HumidityControl::makeConfig(float kp, float ki) {
  LoopConfig c;
  c.kp = kp;
  c.ki = ki;
  c.kd = 0.0f; // no derivative: this plant is slow and the signal is noisy
  c.deadband = HUM_DEADBAND_PCT;
  c.outMin = 0.0f;
  c.outMax = 100.0f;
  c.windowMs = HUM_PWM_WINDOW_MS;
  c.minOnMs = HUM_MIN_ON_MS;
  c.minOffMs = HUM_MIN_OFF_MS;
  c.medianTaps = 3;
  c.inputMin = 0.0f;
  c.inputMax = 100.0f;
  c.gateIntegralAtSaturation = true;
  c.useDerivative = false;
  c.integralLimit = 25.0f;
  return c;
}

void HumidityControl::begin() {
  DEBUG_PRINTLN("[HUM] Initializing Humidity Control...");
  loadParams();
  _loop.begin(makeConfig(_kp, _ki));
}

bool HumidityControl::update(float rawHumidity, float setpoint, bool &output) {
  unsigned long now = millis();

  // 0 means "off". Crossing that boundary restarts the loop instead of letting
  // it integrate toward a setpoint nobody asked for.
  if (setpoint < 0.1f) {
    if (_loop.currentSetpoint() >= 0.1f)
      _loop.setpoint(0.0f);
    output = false;
    return true;
  }

  if (std::fabs(setpoint - _loop.currentSetpoint()) > 0.001f)
    _loop.setpoint(setpoint);

  float duty = 0.0f;
  // sample() runs the firewall before the median filter; a rejected reading
  // leaves the ring and the integral alone and forces the output off this tick.
  bool accepted = _loop.sample(rawHumidity, now, duty);
  _loop.outputs(output, now);
  return accepted;
}

bool HumidityControl::startAutotune() {
  // There is no step-response sampling behind this call. The stub used to run
  // the phase timings, set _results.success = true and persist the gains
  // unchanged - it told the operator a tuning had happened when nothing was
  // measured.
  DEBUG_PRINTLN("[HUM-AT] refused: no step-response sampling is implemented");
  return false;
}

void HumidityControl::abortAutotune() {
  DEBUG_PRINTLN("[HUM-AT] refused: no autotune to abort");
}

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
  _loop.tune(kp, ki, 0.0f); // also zeroes the integral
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
