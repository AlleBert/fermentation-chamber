// PID Autotune Implementation
// Step Response method for automatic PID parameter tuning

#include "PIDAutotune.h"
#include "Config.h"
#include "ControlLogic.h"
#include <LittleFS.h>
#include <Preferences.h>
#include <math.h>

extern ControlLogic control;

PIDAutotune::PIDAutotune()
    : _state(AT_IDLE), _previousState(AT_IDLE), _stateStartTime(0),
      _progress(0), _autotuneStartTime(0), _lastSampleTime(0),
      _startTemperature(0), _peakTemperature(0), _stabilityCheckStart(0),
      _stabilityCheckStartTime(0), _minTempDuringStability(999),
      _maxTempDuringStability(-999), _deadTimeEnd(0), _deadTimeDetected(false),
      _stepStartTemp(0), _stepEndTemp(0), _stepStartTime(0), _stepEndTime(0),
      _validationSetpoint(0), _validationStartTime(0), _maxOvershoot(0),
      _oscillationCount(0), _lastValidationTemp(0), _previousKp(0),
      _previousKi(0), _previousKd(0), _logFileOpen(false) {
  _results.success = false;
  _results.Kp = 0;
  _results.Ki = 0;
  _results.Kd = 0;
  _results.timestamp = 0;
  _results.model.valid = false;
  strcpy(_results.errorMessage, "");
}

void PIDAutotune::begin() {
  DEBUG_PRINTLN("PIDAutotune: Initialized");

  // Load previous results from Preferences if available
  Preferences prefs;
  if (prefs.begin("autotune", false)) { // Open in R/W mode to ensure creation
    if (prefs.isKey("success")) {
      _results.success = prefs.getBool("success");
      _results.Kp = prefs.getFloat("Kp", 0);
      _results.Ki = prefs.getFloat("Ki", 0);
      _results.Kd = prefs.getFloat("Kd", 0);
      _results.timestamp = prefs.getULong("timestamp", 0);
      DEBUG_PRINTF("PIDAutotune: Loaded existing results - Kp=%.2f, Ki=%.2f\n",
                   _results.Kp, _results.Ki);
    }
    prefs.end();
  }
}

bool PIDAutotune::startAutotune() {
  if (_state != AT_IDLE) {
    DEBUG_PRINTLN("PIDAutotune: Cannot start - already running");
    return false;
  }

  DEBUG_PRINTLN("PIDAutotune: Starting autotune procedure");

  // Save current PID parameters for rollback
  savePreviousParameters();

  // Reset all data
  resetData();

  // Initialize log file
  initializeLog();

  // Transition to initial state
  transitionTo(AT_CHECK_INIT);

  return true;
}

void PIDAutotune::abort() {
  if (_state == AT_IDLE) {
    return;
  }

  DEBUG_PRINTLN("PIDAutotune: Manual abort requested");
  strcpy(_results.errorMessage, "Manually aborted by user");
  transitionTo(AT_ABORT);
}

void PIDAutotune::update(float currentTemp) {
  if (_state == AT_IDLE) {
    return;
  }

  // Global timeout check
  if (millis() - _autotuneStartTime > AUTOTUNE_MAX_DURATION) {
    DEBUG_PRINTLN("PIDAutotune: Maximum duration exceeded");
    strcpy(_results.errorMessage, "Timeout - exceeded 45 minutes");
    transitionTo(AT_ABORT);
    return;
  }

  // Safety check
  if (!checkSafetyConditions(currentTemp)) {
    DEBUG_PRINTLN("PIDAutotune: Safety check failed");
    strcpy(_results.errorMessage, "Safety limit exceeded");
    transitionTo(AT_ABORT);
    return;
  }

  // State machine
  switch (_state) {
  case AT_CHECK_INIT:
    updateCheckInit(currentTemp);
    break;
  case AT_STEP_HEAT:
    updateStepHeat(currentTemp);
    break;
  case AT_STEP_COOL:
    updateStepCool(currentTemp);
    break;
  case AT_CALCULATION:
    updateCalculation();
    break;
  case AT_VALIDATION:
    updateValidation(currentTemp);
    break;
  case AT_COMMIT:
    updateCommit();
    break;
  case AT_ABORT:
    updateAbort();
    break;
  default:
    break;
  }
}

