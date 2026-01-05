#include "ControlLogic.h"
#include <ArduinoJson.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <memory>

ControlLogic::ControlLogic()
    : tempSetpoint(TEMP_SETPOINT_DEFAULT),
      humiditySetpoint(HUMIDITY_SETPOINT_DEFAULT), mode(MODE_AUTO),
      pidKp(PID_KP), pidKi(PID_KI), pidKd(PID_KD), pidIntegral(0.0f),
      pidLastError(0.0f), pidLastTime(0), manualHeater(false),
      manualHumidifier(false), autotuneOverride(false),
      autotuneHeaterState(false), lastControlUpdate(0), programActive(false),
      programName(""), programStartTime(0), programDurationSec(0) {}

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

  // Load saved program if exists
  loadProgramState();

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
  DEBUG_PRINTF("[CONTROLLOGIC] Temp setpoint updated: %.1f\xC2\xB0\x43\n",
               tempSetpoint);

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
  DEBUG_PRINTF("[CONTROLLOGIC] Humidity setpoint updated: %.1f%%\n",
               humiditySetpoint);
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
  // Rate limiting for control updates
  if (millis() - lastControlUpdate < CONTROL_UPDATE_INTERVAL) {
    return;
  }
  lastControlUpdate = millis();

  // Check program expiration
  if (programActive) {
    unsigned long elapsed = (millis() - programStartTime) / 1000;
    if (elapsed >= programDurationSec) {
      DEBUG_PRINTF("Program '%s' finished!\n", programName.c_str());
      stopProgram();
    } else {
      // Periodic save every 5 minutes (300 seconds)
      static unsigned long lastSave = 0;
      if (millis() - lastSave > 300000) {
        lastSave = millis();
        saveProgramState();
      }
    }
  }

  // Check for autotune override first
  if (autotuneOverride) {
    heaterOutput = autotuneHeaterState;
    humidifierOutput = false; // Always off during autotune
    return;
  }

  if (mode == MODE_AUTO) {
    // Automatic control - Temperature uses PID
    heaterOutput = computeTemperatureControl(currentTemp, tempSetpoint);
    // Humidity uses simple Hysteresis
    humidifierOutput =
        computeHumidityControl(currentHumidity, humiditySetpoint);
  } else {
    // Manual control
    heaterOutput = manualHeater;
    humidifierOutput = manualHumidifier;
  }
}

bool ControlLogic::computeTemperatureControl(float current, float setpoint) {
  if (setpoint < 0.1f) {
    return false; // OFF
  }

  // Calculate PID output
  float output = computePID(current, setpoint);

  // For simplicity with regular SSR, we treat PID output as a probability
  // or simple threshold since we have a fast loop.
  // Ideally this would be a slow PWM (e.g. 10s cycle).
  return output > 0;
}

float ControlLogic::computePID(float current, float setpoint) {
  unsigned long now = millis();
  float dt = (float)(now - pidLastTime) / 1000.0f; // dt in seconds

  if (dt < 0.1f) {
    return (pidKp * (setpoint - current)) +
           (pidKi * pidIntegral); // Simplified if too fast
  }

  float error = setpoint - current;

  // Proportional term
  float P = pidKp * error;

  // Integral term with anti-windup
  pidIntegral += error * dt;
  pidIntegral = constrain(pidIntegral, -50.0f, 50.0f);
  float I = pidKi * pidIntegral;

  // Derivative term
  float derivative = (error - pidLastError) / dt;
  float D = pidKd * derivative;

  float output = P + I + D;

  // Update history
  pidLastError = error;
  pidLastTime = now;

  return output;
}

bool ControlLogic::computeHumidityControl(float current, float setpoint) {
  if (setpoint < 0.1f) {
    return false; // OFF
  }

  float error = setpoint - current;

  if (error > HUMIDITY_HYSTERESIS) {
    return true; // Turn ON
  } else if (error < -HUMIDITY_HYSTERESIS) {
    return false; // Turn OFF
  }

  return (error > 0); // Default if in band
}

