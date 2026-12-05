// PID Autotune - Automatic PID parameter tuning using Step Response method
// Implements a Finite State Machine for offline PID calibration

#ifndef PID_AUTOTUNE_H
#define PID_AUTOTUNE_H

#include "Config.h"
#include <Arduino.h>
#include <vector>


// Autotune states
enum AutotuneState {
  AT_IDLE,        // Normal operation, autotune not active
  AT_CHECK_INIT,  // Checking initial conditions (stability, safety)
  AT_STEP_HEAT,   // Open loop heating (SSR 100%)
  AT_STEP_COOL,   // Open loop cooling (SSR 0%, observing inertia)
  AT_CALCULATION, // Analyzing data and calculating PID parameters
  AT_VALIDATION,  // Testing new parameters in closed loop
  AT_COMMIT,      // Saving parameters to Preferences
  AT_ABORT        // Error state, reverting to previous parameters
};

// Data point structure for temperature sampling
struct DataPoint {
  unsigned long timestamp; // milliseconds since autotune start
  float temperature;       // °C
  bool heaterState;        // SSR state during this sample
};

// FOPDT model parameters (First Order Plus Dead Time)
struct FOPDTModel {
  float deadTime;     // L - seconds
  float timeConstant; // τ - seconds
  float processGain;  // K - °C per % duty cycle
  bool valid;         // true if model was successfully extracted
};

// Autotune results
struct AutotuneResults {
  float Kp;
  float Ki;
  float Kd;
  FOPDTModel model;
  unsigned long timestamp; // when autotune completed
  bool success;
  char errorMessage[64];
};

class PIDAutotune {
public:
  PIDAutotune();

  // Initialization
  void begin();

  // Control methods
  bool startAutotune();
  void abort();
  void update(float currentTemp);

  // Status queries
  AutotuneState getState() const { return _state; }
  // Exposed because "too many oscillations" was the abort reason the old
  // detection produced on a perfectly monotonic temperature curve.
  int getOscillationCount() const { return _oscillationCount; }
  int getProgress() const { return _progress; }
  const char *getStateString() const;
  bool isRunning() const { return _state != AT_IDLE && _state != AT_ABORT; }

  // Results
  AutotuneResults getResults() const { return _results; }
  bool hasValidResults() const { return _results.success; }

  // Data access for logging
  const std::vector<DataPoint> &getData() const { return _dataPoints; }

  // Override control (called by ControlLogic)
  bool getHeaterOverride(bool &state) const;

private:
  // FSM state
  AutotuneState _state;
  AutotuneState _previousState;
  unsigned long _stateStartTime;
  int _progress; // 0-100%

  // Data collection
  std::vector<DataPoint> _dataPoints;
  unsigned long _autotuneStartTime;
  unsigned long _lastSampleTime;
  float _startTemperature;
  float _peakTemperature;

  // Stability check (CHECK_INIT phase)
  float _stabilityCheckStart;
  unsigned long _stabilityCheckStartTime;
  float _minTempDuringStability;
  float _maxTempDuringStability;

  // Step response analysis
  unsigned long _deadTimeEnd; // when temperature started rising
  bool _deadTimeDetected;
  float _stepStartTemp;
  float _stepEndTemp;
  unsigned long _stepStartTime;
  unsigned long _stepEndTime;

  // Validation phase
  float _validationSetpoint;
  unsigned long _validationStartTime;
  float _maxOvershoot;
  int _oscillationCount;
  float _lastValidationTemp;
  // Real reversal detection: direction of travel and when it last changed.
  int _lastDir = 0;
  unsigned long _lastExtremumMs = 0;

  // Previous PID parameters (for rollback)
  float _previousKp;
  float _previousKi;
  float _previousKd;

  // Results
  AutotuneResults _results;

  // File logging
  bool _logFileOpen;

  // State machine methods
  void transitionTo(AutotuneState newState);
  void updateCheckInit(float currentTemp);
  void updateStepHeat(float currentTemp);
  void updateStepCool(float currentTemp);
  void updateCalculation();
  void updateValidation(float currentTemp);
  void updateCommit();
  void updateAbort();

  // Analysis methods
  FOPDTModel extractFOPDTModel();
  void calculatePIDParameters(const FOPDTModel &model);
  bool detectDeadTime(float currentTemp);
  float calculateDerivative(int index);

  // Safety checks
  bool checkSafetyConditions(float currentTemp);

  // Logging
  void initializeLog();
  void logDataPoint(const DataPoint &point);
  void closeLog();

  // Helpers
  void resetData();
  void savePreviousParameters();
  void restorePreviousParameters();
};

#endif // PID_AUTOTUNE_H