const char *PIDAutotune::getStateString() const {
  switch (_state) {
  case AT_IDLE:
    return "Idle";
  case AT_CHECK_INIT:
    return "Checking Stability";
  case AT_STEP_HEAT:
    return "Heating";
  case AT_STEP_COOL:
    return "Cooling";
  case AT_CALCULATION:
    return "Calculating Parameters";
  case AT_VALIDATION:
    return "Validating";
  case AT_COMMIT:
    return "Saving";
  case AT_ABORT:
    return "Aborted";
  default:
    return "Unknown";
  }
}

bool PIDAutotune::getHeaterOverride(bool &state) const {
  if (_state == AT_STEP_HEAT) {
    state = true; // Force heater ON
    return true;
  } else if (_state == AT_STEP_COOL) {
    state = false; // Force heater OFF
    return true;
  }
  return false; // No override
}

// ============================================
// State Transition
// ============================================

void PIDAutotune::transitionTo(AutotuneState newState) {
  // The old log called getStateString() twice after _state was already
  // overwritten, so every transition printed "STEP_HEAT -> STEP_HEAT": the
  // journal could not say what had happened.
  const char *from = getStateString();
  _previousState = _state;
  _state = newState;
  _stateStartTime = millis();

  DEBUG_PRINTF("PIDAutotune: %s -> %s\n", from, getStateString());
}

// ============================================
// State Machine Implementations
// ============================================

void PIDAutotune::updateCheckInit(float currentTemp) {
  unsigned long elapsed = millis() - _stateStartTime;

  // First sample
  if (_stabilityCheckStartTime == 0) {
    _stabilityCheckStartTime = millis();
    _stabilityCheckStart = currentTemp;
    _minTempDuringStability = currentTemp;
    _maxTempDuringStability = currentTemp;
    DEBUG_PRINTF("PIDAutotune: Starting stability check at %.2f°C\n",
                 currentTemp);
    return;
  }

  // Track min/max
  if (currentTemp < _minTempDuringStability)
    _minTempDuringStability = currentTemp;
  if (currentTemp > _maxTempDuringStability)
    _maxTempDuringStability = currentTemp;

  float variation = _maxTempDuringStability - _minTempDuringStability;

  // Update progress (0-10%)
  _progress = (elapsed * 10) / AUTOTUNE_STABILITY_TIME;
  if (_progress > 10)
    _progress = 10;

  // Check if stability time elapsed
  if (elapsed >= AUTOTUNE_STABILITY_TIME) {
    if (variation <= AUTOTUNE_STABILITY_THRESHOLD) {
      DEBUG_PRINTF("PIDAutotune: Stability OK (variation: %.2f°C)\n",
                   variation);
      _startTemperature = currentTemp;
      _stepStartTemp = currentTemp;
      _stepStartTime = millis();
      transitionTo(AT_STEP_HEAT);
    } else {
      DEBUG_PRINTF("PIDAutotune: Temperature not stable (variation: %.2f°C)\n",
                   variation);
      strcpy(_results.errorMessage, "Temperature not stable");
      transitionTo(AT_ABORT);
    }
  }
}