void ControlLogic::setPIDParameters(float kp, float ki, float kd) {
  pidKp = kp;
  pidKi = ki;
  pidKd = kd;

  // Save to Preferences
  Preferences prefs;
  if (prefs.begin("pid_params", false)) {
    prefs.putFloat("Kp", pidKp);
    prefs.putFloat("Ki", pidKi);
    prefs.putFloat("Kd", pidKd);
    prefs.end();
  }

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
    return false;
  }
  manualHeater = state;
  return true;
}

bool ControlLogic::setManualHumidifier(bool state) {
  if (mode != MODE_MANUAL) {
    return false;
  }
  manualHumidifier = state;
  return true;
}

void ControlLogic::setAutotuneOverride(bool enable, bool heaterState) {
  autotuneOverride = enable;
  autotuneHeaterState = heaterState;
}

void ControlLogic::startProgram(const String &name, float temp, float humidity,
                                uint32_t durationMinutes) {
  DEBUG_PRINTLN("--- DEBUG: startProgram called ---");
  programName = name;
  programDurationSec = durationMinutes * 60;
  programStartTime = millis();
  programActive = true;

  setMode(MODE_AUTO);
  setTemperatureSetpoint(temp);
  setHumiditySetpoint(humidity);

  saveProgramState();

  DEBUG_PRINTF("Program started: %s, %.1fC, %.1f%%, %um\n", name.c_str(), temp,
               humidity, durationMinutes);
  DEBUG_PRINTF("--- DEBUG: programActive is now: %d ---\n", programActive);
}

void ControlLogic::stopProgram() {
  DEBUG_PRINTLN("--- DEBUG: stopProgram called ---");
  if (!programActive) {
    DEBUG_PRINTLN("--- DEBUG: stopProgram called but programActive was already "
                  "false ---");
    return;
  }

  programActive = false;
  // When stopping a program, we set setpoints to 0 for safety
  setTemperatureSetpoint(0.0f);
  setHumiditySetpoint(0.0f);

  clearProgramState();

  DEBUG_PRINTF("Program '%s' stopped manually.\n", programName.c_str());
}

void ControlLogic::saveProgramState() {
  File file = LittleFS.open("/active_program.json", "w");
  if (!file)
    return;

  StaticJsonDocument<256> doc;
  doc["name"] = programName;
  doc["duration"] = programDurationSec;
  doc["remaining"] = getProgramRemainingSeconds();
  doc["temp"] = tempSetpoint;
  doc["hum"] = humiditySetpoint;

  serializeJson(doc, file);
  file.close();
}

void ControlLogic::loadProgramState() {
  if (!LittleFS.exists("/active_program.json"))
    return;

  File file = LittleFS.open("/active_program.json", "r");
  if (!file)
    return;

  StaticJsonDocument<256> doc;
  DeserializationError error = deserializeJson(doc, file);
  file.close();

  if (error)
    return;

  programName = doc["name"].as<String>();
  uint32_t totalDuration = doc["duration"];
  uint32_t remaining = doc["remaining"];
  float temp = doc["temp"];
  float hum = doc["hum"];

  if (remaining > 0) {
    // Restore program active state
    programDurationSec = totalDuration;
    programStartTime = millis() - ((totalDuration - remaining) * 1000);
    programActive = true;

    setMode(MODE_AUTO);
    setTemperatureSetpoint(temp);
    setHumiditySetpoint(hum);

    DEBUG_PRINTF("Restored program: %s, %us remaining\n", programName.c_str(),
                 remaining);
  } else {
    clearProgramState();
  }
}

void ControlLogic::clearProgramState() {
  if (LittleFS.exists("/active_program.json")) {
    LittleFS.remove("/active_program.json");
  }
}

uint32_t ControlLogic::getProgramRemainingSeconds() const {
  if (!programActive)
    return 0;

  unsigned long elapsed = (millis() - programStartTime) / 1000;
  if (elapsed >= programDurationSec)
    return 0;

  return programDurationSec - elapsed;
}
