#include "APIHandler.h"
#include "PIDAutotune.h"
#include <LittleFS.h>

extern PIDAutotune autotune;

APIHandler::APIHandler(HardwareManager *hw, ControlLogic *ctrl,
                       SafetyManager *safety)
    : hardware(hw), control(ctrl), safety(safety) {}

String APIHandler::getStatusJson(NetworkManager *network) {
  DynamicJsonDocument doc(2048); // Increased size and moved to heap

  // Use the last successful reading cached by the loop. Calling readSensor
  // here is almost always rate-limited (the loop reads every iteration) and
  // would report 0.
  float temp = hardware->getLastTemperature();
  float humidity = hardware->getLastHumidity();

  doc["temperature"] = round(temp * 10) / 10.0;
  doc["humidity"] = round(humidity * 10) / 10.0;

  JsonObject setpoints = doc.createNestedObject("setpoints");
  setpoints["temperature"] = control->getTemperatureSetpoint();
  setpoints["humidity"] = control->getHumiditySetpoint();

  // Add PID values so webapp has them on refresh
  float kp, ki, kd;
  control->getPIDParameters(kp, ki, kd);
  JsonObject pid = doc.createNestedObject("pid");
  pid["kp"] = round(kp * 100) / 100.0;
  pid["ki"] = round(ki * 100) / 100.0;
  pid["kd"] = round(kd * 100) / 100.0;

  // Add Humidity PI values
  float h_kp, h_ki;
  uint64_t h_ver;
  control->getHumidityPIParameters(h_kp, h_ki, h_ver);
  JsonObject h_pid = doc.createNestedObject("humidity_pid");
  h_pid["kp"] = round(h_kp * 100) / 100.0;
  h_pid["ki"] = round(h_ki * 100) / 100.0;

  doc["heater"] = hardware->getHeaterState();
  doc["humidifier"] = hardware->getHumidifierState();
  doc["mode"] = getModeString(control->getMode());
  doc["uptime"] = millis() / 1000;

  // Active Program Info
  JsonObject activeProg = doc.createNestedObject("active_program");
  activeProg["active"] = control->isProgramActive();
  if (control->isProgramActive()) {
    activeProg["name"] = control->getProgramName();
    activeProg["remaining"] = control->getProgramRemainingSeconds();
  }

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

  // Autotune Status
  JsonObject at = doc.createNestedObject("autotune");
  if (control->isHumidityAutotuneRunning()) {
    at["running"] = true;
    at["type"] = "humidity";
    at["progress"] = 50; // Simplified progress for humidity
  } else if (autotune.isRunning()) {
    at["running"] = true;
    at["type"] = "thermal";
    at["progress"] = autotune.getProgress();
  } else {
    at["running"] = false;
    at["type"] = "none";
    at["progress"] = 0;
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
  triggerSync();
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
    triggerSync();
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
    triggerSync();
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
    triggerSync();
    return true;
  } else if (modeStr == "manual") {
    control->setMode(MODE_MANUAL);
    responseMsg = "Switched to MANUAL mode";
    triggerSync();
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

  // Same "reset" action the MQTT path supports, so the device-served UI has
  // one code path to restore the compile-time defaults.
  if (doc.containsKey("reset") && doc["reset"] == true) {
    control->setPIDParameters(PID_KP, PID_KI, PID_KD);
    responseMsg = "Parametri PID ripristinati ai valori di default";
    triggerSync();
    return true;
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
  triggerSync();
  return true;
}

bool APIHandler::handleSetHumidityPID(uint8_t *data, size_t len,
                                      String &responseMsg) {
  StaticJsonDocument<200> doc;
  DeserializationError error = deserializeJson(doc, data, len);

  if (error) {
    responseMsg = "Invalid JSON";
    return false;
  }

  if (doc.containsKey("reset") && doc["reset"] == true) {
    control->setHumidityPIParameters(HUM_PI_KP, HUM_PI_KI);
    responseMsg = "Parametri PI umidità ripristinati";
    triggerSync();
    return true;
  }

  if (!doc.containsKey("kp") || !doc.containsKey("ki")) {
    responseMsg = "Missing Humidity PI parameters";
    return false;
  }

  float kp = doc["kp"];
  float ki = doc["ki"];

  control->setHumidityPIParameters(kp, ki);
  responseMsg = "Humidity PI parameters updated";
  triggerSync();
  return true;
}

String APIHandler::getModeString(ControlMode mode) {
  switch (mode) {
  case MODE_MANUAL:
    return "manual";
  case MODE_AUTO:
    return "auto";
  default:
    return "unknown";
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

// Humidity Autotune Implementations
String APIHandler::getHumidityAutotuneStatusJson() {
  StaticJsonDocument<256> doc;
  doc["running"] = control->isHumidityAutotuneRunning();
  doc["state"] = (int)control->getHumidityAutotuneState();
  // Progress is simplified
  doc["progress"] = control->isHumidityAutotuneRunning() ? 50 : 0;

  String response;
  serializeJson(doc, response);
  return response;
}

bool APIHandler::handleHumidityAutotuneStart(String &responseMsg) {
  if (control->isHumidityAutotuneRunning()) {
    responseMsg = "Humidity autotune already running";
    return false;
  }
  if (control->startHumidityAutotune()) {
    responseMsg = "Humidity autotune started";
    return true;
  }
  responseMsg = "Failed to start humidity autotune";
  return false;
}

bool APIHandler::handleHumidityAutotuneAbort(String &responseMsg) {
  control->abortHumidityAutotune();
  responseMsg = "Humidity autotune aborted";
  return true;
}

String APIHandler::getHumidityAutotuneResultsJson() {
  HumAutotuneResults res = control->getHumidityAutotuneResults();
  StaticJsonDocument<512> doc;
  doc["success"] = res.success;
  doc["kp"] = res.Kp;
  doc["ki"] = res.Ki;
  doc["deadTime"] = res.model.deadTime;
  doc["ascentRate"] = res.model.ascentRate;
  if (!res.success) {
    doc["error"] = res.errorMessage;
  }

  String response;
  serializeJson(doc, response);
  return response;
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
  if (!LittleFS.exists(AUTOTUNE_LOG_FILE)) {
    return "Error: Log file not found";
  }

  File file = LittleFS.open(AUTOTUNE_LOG_FILE, FILE_READ);
  if (!file) {
    return "Error opening log file";
  }
  String csv = file.readString();
  file.close();
  return csv;
}

// ============================================
// Preset Management API Implementation
// ============================================

#define PRESETS_FILE "/presets.json"

bool APIHandler::loadPresets(JsonDocument &doc) {
  if (!LittleFS.exists(PRESETS_FILE)) {
    // Create empty array if file doesn't exist
    JsonArray arr = doc.to<JsonArray>();
    return true;
  }

  File file = LittleFS.open(PRESETS_FILE, FILE_READ);
  if (!file) {
    return false;
  }

  DeserializationError error = deserializeJson(doc, file);
  file.close();

  return !error;
}

bool APIHandler::savePresets(const JsonDocument &doc) {
  File file = LittleFS.open(PRESETS_FILE, FILE_WRITE);
  if (!file) {
    return false;
  }

  serializeJson(doc, file);
  file.close();

  return true;
}

String APIHandler::getPresetsJson() {
  DynamicJsonDocument doc(4096);

  if (!loadPresets(doc)) {
    return "[]";
  }

  String response;
  serializeJson(doc, response);
  return response;
}

bool APIHandler::handleCreatePreset(uint8_t *data, size_t len,
                                    String &responseMsg) {
  DynamicJsonDocument presets(4096);

  if (!loadPresets(presets)) {
    responseMsg = "Failed to load presets";
    return false;
  }

  // Parse new preset
  StaticJsonDocument<512> newPreset;
  DeserializationError error = deserializeJson(newPreset, data, len);

  if (error) {
    responseMsg = "Invalid JSON";
    return false;
  }

  // Validate required fields
  if (!newPreset.containsKey("id") || !newPreset.containsKey("name") ||
      !newPreset.containsKey("durationMinutes")) {
    responseMsg = "Missing required fields";
    return false;
  }

  // Add to array
  JsonArray arr = presets.as<JsonArray>();
  JsonObject obj = arr.createNestedObject();
  obj["id"] = newPreset["id"];
  obj["name"] = newPreset["name"];

  if (newPreset.containsKey("temperature")) {
    obj["temperature"] = newPreset["temperature"];
  }
  if (newPreset.containsKey("humidity")) {
    obj["humidity"] = newPreset["humidity"];
  }

  obj["durationMinutes"] = newPreset["durationMinutes"];

  // Save
  if (!savePresets(presets)) {
    responseMsg = "Failed to save presets";
    return false;
  }

  responseMsg = "Preset created";
  return true;
}

bool APIHandler::handleUpdatePreset(const String &id, uint8_t *data, size_t len,
                                    String &responseMsg) {
  DynamicJsonDocument presets(4096);

  if (!loadPresets(presets)) {
    responseMsg = "Failed to load presets";
    return false;
  }

  // Parse updated preset
  StaticJsonDocument<512> updatedPreset;
  DeserializationError error = deserializeJson(updatedPreset, data, len);

  if (error) {
    responseMsg = "Invalid JSON";
    return false;
  }

  // Find and update preset
  JsonArray arr = presets.as<JsonArray>();
  bool found = false;

  for (JsonObject preset : arr) {
    if (preset["id"] == id) {
      found = true;

      if (updatedPreset.containsKey("name")) {
        preset["name"] = updatedPreset["name"];
      }
      if (updatedPreset.containsKey("temperature")) {
        preset["temperature"] = updatedPreset["temperature"];
      } else {
        preset.remove("temperature");
      }
      if (updatedPreset.containsKey("humidity")) {
        preset["humidity"] = updatedPreset["humidity"];
      } else {
        preset.remove("humidity");
      }
      if (updatedPreset.containsKey("durationMinutes")) {
        preset["durationMinutes"] = updatedPreset["durationMinutes"];
      }

      break;
    }
  }

  if (!found) {
    responseMsg = "Preset not found";
    return false;
  }

  // Save
  if (!savePresets(presets)) {
    responseMsg = "Failed to save presets";
    return false;
  }

  responseMsg = "Preset updated";
  return true;
}

bool APIHandler::handleDeletePreset(const String &id, String &responseMsg) {
  DynamicJsonDocument presets(4096);

  if (!loadPresets(presets)) {
    responseMsg = "Failed to load presets";
    return false;
  }

  // Find and remove preset
  JsonArray arr = presets.as<JsonArray>();
  int indexToRemove = -1;

  for (size_t i = 0; i < arr.size(); i++) {
    if (arr[i]["id"] == id) {
      indexToRemove = i;
      break;
    }
  }

  if (indexToRemove == -1) {
    responseMsg = "Preset not found";
    return false;
  }

  // Remove element
  arr.remove(indexToRemove);

  // Save
  if (!savePresets(presets)) {
    responseMsg = "Failed to save presets";
    return false;
  }

  responseMsg = "Preset deleted";
  return true;
}

bool APIHandler::handleStartProgram(uint8_t *data, size_t len,
                                    String &responseMsg) {
  StaticJsonDocument<512> doc;
  DeserializationError error = deserializeJson(doc, data, len);

  if (error) {
    responseMsg = "Invalid JSON";
    return false;
  }

  if (!doc.containsKey("name") || !doc.containsKey("durationMinutes")) {
    responseMsg = "Missing name or durationMinutes";
    return false;
  }

  String name = doc["name"];
  float temp = doc["temperature"] | 0.0f;
  float hum = doc["humidity"] | 0.0f;
  uint32_t duration = doc["durationMinutes"];

  control->startProgram(name, temp, hum, duration);
  responseMsg = "Program '" + name + "' started";
  triggerSync();
  return true;
}

bool APIHandler::handleStopProgram(String &responseMsg) {
  if (!control->isProgramActive()) {
    responseMsg = "No program active";
    return false;
  }

  String name = control->getProgramName();
  control->stopProgram();
  responseMsg = "Program '" + name + "' stopped";
  triggerSync();
  return true;
}

bool APIHandler::handleResetSafety(String &responseMsg) {
  if (!safety->isEmergencyShutdown()) {
    responseMsg = "Nessuna emergenza attiva";
    return true;
  }
  safety->resetEmergency();
  responseMsg = "Emergenza azzerata";
  triggerSync();
  return true;
}