void PIDAutotune::updateStepHeat(float currentTemp) {
  unsigned long now = millis();

  // Sample data at regular intervals
  if (now - _lastSampleTime >= AUTOTUNE_SAMPLE_INTERVAL) {
    DataPoint point;
    point.timestamp = now - _autotuneStartTime;
    point.temperature = currentTemp;
    point.heaterState = true;
    _dataPoints.push_back(point);
    logDataPoint(point);
    _lastSampleTime = now;

    // Detect dead time (when temperature starts rising)
    if (!_deadTimeDetected) {
      if (detectDeadTime(currentTemp)) {
        _deadTimeDetected = true;
        _deadTimeEnd = now;
        DEBUG_PRINTF("PIDAutotune: Dead time detected at %lu ms\n",
                     now - _stepStartTime);
      }
    }

    // Track peak
    if (currentTemp > _peakTemperature) {
      _peakTemperature = currentTemp;
    }
  }

  // Update progress (10-50%)
  float tempRise = currentTemp - _stepStartTemp;
  _progress = 10 + (int)((tempRise / AUTOTUNE_STEP_DELTA) * 40);
  if (_progress > 50)
    _progress = 50;

  // Check stop conditions
  if (tempRise >= AUTOTUNE_STEP_DELTA) {
    DEBUG_PRINTF("PIDAutotune: Target temperature rise reached (%.2f°C)\n",
                 tempRise);
    _stepEndTemp = currentTemp;
    _stepEndTime = now;
    transitionTo(AT_STEP_COOL);
  } else if (currentTemp >= TEMP_SAFETY_MAX - 2.0f) {
    DEBUG_PRINTLN("PIDAutotune: Approaching safety limit");
    _stepEndTemp = currentTemp;
    _stepEndTime = now;
    transitionTo(AT_STEP_COOL);
  }
}

void PIDAutotune::updateStepCool(float currentTemp) {
  unsigned long now = millis();
  unsigned long elapsed = now - _stateStartTime;

  // Sample data
  if (now - _lastSampleTime >= AUTOTUNE_SAMPLE_INTERVAL) {
    DataPoint point;
    point.timestamp = now - _autotuneStartTime;
    point.temperature = currentTemp;
    point.heaterState = false;
    _dataPoints.push_back(point);
    logDataPoint(point);
    _lastSampleTime = now;
  }

  // Update progress (50-70%)
  unsigned long heatDuration = _stepEndTime - _stepStartTime;
  // A short or missing step made this 0 and the division below faulted the task.
  unsigned long coolTarget = heatDuration / 2;
  if (coolTarget < AUTOTUNE_MIN_COOL_MS)
    coolTarget = AUTOTUNE_MIN_COOL_MS;
  _progress = 50 + (int)((elapsed * 20) / coolTarget);
  if (_progress > 70)
    _progress = 70;

  // Check if cooling observation complete
  if (elapsed >= coolTarget) {
    DEBUG_PRINTLN("PIDAutotune: Cooling observation complete");
    closeLog();
    transitionTo(AT_CALCULATION);
  }
}

void PIDAutotune::updateCalculation() {
  DEBUG_PRINTLN("PIDAutotune: Analyzing data...");

  _progress = 75;

  // Extract FOPDT model from data
  FOPDTModel model = extractFOPDTModel();

  if (!model.valid) {
    DEBUG_PRINTLN("PIDAutotune: Failed to extract FOPDT model");
    strcpy(_results.errorMessage, "Failed to analyze data");
    transitionTo(AT_ABORT);
    return;
  }

  _results.model = model;

  DEBUG_PRINTF("PIDAutotune: FOPDT Model - L=%.1fs, τ=%.1fs, K=%.3f\n",
               model.deadTime, model.timeConstant, model.processGain);

  // Calculate PID parameters
  calculatePIDParameters(model);

  DEBUG_PRINTF("PIDAutotune: Calculated PID - Kp=%.2f, Ki=%.2f, Kd=%.2f\n",
               _results.Kp, _results.Ki, _results.Kd);

  _progress = 80;

  // Apply new parameters for validation. setPIDParameters can refuse (Task 8):
  // validating against the gains that were actually rejected would report
  // success for a tune that never took effect.
  if (!control.setPIDParameters(_results.Kp, _results.Ki, _results.Kd)) {
    strcpy(_results.errorMessage, "Calculated gains rejected by validation");
    transitionTo(AT_ABORT);
    return;
  }

  // Set validation setpoint (current temp + 2°C)
  _validationSetpoint = _dataPoints.back().temperature + 2.0f;
  control.setTemperatureSetpoint(_validationSetpoint);

  DEBUG_PRINTF("PIDAutotune: Starting validation at setpoint %.1f°C\n",
               _validationSetpoint);

  transitionTo(AT_VALIDATION);
}

