// Control Logic Implementation
// PID temperature control and ON/OFF humidity control

#include "ControlLogic.h"
#include <Preferences.h>

ControlLogic::ControlLogic()
    : tempSetpoint(TEMP_SETPOINT_DEFAULT),
      humiditySetpoint(HUMIDITY_SETPOINT_DEFAULT), mode(MODE_AUTO),
      pidKp(PID_KP), pidKi(PID_KI), pidKd(PID_KD), pidIntegral(0.0f),
      pidLastError(0.0f), pidLastTime(0), manualHeater(false),
      manualHumidifier(false), autotuneOverride(false),
      autotuneHeaterState(false), lastControlUpdate(0) {}

void ControlLogic::begin() {
  DEBUG_PRINTLN("Initializing Control Logic...");

  // Load PID parameters from Preferences if available
  Preferences prefs;
  if (prefs.begin("pid_params", true)) {
    if (prefs.isKey("Kp")) {
      pidKp = prefs.getFloat("Kp", PID_KP);
      pidKi = prefs.getFloat("Ki", PID_KI);
      pidKd = prefs.getFloat("Kd", PID_KD);
      DEBUG_PRINTLN("Loaded PID parameters from Preferences");
    }
    prefs.end();
  }

  pidLastTime = millis();
  DEBUG_PRINTF("Setpoints: Temp=%.1f°C, Humidity=%.1f%%\n", tempSetpoint,
               humiditySetpoint);
  DEBUG_PRINTF("PID: Kp=%.2f, Ki=%.2f, Kd=%.2f\n", pidKp, pidKi, pidKd);
}

void ControlLogic::setTemperatureSetpoint(float temp) {
  // Allow 0.0 as a special "OFF" value, otherwise clamp to safety range
  if (temp < 0.1f) {
    tempSetpoint = 0.0f;
  } else {
    tempSetpoint = constrain(temp, TEMP_MIN, TEMP_MAX);
  }
  DEBUG_PRINTF("Temperature setpoint: %.1f°C\n", tempSetpoint);

  // Reset PID integral when setpoint changes
  pidIntegral = 0.0f;
}

void ControlLogic::setHumiditySetpoint(float humidity) {
  // Allow 0.0 as a special "OFF" value, otherwise clamp to safety range
  if (humidity < 0.1f) {
    humiditySetpoint = 0.0f;
  } else {
    humiditySetpoint = constrain(humidity, HUMIDITY_MIN, HUMIDITY_MAX);
  }
  DEBUG_PRINTF("Humidity setpoint: %.1f%%\n", humiditySetpoint);
}

float ControlLogic::getTemperatureSetpoint() { return tempSetpoint; }

float ControlLogic::getHumiditySetpoint() { return humiditySetpoint; }

void ControlLogic::setMode(ControlMode newMode) {
  if (mode != newMode) {
    mode = newMode;
    DEBUG_PRINTF("Control mode: %s\n", mode == MODE_AUTO ? "AUTO" : "MANUAL");

    // Reset PID when switching to auto
    if (mode == MODE_AUTO) {
      pidIntegral = 0.0f;
      pidLastError = 0.0f;
    }
  }
}

ControlMode ControlLogic::getMode() { return mode; }

void ControlLogic::update(float currentTemp, float currentHumidity,
                          bool &heaterOutput, bool &humidifierOutput) {
  // Rate limiting
  if (millis() - lastControlUpdate < CONTROL_UPDATE_INTERVAL) {
    return;
  }
  lastControlUpdate = millis();

  // Check for autotune override first
  if (autotuneOverride) {
    heaterOutput = autotuneHeaterState;
    humidifierOutput = false; // Always off during autotune
    return;
  }

  if (mode == MODE_AUTO) {
    // Automatic control
    heaterOutput = computeTemperatureControl(currentTemp, tempSetpoint);
    humidifierOutput =
        computeHumidityControl(currentHumidity, humiditySetpoint);
  } else {
    // Manual control
    heaterOutput = manualHeater;
    humidifierOutput = manualHumidifier;
  }
}

bool ControlLogic::computeTemperatureControl(float current, float setpoint) {
  // Simple ON/OFF control with hysteresis
  // For more advanced control, use the PID method below

  float error = setpoint - current;

  if (error > TEMP_HYSTERESIS) {
    return true; // Turn heater ON
  } else if (error < -TEMP_HYSTERESIS) {
    return false; // Turn heater OFF
  }

  // Within hysteresis band - maintain current state
  // This is handled by the caller maintaining the previous state
  return (error > 0); // Simple decision based on error sign
}

float ControlLogic::computePID(float current, float setpoint) {
  // PID calculation (for advanced temperature control)
  unsigned long now = millis();
  float dt = (now - pidLastTime) / 1000.0f; // Convert to seconds

  if (dt < 0.1f) {
    return 0.0f; // Too soon, skip calculation
  }

  float error = setpoint - current;

  // Proportional term
  float P = pidKp * error;

  // Integral term with anti-windup
  pidIntegral += error * dt;
  pidIntegral = constrain(pidIntegral, -50.0f, 50.0f); // Anti-windup
  float I = pidKi * pidIntegral;

  // Derivative term
  float derivative = (error - pidLastError) / dt;
  float D = pidKd * derivative;

  // Calculate output
  float output = P + I + D;
  output = constrain(output, PID_OUTPUT_MIN, PID_OUTPUT_MAX);

  // Update state
  pidLastError = error;
  pidLastTime = now;

  return output;
}

bool ControlLogic::computeHumidityControl(float current, float setpoint) {
  // ON/OFF control with hysteresis
  float error = setpoint - current;

  if (error > HUMIDITY_HYSTERESIS) {
    return true; // Turn humidifier ON
  } else if (error < -HUMIDITY_HYSTERESIS) {
    return false; // Turn humidifier OFF
  }

  return (error > 0);
}

void ControlLogic::setPIDParameters(float kp, float ki, float kd) {
  pidKp = kp;
  pidKi = ki;
  pidKd = kd;

  // Reset integral when parameters change
  pidIntegral = 0.0f;

  DEBUG_PRINTF("PID updated: Kp=%.2f, Ki=%.2f, Kd=%.2f\n", pidKp, pidKi, pidKd);
}

void ControlLogic::getPIDParameters(float &kp, float &ki, float &kd) {
  kp = pidKp;
  ki = pidKi;
  kd = pidKd;
}

bool ControlLogic::setManualHeater(bool state) {
  if (mode != MODE_MANUAL) {
    DEBUG_PRINTLN("Cannot set manual heater in AUTO mode");
    return false;
  }

  manualHeater = state;
  DEBUG_PRINTF("Manual heater: %s\n", state ? "ON" : "OFF");
  return true;
}

bool ControlLogic::setManualHumidifier(bool state) {
  if (mode != MODE_MANUAL) {
    DEBUG_PRINTLN("Cannot set manual humidifier in AUTO mode");
    return false;
  }

  manualHumidifier = state;
  DEBUG_PRINTF("Manual humidifier: %s\n", state ? "ON" : "OFF");
  return true;
}

void ControlLogic::setAutotuneOverride(bool enable, bool heaterState) {
  autotuneOverride = enable;
  autotuneHeaterState = heaterState;

  if (enable) {
    DEBUG_PRINTF("Autotune override enabled - heater: %s\n",
                 heaterState ? "ON" : "OFF");
  } else {
    DEBUG_PRINTLN("Autotune override disabled");
  }
}
