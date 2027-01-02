#include "APIHandler.h"
#include "BootReporter.h"
#include "HumidityControl.h" // autotuneReason()
#include "PIDAutotune.h"
#include "RuntimeConfig.h"
#include "Uptime.h"
#include "FirmwareUpdateManager.h"
#include "MqttCommand.h" // readVersion: the REST path honours the same monotonic version as MQTT
#include <LittleFS.h>

extern PIDAutotune autotune;

APIHandler::APIHandler(HardwareManager *hw, ControlLogic *ctrl,
                       SafetyManager *safety)
    : hardware(hw), control(ctrl), safety(safety) {}

String APIHandler::getStatusJson(NetworkLink *network) {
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
  doc["uptime"] = uptimeSeconds();

  // Everything the dashboard's SystemStatus type promises has to be here. The
  // REST payload used to omit half of it, so the same component showed live
  // numbers in cloud mode and blanks over the device's own Wi-Fi.
  doc["device_id"] = netconf.deviceId();
  doc["rssi"] = network ? network->getRSSI() : 0;
  {
    float p, i, d, out;
    control->getPIDDebug(p, i, d, out);
    JsonObject dbg = doc.createNestedObject("pid_debug");
    dbg["p"] = round(p * 100) / 100.0;
    dbg["i"] = round(i * 100) / 100.0;
    dbg["d"] = round(d * 100) / 100.0;
    dbg["output"] = round(out * 100) / 100.0;
  }
  {
    unsigned long heaterMs = safety->getHeaterOnTime();
    const float cycleWh = (HEATER_TOTAL_POWER * heaterMs) / 3600000.0f;
    doc["heater_power"] = HEATER_TOTAL_POWER;
    doc["cycle_energy"] = cycleWh;
    doc["cycle_cost"] = (cycleWh / 1000.0f) * ENERGY_COST_KWH;
  }

  // Active Program Info
  // After a reboot the chamber holds its targets and refuses to drive anything
  // until a human confirms. The dashboard must show that, or an operator reads a
  // cold chamber as a broken heater.
  doc["pending_rearm"] = control->isAwaitingRearm();

  JsonObject fs = doc.createNestedObject("fs");
  fs["mounted"] = _fsMounted;
  fs["formatted"] = _fsFormatted;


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
  doc["reset_reason"] = bootReporter.reason();
  doc["reboot_count"] = bootReporter.count();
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
  // Same predicate the setters use, so the answer cannot disagree with the
  // write. 0 is a legal value: it disables the loop.
  if (!ControlLogic::isTemperatureSetpointValid(temp)) {
    responseMsg = "Temperature must be 0 (off) or between 15 and 40 C";
    return false;
  }
  if (!ControlLogic::isHumiditySetpointValid(humidity)) {
    responseMsg = "Humidity must be 0 (off) or between 40 and 90 %";
    return false;
  }

  // Validated here, applied in loop(). This handler runs on the AsyncTCP task;
  // writing control state from it raced every read the control loop made.
  ApiOp op;
  op.kind = ApiOp::SETPOINTS;
  op.a = temp;
  op.b = humidity;
  if (!_queue.push(op)) {
    responseMsg = "Code API piena, riprovare";
    return false;
  }
  responseMsg = queuedMessage();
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

  ApiOp op;
  op.kind = ApiOp::HEATER;
  op.flag = doc["state"];
  if (!_queue.push(op)) {
    responseMsg = "Code API piena, riprovare";
    return false;
  }
  // Whether manual mode is actually active is decided in loop(); a refusal
  // surfaces on /log and in the next /api/status rather than as a 400 here.
  responseMsg = queuedMessage();
  return true;
}

bool APIHandler::handleSetHumidifier(uint8_t *data, size_t len,
                                     String &responseMsg) {
  StaticJsonDocument<100> doc;
  DeserializationError error = deserializeJson(doc, data, len);

  if (error || !doc.containsKey("state")) {
    responseMsg = "Invalid request";
    return false;
  }

  ApiOp op;
  op.kind = ApiOp::HUMIDIFIER;
  op.flag = doc["state"];
  if (!_queue.push(op)) {
    responseMsg = "Code API piena, riprovare";
    return false;
  }
  responseMsg = queuedMessage();
  return true;
}