void PIDAutotune::updateValidation(float currentTemp) {
  unsigned long elapsed = millis() - _stateStartTime;

  // Update progress (80-95%)
  _progress = 80 + (int)((elapsed * 15) / AUTOTUNE_VALIDATION_TIME);
  if (_progress > 95)
    _progress = 95;

  // Check overshoot
  float overshoot = currentTemp - _validationSetpoint;
  if (overshoot > _maxOvershoot) {
    _maxOvershoot = overshoot;
  }

  if (_maxOvershoot > AUTOTUNE_MAX_OVERSHOOT) {
    DEBUG_PRINTF("PIDAutotune: Excessive overshoot (%.2f°C)\n", _maxOvershoot);
    strcpy(_results.errorMessage, "Excessive overshoot during validation");
    transitionTo(AT_ABORT);
    return;
  }

  // Check for oscillations.
  //
  // The previous test was `prevDelta = _lastValidationTemp - currentTemp`,
  // which is exactly -delta: it reported a reversal on every single sample that
  // moved at all, so a validation run that simply approached its setpoint
  // accumulated 11 "oscillations" and aborted. Real oscillation needs the
  // direction of travel to flip, by more than the noise band, inside the window.
  {
    float delta = currentTemp - _lastValidationTemp;
    if (std::fabs(delta) >= AUTOTUNE_OSC_DEADBAND_C) {
      int dir = delta > 0.0f ? 1 : -1;
      unsigned long since = millis() - _lastExtremumMs;
      if (_lastDir != 0 && dir != _lastDir &&
          since <= AUTOTUNE_OSC_WINDOW_S * 1000UL) {
        _oscillationCount++;
      }
      _lastDir = dir;
      _lastExtremumMs = millis();
    }
    if (_oscillationCount > 10) {
      DEBUG_PRINTLN("PIDAutotune: Excessive oscillations detected");
      strcpy(_results.errorMessage, "Unstable - too many oscillations");
      transitionTo(AT_ABORT);
      return;
    }
  }
  _lastValidationTemp = currentTemp;

  // Check if validation time complete
  if (elapsed >= AUTOTUNE_VALIDATION_TIME) {
    DEBUG_PRINTLN("PIDAutotune: Validation successful");
    transitionTo(AT_COMMIT);
  }
}

void PIDAutotune::updateCommit() {
  DEBUG_PRINTLN("PIDAutotune: Saving parameters to Preferences");

  _progress = 100;

  // Save to Preferences
  Preferences prefs;
  if (prefs.begin("autotune", false)) {
    prefs.putBool("success", true);
    prefs.putFloat("Kp", _results.Kp);
    prefs.putFloat("Ki", _results.Ki);
    prefs.putFloat("Kd", _results.Kd);
    prefs.putULong("timestamp", millis());
    prefs.end();
    DEBUG_PRINTLN("PIDAutotune: Parameters saved successfully");
  }

  // There used to be a second write here into the "pid_params" namespace under
  // the keys Kp/Ki/Kd. ControlLogic reads kp/ki/kd plus a CRC from that
  // namespace, so this never persisted a single byte anyone would read - and a
  // CRC-less key in the same namespace is a trap for whoever computes the
  // checksum next.

  _results.success = true;
  _results.timestamp = millis();

  // Return to idle
  transitionTo(AT_IDLE);

  DEBUG_PRINTLN("PIDAutotune: Complete!");
}

void PIDAutotune::updateAbort() {
  DEBUG_PRINTLN("PIDAutotune: Aborting and restoring previous parameters");

  closeLog();

  // Restore previous PID parameters
  restorePreviousParameters();

  _results.success = false;

  // Return to idle
  transitionTo(AT_IDLE);
}

// ============================================
// Analysis Methods
// ============================================

