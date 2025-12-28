#include "APIHandler.h"
#include "PIDAutotune.h"
#include <SPIFFS.h>

extern PIDAutotune autotune;

APIHandler::APIHandler(HardwareManager *hw, ControlLogic *ctrl,
                       SafetyManager *safety)
    : hardware(hw), control(ctrl), safety(safety) {}

String APIHandler::getStatusJson(NetworkManager *network) {
  StaticJsonDocument<1024> doc; // Increased size to be safe

  // Read current sensor values (has internal rate limiting)
  float temp = 0.0f;
  float humidity = 0.0f;
  hardware->readSensor(temp, humidity);

  doc["temperature"] = round(temp * 10) / 10.0;
  doc["humidity"] = round(humidity * 10) / 10.0;

  JsonObject setpoints = doc.createNestedObject("setpoints");
  setpoints["temperature"] = control->getTemperatureSetpoint();
  setpoints["humidity"] = control->getHumiditySetpoint();

  doc["heater"] = hardware->getHeaterState();
  doc["humidifier"] = hardware->getHumidifierState();
  doc["mode"] = getModeString(control->getMode());
  doc["uptime"] = millis() / 1000;

  // System Info
  if (network) {
    doc["ip"] = network->getIPAddress();
  } else {
    doc["ip"] = "0.0.0.0";
  }
  doc["version"] = FIRMWARE_VERSION;
  doc["sensor"] = "SHT40";

  // Add safety limits
  JsonObject limits = doc.createNestedObject("limits");
  limits["tempMax"] = TEMP_SAFETY_MAX;
  limits["tempMin"] = TEMP_SAFETY_MIN;
  limits["heaterTimeout"] = MAX_HEATER_ON_TIME / 60000; // ms to minutes

  // Add errors if any
  JsonArray errors = doc.createNestedArray("errors");
  if (safety->isEmergencyShutdown()) {
    errors.add("EMERGENCY SHUTDOWN: " + safety->getLastError());
  }
  if (!hardware->isSensorHealthy()) {
    errors.add("Sensor malfunction");
  }

  String response;
  serializeJson(doc, response);
  return response;
}

bool APIHandler::handleSetSetpoints(uint8_t *data, size_t len,
                                    String &responseMsg) {
  StaticJsonDocument<200> doc;
  DeserializationError error = deserializeJson(doc, data, len);

  if (error) {
    responseMsg = "Invalid JSON";
    return false;
  }

  if (!doc.containsKey("temperature") || !doc.containsKey("humidity")) {
    responseMsg = "Missing temperature or humidity";
    return false;
  }

  float temp = doc["temperature"];
  float humidity = doc["humidity"];

  // Validate ranges
  if (temp < TEMP_MIN || temp > TEMP_MAX) {
    responseMsg = "Temperature out of range";
    return false;
  }

  if (humidity < HUMIDITY_MIN || humidity > HUMIDITY_MAX) {
    responseMsg = "Humidity out of range";
    return false;
  }

  // Update setpoints
  control->setTemperatureSetpoint(temp);
  control->setHumiditySetpoint(humidity);

  responseMsg = "Setpoints updated";
  return true;
}

bool APIHandler::handleSetHeater(uint8_t *data, size_t len,
                                 String &responseMsg) {
  StaticJsonDocument<100> doc;
  DeserializationError error = deserializeJson(doc, data, len);

  if (error || !doc.containsKey("state")) {
    responseMsg = "Invalid request";
    return false;
  }

  bool state = doc["state"];

  if (control->setManualHeater(state)) {
    responseMsg = state ? "Heater ON" : "Heater OFF";
    return true;
  } else {
    responseMsg = "Not in manual mode";
    return false;
  }
}

bool APIHandler::handleSetHumidifier(uint8_t *data, size_t len,
                                     String &responseMsg) {
  StaticJsonDocument<100> doc;
  DeserializationError error = deserializeJson(doc, data, len);

  if (error || !doc.containsKey("state")) {
    responseMsg = "Invalid request";
    return false;
  }

  bool state = doc["state"];

  if (control->setManualHumidifier(state)) {
    responseMsg = state ? "Humidifier ON" : "Humidifier OFF";
    return true;
  } else {
    responseMsg = "Not in manual mode";
    return false;
  }
}