bool APIHandler::handleSetMode(uint8_t *data, size_t len, String &responseMsg) {
  StaticJsonDocument<100> doc;
  DeserializationError error = deserializeJson(doc, data, len);

  if (error || !doc.containsKey("mode")) {
    responseMsg = "Invalid request";
    return false;
  }

  String modeStr = doc["mode"].as<String>();

  if (modeStr == "auto" || modeStr == "manual") {
    ApiOp op;
    op.kind = ApiOp::MODE;
    op.flag = (modeStr == "manual");
    if (!_queue.push(op)) {
      responseMsg = "Code API piena, riprovare";
      return false;
    }
    responseMsg = queuedMessage();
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
    ApiOp op;
    op.kind = ApiOp::PID;
    op.a = PID_KP;
    op.b = PID_KI;
    op.c = PID_KD;
    if (!_queue.push(op)) {
      responseMsg = "Code API piena, riprovare";
      return false;
    }
    responseMsg = queuedMessage();
    return true;
  }

  if (!doc.containsKey("kp") || !doc.containsKey("ki") ||
      !doc.containsKey("kd")) {
    responseMsg = "Missing PID parameters";
    return false;
  }

  for (const char *key : {"kp", "ki", "kd"}) {
    if (!doc[key].is<float>() && !doc[key].is<int>()) {
      responseMsg = String("PID parameter ") + key + " must be a number";
      return false;
    }
  }
  // Optional monotonic version, exactly like the MQTT path. Without it a REST
  // write always landed with version 0 ("no versioning"), so it could clobber a
  // newer gain that arrived over MQTT.
  uint64_t version = 0;
  if (doc.containsKey("ver") && !readVersion(doc["ver"], version)) {
    responseMsg = "ver must be a non-negative integer";
    return false;
  }

  float kp = doc["kp"];
  float ki = doc["ki"];
  float kd = doc["kd"];

  // Range and shape are validated here (pure); the write itself happens in
  // loop(). Out-of-range gains are refused synchronously so a client cannot
  // queue a value the device would reject anyway.
  if (!validatePIDShape(kp, ki, kd)) {
    responseMsg = "PID rifiutato: guadagno fuori range (0-100)";
    return false;
  }
  ApiOp op;
  op.kind = ApiOp::PID;
  op.a = kp;
  op.b = ki;
  op.c = kd;
  op.version = version;
  if (!_queue.push(op)) {
    responseMsg = "Code API piena, riprovare";
    return false;
  }
  responseMsg = queuedMessage();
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
    ApiOp op;
    op.kind = ApiOp::HUM_PID;
    op.a = HUM_PI_KP;
    op.b = HUM_PI_KI;
    if (!_queue.push(op)) {
      responseMsg = "Code API piena, riprovare";
      return false;
    }
    responseMsg = queuedMessage();
    return true;
  }

  if (!doc.containsKey("kp") || !doc.containsKey("ki")) {
    responseMsg = "Missing Humidity PI parameters";
    return false;
  }

  uint64_t version = 0;
  if (doc.containsKey("ver") && !readVersion(doc["ver"], version)) {
    responseMsg = "ver must be a non-negative integer";
    return false;
  }

  float kp = doc["kp"];
  float ki = doc["ki"];

  if (isnan(kp) || isnan(ki) || kp < 0.0f || ki < 0.0f || kp > 1000.0f ||
      ki > 1000.0f) {
    responseMsg = "PI umidità rifiutato: fuori range 0..1000";
    return false;
  }
  ApiOp op;
  op.kind = ApiOp::HUM_PID;
  op.a = kp;
  op.b = ki;
  op.version = version;
  if (!_queue.push(op)) {
    responseMsg = "Code API piena, riprovare";
    return false;
  }
  responseMsg = queuedMessage();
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
  ApiOp op;
  op.kind = ApiOp::AUTOTUNE_START;
  if (!_queue.push(op)) {
    responseMsg = "Code API piena, riprovare";
    return false;
  }
  responseMsg = queuedMessage();
  return true;
}

bool APIHandler::handleAutotuneAbort(String &responseMsg) {
  ApiOp op;
  op.kind = ApiOp::AUTOTUNE_ABORT;
  if (!_queue.push(op)) {
    responseMsg = "Code API piena, riprovare";
    return false;
  }
  responseMsg = queuedMessage();
  return true;
}