FOPDTModel PIDAutotune::extractFOPDTModel() {
  FOPDTModel model;
  model.valid = false;

  if (_dataPoints.size() < 10) {
    DEBUG_PRINTLN("PIDAutotune: Insufficient data points");
    return model;
  }

  // Calculate dead time (L)
  if (_deadTimeDetected) {
    model.deadTime = (_deadTimeEnd - _stepStartTime) / 1000.0f; // seconds
  } else {
    DEBUG_PRINTLN("PIDAutotune: Dead time not detected");
    return model;
  }

  // Calculate process gain (K)
  float deltaTemp = _stepEndTemp - _stepStartTemp;
  float dutyCycle = 100.0f; // We used 100% duty cycle
  model.processGain = deltaTemp / dutyCycle;

  // Calculate time constant (τ) - time to reach 63.2% of final value
  float target63 = _stepStartTemp + (deltaTemp * 0.632f);
  unsigned long time63 = 0;

  for (size_t i = 0; i < _dataPoints.size(); i++) {
    if (_dataPoints[i].heaterState && _dataPoints[i].temperature >= target63) {
      time63 = _dataPoints[i].timestamp;
      break;
    }
  }

  if (time63 > 0) {
    model.timeConstant =
        (time63 - (_deadTimeEnd - _autotuneStartTime)) / 1000.0f;
  } else {
    // Fallback: estimate from slope
    model.timeConstant = (_stepEndTime - _deadTimeEnd) / 1000.0f;
  }

  model.valid = true;
  return model;
}

void PIDAutotune::calculatePIDParameters(const FOPDTModel &model) {
  // Cohen-Coon method (simplified for PI controller)
  // Kp = (1.35/K) * (τ/L) * safety_factor
  // Ki = Kp / (2.5 * L)
  // Kd = 0 (we don't use derivative for thermal systems)

  float L = model.deadTime;
  float tau = model.timeConstant;
  float K = model.processGain;

  if (L <= 0 || tau <= 0 || K <= 0) {
    DEBUG_PRINTLN("PIDAutotune: Invalid model parameters");
    _results.Kp = PID_KP; // Fallback to defaults
    _results.Ki = PID_KI;
    _results.Kd = 0;
    return;
  }

  // Calculate with safety factor for conservative tuning
  _results.Kp = (1.35f / K) * (tau / L) * AUTOTUNE_SAFETY_FACTOR;
  _results.Ki = _results.Kp / (2.5f * L);
  _results.Kd = 0;

  // Sanity checks
  if (_results.Kp < 0.1f)
    _results.Kp = 0.1f;
  if (_results.Kp > 10.0f)
    _results.Kp = 10.0f;
  if (_results.Ki < 0.01f)
    _results.Ki = 0.01f;
  if (_results.Ki > 2.0f)
    _results.Ki = 2.0f;
}

bool PIDAutotune::detectDeadTime(float currentTemp) {
  if (_dataPoints.size() < 3) {
    return false;
  }

  // Check if temperature is rising (derivative > threshold)
  float derivative = calculateDerivative(_dataPoints.size() - 1);

  // calculateDerivative() returns °C per SECOND. The old threshold was written
  // as "0.05 °C per sample interval (0.01 °C/s)" but compared against 0.05,
  // i.e. 3 °C/min: a chamber warming at 1.5 °C/min never registered a step and
  // the tune aborted with "Dead time not detected" every time.
  if (derivative * 60.0f > AUTOTUNE_DEADTIME_RATE_C_PER_MIN) {
    return true;
  }

  return false;
}

float PIDAutotune::calculateDerivative(int index) {
  if (index < 2 || index >= (int)_dataPoints.size()) {
    return 0;
  }

  // Simple derivative: (T[i] - T[i-2]) / (2 * dt)
  float dT =
      _dataPoints[index].temperature - _dataPoints[index - 2].temperature;
  float dt = (_dataPoints[index].timestamp - _dataPoints[index - 2].timestamp) /
             1000.0f;

  if (dt > 0) {
    return dT / dt;
  }
  return 0;
}

// ============================================
// Safety
// ============================================