bool APIHandler::handleSetMode(uint8_t *data, size_t len, String &responseMsg) {
  StaticJsonDocument<100> doc;
  DeserializationError error = deserializeJson(doc, data, len);

  if (error || !doc.containsKey("mode")) {
    responseMsg = "Invalid request";
    return false;
  }

  String modeStr = doc["mode"].as<String>();

  if (modeStr == "auto") {
    control->setMode(MODE_AUTO);
    responseMsg = "Switched to AUTO mode";
    return true;
  } else if (modeStr == "manual") {
    control->setMode(MODE_MANUAL);
    responseMsg = "Switched to MANUAL mode";
    return true;
  } else {
    responseMsg = "Invalid mode";
    return false;
  }
}

bool APIHandler::handleSetPID(uint8_t *data, size_t len, String &responseMsg) {
  StaticJsonDocument<200> doc;
  DeserializationError error = deserializeJson(doc, data, len);

  if (error) {
    responseMsg = "Invalid JSON";
    return false;
  }

  if (!doc.containsKey("kp") || !doc.containsKey("ki") ||
      !doc.containsKey("kd")) {
    responseMsg = "Missing PID parameters";
    return false;
  }

  float kp = doc["kp"];
  float ki = doc["ki"];
  float kd = doc["kd"];

  control->setPIDParameters(kp, ki, kd);
  responseMsg = "PID parameters updated";
  return true;
}

String APIHandler::getModeString(ControlMode mode) {
  switch (mode) {
  case MODE_MANUAL:
    return "MANUAL";
  case MODE_AUTO:
    return "AUTO";
  default:
    return "UNKNOWN";
  }
}

// ============================================
// Autotune API Implementation
// ============================================

String APIHandler::getAutotuneStatusJson() {
  StaticJsonDocument<512> doc;

  doc["state"] = autotune.getStateString();
  doc["progress"] = autotune.getProgress();
  doc["running"] = autotune.isRunning();

  String response;
  serializeJson(doc, response);
  return response;
}

bool APIHandler::handleAutotuneStart(String &responseMsg) {
  if (autotune.isRunning()) {
    responseMsg = "Autotune already running";
    return false;
  }

  if (autotune.startAutotune()) {
    responseMsg = "Autotune started successfully";
    return true;
  } else {
    responseMsg = "Failed to start autotune";
    return false;
  }
}

bool APIHandler::handleAutotuneAbort(String &responseMsg) {
  if (!autotune.isRunning()) {
    responseMsg = "Autotune not running";
    return false;
  }

  autotune.abort();
  responseMsg = "Autotune aborted";
  return true;
}

String APIHandler::getAutotuneResultsJson() {
  StaticJsonDocument<1024> doc;

  AutotuneResults results = autotune.getResults();

  doc["success"] = results.success;
  doc["timestamp"] = results.timestamp;

  if (results.success) {
    JsonObject pid = doc.createNestedObject("pid");
    pid["Kp"] = results.Kp;
    pid["Ki"] = results.Ki;
    pid["Kd"] = results.Kd;

    if (results.model.valid) {
      JsonObject model = doc.createNestedObject("model");
      model["deadTime"] = results.model.deadTime;
      model["timeConstant"] = results.model.timeConstant;
      model["processGain"] = results.model.processGain;
    }
  } else {
    doc["error"] = results.errorMessage;
  }

  String response;
  serializeJson(doc, response);
  return response;
}

String APIHandler::getAutotuneLogCsv() {
  if (!SPIFFS.begin(true)) {
    return "Error: Failed to mount SPIFFS";
  }

  if (!SPIFFS.exists(AUTOTUNE_LOG_FILE)) {
    return "Error: Log file not found";
  }

  File file = SPIFFS.open(AUTOTUNE_LOG_FILE, FILE_READ);
  if (!file) {
    return "Error: Failed to open log file";
  }

  String csv = "";
  while (file.available()) {
    csv += (char)file.read();
  }
  file.close();

  return csv;
}
