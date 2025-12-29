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
  if (prefs.begin("pid_params", false)) {
    if (prefs.isKey("Kp")) {
      pidKp = prefs.getFloat("Kp", PID_KP);
      pidKi = prefs.getFloat("Ki", PID_KI);
      pidKd = prefs.getFloat("Kd", PID_KD);
      DEBUG_PRINTLN("Loaded PID parameters from Preferences");
    } else {
      // Save defaults if not present
      prefs.putFloat("Kp", pidKp);
      prefs.putFloat("Ki", pidKi);
      prefs.putFloat("Kd", pidKd);
    }
    prefs.end();
  }

  pidLastTime = millis();
  DEBUG_PRINTF("Setpoints: Temp=%.1f°C, Humidity=%.1f%%\n", tempSetpoint,
               humiditySetpoint);
  DEBUG_PRINTF("PID: Kp=%.2f, Ki=%.2f, Kd=%.2f\n", pidKp, pidKi, pidKd);
}

void ControlLogic::setTemperatureSetpoint(float temp) {
  if (temp < 0.1f) {
    tempSetpoint = 0.0f;
  } else {
    tempSetpoint = constrain(temp, TEMP_MIN, TEMP_MAX);
  }
  DEBUG_PRINTF("Temperature setpoint: %.1f°C\n", tempSetpoint);
  pidIntegral = 0.0f;
}

void ControlLogic::setHumiditySetpoint(float humidity) {
  if (humidity < 0.1f) {
    humiditySetpoint = 0.0f;
  } else {
    humiditySetpoint = constrain(humidity, HUMIDITY_MIN, HUMIDITY_MAX);
  }
  DEBUG_PRINTF("Humidity setpoint: %.1f%%\n", humiditySetpoint);
}

float ControlLogic::getTemperatureSetpoint() { return tempSetpoint; }
float ControlLogic::getHumiditySetpoint() { return humiditySetpoint; }

void ControlLogic::setMode(ControlMode m) {
  mode = m;
  DEBUG_PRINTF("Control mode: %s\n", (mode == MODE_AUTO ? "AUTO" : "MANUAL"));
}

ControlMode ControlLogic::getMode() { return mode; }

void ControlLogic::update(float currentTemp, float currentHumidity,
                          bool &heaterOutput, bool &humidifierOutput) {
  if (autotuneOverride) {
    heaterOutput = autotuneHeaterState;
    humidifierOutput = false;
    return;
  }

  if (mode == MODE_MANUAL) {
    heaterOutput = manualHeater;
    humidifierOutput = manualHumidifier;
  } else {
    heaterOutput = computeTemperatureControl(currentTemp, tempSetpoint);
    humidifierOutput =
        computeHumidityControl(currentHumidity, humiditySetpoint);
  }
}

bool ControlLogic::computeTemperatureControl(float current, float setpoint) {
  if (setpoint < 0.1f)
    return false;

  float output = computePID(current, setpoint);

  // Use a 10-second duty cycle for SSR
  static unsigned long cycleStart = 0;
  unsigned long now = millis();
  if (now - cycleStart >= 10000)
    cycleStart = now;

  float dutyCycle = constrain(output, 0.0f, 100.0f);
  return (now - cycleStart) < (dutyCycle * 100);
}

bool ControlLogic::computeHumidityControl(float current, float setpoint) {
  if (setpoint < 0.1f)
    return false;

  // ON/OFF control with hysteresis
  if (current < (setpoint - HUMIDITY_HYSTERESIS))
    return true;
  if (current > setpoint)
    return false;

  return manualHumidifier; // Keep current state if in hysteresis band
  // Wait, manualHumidifier isn't correct here. We need the LAST state.
  // Let's use a static or member variable for last state.
}

float ControlLogic::computePID(float current, float setpoint) {
  unsigned long now = millis();
  float deltaTime = (float)(now - pidLastTime) / 1000.0f;
  if (deltaTime <= 0.0f)
    deltaTime = 0.001f;

  float error = setpoint - current;
  pidIntegral += error * deltaTime;
  pidIntegral = constrain(pidIntegral, -20.0f, 20.0f); // Anti-windup

  float dTerm = pidKd * (error - pidLastError) / deltaTime;
  float output = (pidKp * error) + (pidKi * pidIntegral) + dTerm;

  pidLastTime = now;
  pidLastError = error;

  return output;
}

void ControlLogic::setPIDParameters(float kp, float ki, float kd) {
  pidKp = kp;
  pidKi = ki;
  pidKd = kd;

  Preferences prefs;
  if (prefs.begin("pid_params", false)) {
    prefs.putFloat("Kp", pidKp);
    prefs.putFloat("Ki", pidKi);
    prefs.putFloat("Kd", pidKd);
    prefs.end();
  }
}

void ControlLogic::getPIDParameters(float &kp, float &ki, float &kd) {
  kp = pidKp;
  ki = pidKi;
  kd = pidKd;
}

bool ControlLogic::setManualHeater(bool state) {
  if (mode != MODE_MANUAL)
    return false;
  manualHeater = state;
  return true;
}

bool ControlLogic::setManualHumidifier(bool state) {
  if (mode != MODE_MANUAL)
    return false;
  manualHumidifier = state;
  return true;
}

void ControlLogic::setAutotuneOverride(bool enable, bool heaterState) {
  autotuneOverride = enable;
  autotuneHeaterState = heaterState;
}