// Humidity Autotune Implementations
String APIHandler::getHumidityAutotuneStatusJson() {
  // There is no humidity autotune to report progress on. Saying "state 50%"
  // made an unimplemented feature look like one in flight.
  StaticJsonDocument<256> doc;
  doc["running"] = false;
  doc["state"] = "unsupported";
  doc["progress"] = 0;
  doc["error"] = HumidityControl::autotuneReason();

  String response;
  serializeJson(doc, response);
  return response;
}

bool APIHandler::handleHumidityAutotuneStart(String &responseMsg) {
  // 501, not 400: nothing about the request was wrong, the feature is absent.
  responseMsg = HumidityControl::autotuneReason();
  return false;
}

bool APIHandler::handleHumidityAutotuneAbort(String &responseMsg) {
  responseMsg = HumidityControl::autotuneReason();
  return false;
}

String APIHandler::getUpdateStatusJson() {
  StaticJsonDocument<448> doc;
  doc["state"] = updateStateText(updateJournal.state());
  doc["release_id"] = updateJournal.releaseId();
  doc["request_id"] = updateJournal.requestId();
  doc["reason"] = updateJournal.reason();
  doc["boot_attempts"] = updateJournal.bootAttempts();
  doc["lease_expires_at"] = updateJournal.leaseExpiresAt();
  doc["image_offset"] = updateJournal.imageOffset();
  doc["image_size"] = updateManager.manifestSize();
  doc["stall_count"] = updateJournal.resumeStalls();

  String response;
  serializeJson(doc, response);
  return response;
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
  // Write-then-rename: a reset in the middle of the old in-place rewrite left a
  // half-written presets.json, which loadPresets then reported as "Failed to
  // load presets" with every preset gone.
  const String tmp = String(PRESETS_FILE) + ".tmp";
  File file = LittleFS.open(tmp, FILE_WRITE);
  if (!file)
    return false;

  size_t written = serializeJson(doc, file);
  file.close();
  if (written == 0) {
    LittleFS.remove(tmp);
    return false;
  }
  LittleFS.remove(PRESETS_FILE); // rename() will not overwrite on this core
  if (!LittleFS.rename(tmp, PRESETS_FILE))
    return false;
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

// ------------------------------------------------------- queue plumbing
bool APIHandler::handleCreatePreset(uint8_t *data, size_t len,
                                    String &responseMsg) {
  ApiOp op;
  op.kind = ApiOp::PRESET_CREATE;
  if (!copyPresetBody(op, data, len)) {
    responseMsg = "Payload preset troppo grande (max 255 byte)";
    return false;
  }
  if (!_queue.push(op)) {
    responseMsg = "Code API piena, riprovare";
    return false;
  }
  responseMsg = queuedMessage();
  return true;
}

bool APIHandler::handleUpdatePreset(const String &id, uint8_t *data, size_t len,
                                    String &responseMsg) {
  ApiOp op;
  op.kind = ApiOp::PRESET_UPDATE;
  copyInto(op.id, sizeof(op.id), id.c_str());
  if (!copyPresetBody(op, data, len)) {
    responseMsg = "Payload preset troppo grande (max 255 byte)";
    return false;
  }
  if (!_queue.push(op)) {
    responseMsg = "Code API piena, riprovare";
    return false;
  }
  responseMsg = queuedMessage();
  return true;
}

bool APIHandler::handleDeletePreset(const String &id, String &responseMsg) {
  ApiOp op;
  op.kind = ApiOp::PRESET_DELETE;
  copyInto(op.id, sizeof(op.id), id.c_str());
  if (!_queue.push(op)) {
    responseMsg = "Code API piena, riprovare";
    return false;
  }
  responseMsg = queuedMessage();
  return true;
}

bool APIHandler::applyCreatePreset(const uint8_t *data, size_t len,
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

  const String newId = newPreset["id"].as<String>();
  if (newId.length() == 0) {
    responseMsg = "Preset id is empty";
    return false;
  }
  for (JsonObject existing : arr) {
    if (existing["id"] == newId) {
      // A duplicate id silently hijacks the preset a client thinks it edited.
      responseMsg = "Preset id gia' esistente";
      return false;
    }
  }
  if (arr.size() >= PRESET_MAX_COUNT) {
    // The document has a fixed capacity: past it, createNestedObject() returns
    // a null object, the write appears to succeed and the preset is gone.
    responseMsg = "presets_full";
    return false;
  }

  JsonObject obj = arr.createNestedObject();
  if (obj.isNull()) {
    responseMsg = "presets_full";
    return false;
  }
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

bool APIHandler::applyUpdatePreset(const char *id, uint8_t *data, size_t len,
                                   String &responseMsg) {
  const String idStr(id);
  if (idStr.length() == 0) {
    responseMsg = "Missing preset id";
    return false;
  }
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
    if (preset["id"] == idStr) {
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

bool APIHandler::applyDeletePreset(const char *id, String &responseMsg) {
  const String idStr(id);
  DynamicJsonDocument presets(4096);

  if (!loadPresets(presets)) {
    responseMsg = "Failed to load presets";
    return false;
  }

  // Find and remove preset
  JsonArray arr = presets.as<JsonArray>();
  int indexToRemove = -1;

  for (size_t i = 0; i < arr.size(); i++) {
    if (arr[i]["id"] == idStr) {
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
  // A bool/JSON number coerces silently, so the shape is checked first, and
  // the bound lives in ControlLogic (1..43200 minutes).
  if (!doc["durationMinutes"].is<float>() && !doc["durationMinutes"].is<int>()) {
    responseMsg = "durationMinutes must be a number";
    return false;
  }
  float durationRaw = doc["durationMinutes"];
  if (durationRaw < 1.0f || durationRaw > 43200.0f) {
    responseMsg = "durationMinutes out of range (1..43200)";
    return false;
  }
  uint32_t duration = (uint32_t)durationRaw;

  ApiOp op;
  op.kind = ApiOp::PROGRAM_START;
  op.a = temp;
  op.b = hum;
  op.durationMinutes = duration;
  copyInto(op.name, sizeof(op.name), name.c_str());
  if (!_queue.push(op)) {
    responseMsg = "Code API piena, riprovare";
    return false;
  }
  responseMsg = queuedMessage();
  return true;
}

bool APIHandler::handleStopProgram(String &responseMsg) {
  if (!control->isProgramActive()) {
    responseMsg = "No program active";
    return false;
  }

  ApiOp op;
  op.kind = ApiOp::PROGRAM_STOP;
  if (!_queue.push(op)) {
    responseMsg = "Code API piena, riprovare";
    return false;
  }
  responseMsg = queuedMessage();
  return true;
}

String APIHandler::getConfigJson() {
  // 512 was already close: ssid 32 + broker 128 + mqtt_user 64 + device_id 32 plus
  // the key names and booleans. Overflow here would not error - serializeJson just
  // stops early - and a truncated config view is exactly the kind of silent
  // partial payload that made update/status useless when it mattered.
  StaticJsonDocument<768> doc;
  doc["ssid"] = netconf.ssid();
  doc["wifi_password_set"] = netconf.wifiPassword()[0] != '\0';
  doc["broker"] = netconf.broker();
  doc["port"] = netconf.port();
  doc["mqtt_user"] = netconf.mqttUser();
  doc["mqtt_password_set"] = netconf.mqttPassword()[0] != '\0';
  doc["device_id"] = netconf.deviceId();
  // Presence only, never the value: this endpoint is readable and the token is the
  // write-authorization secret as well as the recovery AP passphrase. Same rule as
  // wifi_password_set / mqtt_password_set.
  doc["api_token_set"] = netconf.apiTokenStored();
  doc["provisioned"] = netconf.storedProvisioned();
  doc["overriding_build"] = netconf.overriding();
  doc["firmware_version"] = FIRMWARE_VERSION;

  String out;
  serializeJson(doc, out);
  return out;
}

bool APIHandler::handleSaveConfig(uint8_t *data, size_t len,
                                  String &responseMsg) {
  if (_configPending) {
    // Two drafts in flight would let an older request overwrite a newer one
    // between here and the loop that applies it.
    responseMsg = "Configurazione gia' in attesa di applicazione";
    return false;
  }

  StaticJsonDocument<768> doc;
  if (deserializeJson(doc, data, len) != DeserializationError::Ok) {
    responseMsg = "JSON non valido";
    return false;
  }

  NetConfig c = netconf.current();
  const char *s;
  if ((s = doc["ssid"] | nullptr)) {
    if (!RuntimeConfig::validSsid(s)) {
      responseMsg = "SSID non valido (1-32 caratteri, senza virgolette)";
      return false;
    }
    strncpy(c.ssid, s, sizeof(c.ssid) - 1);
    c.ssid[sizeof(c.ssid) - 1] = '\0';
  }
  if ((s = doc["wifiPassword"] | nullptr)) {
    if (*s && !RuntimeConfig::validWifiPassword(s)) {
      responseMsg = "Password WiFi non valida (8-63 caratteri)";
      return false;
    }
    strncpy(c.wifiPassword, s, sizeof(c.wifiPassword) - 1);
    c.wifiPassword[sizeof(c.wifiPassword) - 1] = '\0';
  }
  if ((s = doc["broker"] | nullptr)) {
    if (*s && !RuntimeConfig::validBroker(s)) {
      responseMsg = "Broker deve essere un hostname senza scheme, porta o path";
      return false;
    }
    strncpy(c.broker, s, sizeof(c.broker) - 1);
    c.broker[sizeof(c.broker) - 1] = '\0';
  }
  if (doc["port"].is<uint32_t>())
    c.port = (uint16_t)doc["port"].as<uint32_t>();
  if ((s = doc["mqttUser"] | nullptr)) {
    strncpy(c.mqttUser, s, sizeof(c.mqttUser) - 1);
    c.mqttUser[sizeof(c.mqttUser) - 1] = '\0';
  }
  if ((s = doc["mqttPassword"] | nullptr)) {
    strncpy(c.mqttPassword, s, sizeof(c.mqttPassword) - 1);
    c.mqttPassword[sizeof(c.mqttPassword) - 1] = '\0';
  }
  if ((s = doc["apiToken"] | nullptr)) {
    // Write-only, and deliberately irremovable: an empty value here would drop the
    // device back onto whatever token the installed binary was compiled with, which
    // on a CI-built release is a throwaway nobody knows. Rotation means setting a
    // new one, not clearing it.
    if (!*s || !RuntimeConfig::validApiToken(s)) {
      responseMsg = "API token non valido (32-64 caratteri, senza spazi o "
                    "virgolette)";
      return false;
    }
    strncpy(c.apiToken, s, sizeof(c.apiToken) - 1);
    c.apiToken[sizeof(c.apiToken) - 1] = '\0';
  }
  if ((s = doc["deviceId"] | nullptr)) {
    if (*s && !RuntimeConfig::validDeviceId(s)) {
      responseMsg = "Device id ammesso solo lettere, numeri, '-', '_', '.'";
      return false;
    }
    strncpy(c.deviceId, s, sizeof(c.deviceId) - 1);
    c.deviceId[sizeof(c.deviceId) - 1] = '\0';
  }

  _configDraft = c;
  _configPending = true;

  ApiOp op;
  op.kind = ApiOp::NET_CONFIG;
  if (!_queue.push(op)) {
    _configPending = false;
    responseMsg = "Code API piena, riprovare";
    return false;
  }
  responseMsg = "Configurazione accettata: applicata dal loop, riavvio "
                "necessario per il broker";
  return true;
}

bool APIHandler::handleRearm(String &responseMsg) {
  if (!control->isAwaitingRearm()) {
    responseMsg = "Gia' attivo: nessun riarmo in attesa";
    return true;
  }
  // Queued like every other mutation: the flag that lets 230 V through must
  // only be flipped by the loop task.
  ApiOp op;
  op.kind = ApiOp::REARM;
  if (!_queue.push(op)) {
    responseMsg = "Code API piena, riprovare";
    return false;
  }
  responseMsg = queuedMessage();
  return true;
}

bool APIHandler::handleResetSafety(String &responseMsg) {
  if (!safety->isEmergencyShutdown()) {
    responseMsg = "Nessuna emergenza attiva";
    return true;
  }
  // Same rule as the panel gesture: drop the wound-up integrators before
  // control resumes, and require the operator to re-issue the command.
  // Clearing a 230 V latch is exactly the mutation that must not happen on the
  // network task while the control loop is reading the same flags.
  ApiOp op;
  op.kind = ApiOp::SAFETY_RESET;
  if (!_queue.push(op)) {
    responseMsg = "Code API piena, riprovare";
    return false;
  }
  responseMsg = queuedMessage();
  return true;
}

// ------------------------------------------------------- deferred application
void APIHandler::copyInto(char *dst, size_t cap, const char *src) {
  if (!src || cap == 0) {
    if (cap)
      dst[0] = '\0';
    return;
  }
  strncpy(dst, src, cap - 1);
  dst[cap - 1] = '\0';
}

bool APIHandler::copyPresetBody(ApiOp &op, const uint8_t *data, size_t len) {
  if (len == 0 || len >= sizeof(op.body))
    return false;
  memcpy(op.body, data, len);
  op.body[len] = '\0';
  op.bodyLen = (uint16_t)len;
  return true;
}

bool APIHandler::validatePIDShape(float kp, float ki, float kd) {
  return !isnan(kp) && !isnan(ki) && !isnan(kd) &&
         kp >= 0.0f && kp <= 100.0f && ki >= 0.0f && ki <= 100.0f &&
         kd >= 0.0f && kd <= 100.0f;
}

unsigned int APIHandler::drainQueue() {
  unsigned int applied = 0;
  ApiOp op;
  bool touched = false;
  _lastRejection = "";

  while (_queue.pop(op)) {
    touched = true;
    switch (op.kind) {
    case ApiOp::SETPOINTS:
      if (!control->setTemperatureSetpoint(op.a) ||
          !control->setHumiditySetpoint(op.b))
        _lastRejection = "Setpoint rifiutato: autotune in corso";
      break;
    case ApiOp::HEATER:
      if (!control->setManualHeater(op.flag))
        _lastRejection = "Comando heater rifiutato: non in manual mode";
      break;
    case ApiOp::HUMIDIFIER:
      if (!control->setManualHumidifier(op.flag))
        _lastRejection = "Comando humidifier rifiutato: non in manual mode";
      break;
    case ApiOp::MODE:
      if (!control->setMode(op.flag ? MODE_MANUAL : MODE_AUTO))
        _lastRejection = "Cambio modalita' rifiutato: autotune in corso";
      break;
    case ApiOp::PID:
      if (!control->setPIDParameters(op.a, op.b, op.c, op.version))
        _lastRejection = "PID rifiutato: versione obsoleta o autotune attivo";
      break;
    case ApiOp::HUM_PID:
      if (!control->setHumidityPIParameters(op.a, op.b, op.version))
        _lastRejection = "PI umidita' rifiutato: versione obsoleta";
      break;
    case ApiOp::PROGRAM_START:
      if (!control->startProgram(String(op.name), op.a, op.b,
                                 op.durationMinutes))
        _lastRejection = "Programma rifiutato: autotune attivo o durata invalida";
      break;
    case ApiOp::REARM:
      control->confirmRearm();
      break;
    case ApiOp::NET_CONFIG: {
      const bool ok = netconf.save(_configDraft, _lastRejection);
      _configPending = false;
      if (!ok)
        _lastRejection = "Configurazione rifiutata dal salvataggio NVS";
      break;
    }
    case ApiOp::PROGRAM_STOP:
      control->stopProgram();
      break;
    case ApiOp::SAFETY_RESET:
      if (safety->isEmergencyShutdown()) {
        control->resetControlState();
        safety->resetEmergency();
      } else {
        _lastRejection = "Nessuna emergenza attiva";
      }
      break;
    case ApiOp::AUTOTUNE_START:
      if (!autotune.startAutotune())
        _lastRejection = "Autotune non avviata (condizioni non valide)";
      break;
    case ApiOp::AUTOTUNE_ABORT:
      autotune.abort();
      break;
    case ApiOp::PRESET_CREATE:
      (void)applyCreatePreset(reinterpret_cast<const uint8_t *>(op.body),
                              op.bodyLen, _scratch);
      break;
    case ApiOp::PRESET_UPDATE:
      (void)applyUpdatePreset(op.id,
                              reinterpret_cast<uint8_t *>(op.body), op.bodyLen,
                              _scratch);
      break;
    case ApiOp::PRESET_DELETE:
      (void)applyDeletePreset(op.id, _scratch);
      break;
    }
    applied++;
  }

  if (touched)
    triggerSync();
  return applied;
}
