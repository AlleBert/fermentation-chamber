// Control Logic - PID and ON/OFF control for temperature and humidity
// Manages setpoints and control algorithms

#ifndef CONTROL_LOGIC_H
#define CONTROL_LOGIC_H

#include "Config.h"
#include "HumidityTypes.h"
#include "LoopController.h"
#include <Arduino.h>

enum ControlMode { MODE_AUTO, MODE_MANUAL };

// Forward declarations
class PIDAutotune;
class HumidityControl;

class ControlLogic {
public:
  ControlLogic();

  // Initialization
  void begin();

  // Setpoint management
  // One rule for both transports (REST and MQTT call the same code):
  // 0 (or below 0.1) disables the loop; anything else must already be inside
  // the range. The old behaviour clamped silently, so a client asking for 5 C
  // was told 15 C and saw a 200.
  static bool isTemperatureSetpointValid(float temp) {
    return temp < 0.1f || (temp >= TEMP_MIN && temp <= TEMP_MAX);
  }
  static bool isHumiditySetpointValid(float hum) {
    return hum < 0.1f || (hum >= HUMIDITY_MIN && hum <= HUMIDITY_MAX);
  }

  bool setTemperatureSetpoint(float temp);
  bool setHumiditySetpoint(float humidity);
  float getTemperatureSetpoint();
  float getHumiditySetpoint();

  // Mode management
  bool setMode(ControlMode mode);
  ControlMode getMode();

  // Humidity PI tuning (Parity with Thermal PID)
  bool setHumidityPIParameters(float kp, float ki, uint64_t version = 0);
  void getHumidityPIParameters(float &kp, float &ki, uint64_t &version);

  // Humidity Autotune Access
  bool startHumidityAutotune();
  void abortHumidityAutotune();

  // Drop integrators and duty windows. Called when control resumes after an
  // emergency latch: wind-up collected while the actuators were forbidden must
  // not be paid for once they are allowed again.
  void resetControlState();
  bool isHumidityAutotuneRunning();
  HumAutotuneResults getHumidityAutotuneResults();


  // Control update (call with current readings)
  void update(float currentTemp, float currentHumidity, bool &heaterOutput,
              bool &humidifierOutput);

  // PID tuning (with versioning support)
  bool setPIDParameters(float kp, float ki, float kd, uint64_t version = 0);
  void getPIDParameters(float &kp, float &ki, float &kd);
  void getPIDParameters(float &kp, float &ki, float &kd, uint64_t &version);
  uint32_t getFwSeq() const { return currentFwSeq; }

  // PID Hardening and Monitoring
  bool validatePID(float kp, float ki, float kd);
  uint32_t calculatePIDChecksum(float kp, float ki, float kd);

  struct Metrics {
    uint32_t totalWrites = 0;
    uint32_t failedWrites = 0;
    uint32_t crcErrors = 0;
  } metrics;

  // Manual control (only works in MANUAL mode)
  bool setManualHeater(bool state);
  bool setManualHumidifier(bool state);

  // Program Management
  bool startProgram(const String &name, float temp, float humidity,
                    uint32_t durationMinutes);
  void stopProgram();
  // Time-aware: a program whose minutes have run out is not active, whether or
  // not update() has noticed yet. The status payload used to report
  // active:true with remaining:0 whenever the loop was not running (system off,
  // sensor unhealthy, safety latched) - exactly when nobody is looking at the
  // loop.
  // -------------------------------------------------- persisted intent + re-arm
  // Setpoints and mode survive a reboot; the outputs do not. After any power
  // cycle the chamber waits for a human before it drives 230 V again.
  bool saveConfig();
  bool loadConfig();
  bool isAwaitingRearm() const { return _awaitingRearm; }
  void confirmRearm();

  bool isProgramActive() const {
    if (!programActive)
      return false;
    return (unsigned long)((uint32_t)millis() - (uint32_t)programStartTime) /
             1000UL <
           programDurationSec;
  }
  String getProgramName() const { return programName; }
  uint32_t getProgramRemainingSeconds() const;

  // Persistence
  void loadProgramState();
  void saveConfigDebounced();
  bool loadConfigFromFlash();
  void saveProgramState();
  void clearProgramState();

  // Manual Controls (setpoints forced to 0 if system is OFF)
  void setAutotuneOverride(bool enable, bool heaterState = false);
  bool isAutotuneOverride() const { return autotuneOverride; }
  // The last client version the device accepted. Sending 0 on a device-
  // originated publish made every open cloud tab drop it forever.
  uint64_t getLastAppliedVersion() const { return lastAppliedVersion; }

  // PID Debugging
  void getPIDDebug(float &p, float &i, float &d, float &output) {
    p = _thermal.pTerm();
    i = _thermal.iTerm();
    d = _thermal.dTerm();
    output = _thermal.output();
  }
  void getHumidityDebug(float &dc, float &integral);

  // Allow PIDAutotune and HumidityControl to access private members
  friend class PIDAutotune;
  friend class HumidityControl;

private:
  // Setpoints
  float tempSetpoint;
  float humiditySetpoint;

  // Control mode
  ControlMode mode;

  // Program state
  bool programActive;
  bool _awaitingRearm = true;
  bool _cfgDirty = false;
  unsigned long _lastCfgChangeMs = 0;
  String programName;
  unsigned long programStartTime;
  uint32_t programDurationSec;

  // PID parameters
  float pidKp, pidKi, pidKd;

  // PID Versioning and Persistence
  uint64_t lastAppliedVersion;
  uint32_t currentFwSeq;
  bool isPidDirty;
  unsigned long lastPidUpdateMillis;
  static const unsigned long PID_SAVE_DEBOUNCE_MS = 5000; // 5 seconds

  // PID state
  LoopController _thermal;
  float pidLastError;
  unsigned long pidLastTime;

  // Manual states
  bool manualHeater;
  bool manualHumidifier;

  // Autotune override
  bool autotuneOverride;
  bool autotuneHeaterState;

  // PID debug values


  // Control methods
  bool computeTemperatureControl(float current, float setpoint);
  static LoopConfig makeThermalConfig(float kp, float ki, float kd);

  float computePID(float current, float setpoint);

  // PID Persistence (async)
  void savePIDParametersToFlash();
  void loadPIDParametersFromFlash();

  // Humidity Control System (Temporal PI)
  HumidityControl *humidityControl;

  // Timing
  unsigned long lastControlUpdate;
};

#endif // CONTROL_LOGIC_H