bool PIDAutotune::checkSafetyConditions(float currentTemp) {
  // Check absolute temperature limits
  if (currentTemp >= TEMP_SAFETY_MAX) {
    DEBUG_PRINTF("PIDAutotune: Temperature too high (%.1f°C)\n", currentTemp);
    return false;
  }

  // A cold chamber is exactly when a tune is wanted: after a power cut or a
  // door left open. Refusing below TEMP_SAFETY_MIN meant the one situation the
  // feature exists for was the one it would not run in. What must be refused is
  // starting near the over-temperature latch, where an open-loop 100 % step has
  // no room left.
  if (currentTemp > TEMP_SAFETY_MAX - 5.0f) {
    DEBUG_PRINTF("PIDAutotune: Too warm to start an open-loop step (%.1f°C)\n",
                 currentTemp);
    return false;
  }

  // Check rate of change (thermal runaway detection)
  if (_dataPoints.size() >= 2) {
    float dt = (_dataPoints.back().timestamp -
                _dataPoints[_dataPoints.size() - 2].timestamp) /
               1000.0f;
    float dT = _dataPoints.back().temperature -
               _dataPoints[_dataPoints.size() - 2].temperature;
    float rate = dT / (dt / 60.0f); // °C per minute

    // 2 °C/min aborts a normal 300 W chamber in a 60 L box, so the tune could
    // never complete on real hardware. This is a runaway detector, not a tuning
    // constraint; the absolute ceiling above is what protects the chamber.
    if (dt > 0.0f && rate > AUTOTUNE_MAX_RATE_C_PER_MIN) {
      DEBUG_PRINTF("PIDAutotune: Thermal runaway (%.2f°C/min)\n", rate);
      return false;
    }
  }

  return true;
}

// ============================================
// Logging
// ============================================

void PIDAutotune::initializeLog() {
  // LittleFS initialization is handled in main.cpp
  _logFileOpen = false;

  // Delete old log if exists
  if (LittleFS.exists(AUTOTUNE_LOG_FILE)) {
    LittleFS.remove(AUTOTUNE_LOG_FILE);
  }

  // Create new log file with header
  File file = LittleFS.open(AUTOTUNE_LOG_FILE, FILE_WRITE);
  if (file) {
    file.println("timestamp_ms,temperature,state,heater_state");
    file.close();
    _logFileOpen = true;
    DEBUG_PRINTLN("PIDAutotune: Log file created");
  } else {
    DEBUG_PRINTLN("PIDAutotune: Failed to create log file");
    _logFileOpen = false;
  }
}

void PIDAutotune::logDataPoint(const DataPoint &point) {
  if (!_logFileOpen) {
    return;
  }

  File file = LittleFS.open(AUTOTUNE_LOG_FILE, FILE_APPEND);
  if (file) {
    file.printf("%lu,%.2f,%s,%d\n", point.timestamp, point.temperature,
                getStateString(), point.heaterState ? 1 : 0);
    file.close();
  }
}

void PIDAutotune::closeLog() {
  if (_logFileOpen) {
    DEBUG_PRINTLN("PIDAutotune: Log file closed");
    _logFileOpen = false;
  }
}

// ============================================
// Helpers
// ============================================

void PIDAutotune::resetData() {
  _dataPoints.clear();
  _dataPoints.reserve(600); // 20 min cap @ 5 s = 240 points; the slack is idle heap

  _autotuneStartTime = millis();
  _lastSampleTime = 0;
  _startTemperature = 0;
  _peakTemperature = 0;
  _stabilityCheckStart = 0;
  _stabilityCheckStartTime = 0;
  _minTempDuringStability = 999;
  _maxTempDuringStability = -999;
  _deadTimeEnd = 0;
  _deadTimeDetected = false;
  _stepStartTemp = 0;
  _stepEndTemp = 0;
  _stepStartTime = 0;
  _stepEndTime = 0;
  _validationSetpoint = 0;
  _validationStartTime = 0;
  _maxOvershoot = 0;
  _oscillationCount = 0;
  _lastValidationTemp = 0;
  _progress = 0;

  _results.success = false;
  strcpy(_results.errorMessage, "");
}

void PIDAutotune::savePreviousParameters() {
  control.getPIDParameters(_previousKp, _previousKi, _previousKd);
  DEBUG_PRINTF("PIDAutotune: Saved previous PID - Kp=%.2f, Ki=%.2f, Kd=%.2f\n",
               _previousKp, _previousKi, _previousKd);
}

void PIDAutotune::restorePreviousParameters() {
  control.setPIDParameters(_previousKp, _previousKi, _previousKd);
  DEBUG_PRINTF(
      "PIDAutotune: Restored previous PID - Kp=%.2f, Ki=%.2f, Kd=%.2f\n",
      _previousKp, _previousKi, _previousKd);
}
