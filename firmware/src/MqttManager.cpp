#include "MqttManager.h"
#include "APIHandler.h"
#include "DisplayManager.h"
#include "PIDAutotune.h"

extern PIDAutotune autotune;
extern DisplayManager display;

#include "ControlLogic.h"
#include "HardwareManager.h"
#include "HumidityControl.h"
#include <ArduinoJson.h>

// HiveMQ Cloud Root CA (ISRG Root X1)
// Validity: until 2035
const char *root_ca = R"EOF(
-----BEGIN CERTIFICATE-----
MIIFazCCA1OgAwIBAgIRAIIQz7DSQONZRGPgu2OCiwAwDQYJKoZIhvcNAQELBQAw
TzELMAkGA1UEBhMCVVMxKTAnBgNVBAoTIEludGVybmV0IFNlY3VyaXR5IFJlc2Vh
cmNoIEdyb3VwMRUwEwYDVQQDEwxJU1JHIFJvb3QgWDEwHhcNMTUwNjA0MTEwNDM4
WhcNMzUwNjA0MTEwNDM4WjBPMQswCQYDVQQGEwJVUzEpMCcGA1UEChMgSW50ZXJu
ZXQgU2VjdXJpdHkgUmVzZWFyY2ggR3JvdXAxFTATBgNVBAMTDElTUkcgUm9vdCBY
MTCCAiIwDQYJKoZIhvcNAQEBBQADggIPADCCAgoCggIBAK3oJHP0FDfzm54rVygc
h77ct984kIxuPOZXoHj3dcKi/vVqbvYATyjb3miGbESTtrFj/RQSa78f0uoxmyF+
0TM8ukj13Xnfs7j/EvEhmkvBioZxaUpmZmyPfjxwv60pIgbz5MDmgK7iS4+3mX6U
A5/TR5d8mUgjU+g4rk8Kb4Mu0UlXjIB0ttov0DiNewNwIRt18jA8+o+u3dpjq+sW
T8KOEUt+zwvo/7V3LvSye0rgTBIlDHCNAymg4VMk7BPZ7hm/ELNKjD+Jo2FR3qyH
B5T0Y3HsLuJvW5iB4YlcNHlsdu87kGJ55tukmi8mxdAQ4Q7e2RCOFvu396j3x+UC
B5iPNgiV5+I3lg02dZ77DnKxHZu8A/lJBdiB3QW0KtZB6awBdpUKD9jf1b0SHzUv
KBds0pjBqAlkd25HN7rOrFleaJ1/ctaJxQZBKT5ZPt0m9STJEadao0xAH0ahmbWn
OlFuhjuefXKnEgV4We0+UXgVCwOPjdAvBbI+e0ocS3MFEvzG6uBQE3xDk3SzynTn
jh8BCNAw1FtxNrQHusEwMFxIt4I7mKZ9YIqioymCzLq9gwQbooMDQaHWBfEbwrbw
qHyGO0aoSCqI3Haadr8faqU9GY/rOPNk3sgrDQoo//fb4hVC1CLQJ13hef4Y53CI
rU7m2Ys6xt0nUW7/vGT1M0NPAgMBAAGjQjBAMA4GA1UdDwEB/wQEAwIBBjAPBgNV
HRMBAf8EBTADAQH/MB0GA1UdDgQWBBR5tFnme7bl5AFzgAiIyBpY9umbbjANBgkq
hkiG9w0BAQsFAAOCAgEAVR9YqbyyqFDQDLHYGmkgJykIrGF1XIpu+ILlaS/V9lZL
ubhzEFnTIZd+50xx+7LSYK05qAvqFyFWhfFQDlnrzuBZ6brJFe+GnY+EgPbk6ZGQ
3BebYhtF8GaV0nxvwuo77x/Py9auJ/GpsMiu/X1+mvoiBOv/2X/qkSsisRcOj/KK
NFtY2PwByVS5uCbMiogziUwthDyC3+6WVwW6LLv3xLfHTjuCvjHIInNzktHCgKQ5
ORAzI4JMPJ+GslWYHb4phowim57iaztXOoJwTdwJx4nLCgdNbOhdjsnvzqvHu7Ur
TkXWStAmzOVyyghqpZXjFaH3pO3JLF+l+/+sKAIuvtd7u+Nxe5AW0wdeRlN8NwdC
jNPElpzVmbUq4JUagEiuTDkHzsxHpFKVK7q4+63SM1N95R1NbdWhscdCb+ZAJzVc
oyi3B43njTOQ5yOf+1CceWxG1bQVs5ZufpsMljq4Ui0/1lvh+wjChP4kqKOJ2qxq
4RgqsahDYVvTH9w7jXbyLeiNdd8XM2w9U/t7y0Ff/9yi0GE44Za4rF2LN9d11TPA
mRGunUHBcnWEvgJBQl9nJEiU0Zsnvgc/ubhPgXRR4Xq37Z0j4r7g1SgEEzwxA57d
emyPxgcYxn/eR44/KJ4EBs+lVDR3veyJm+kXQ99b21/+jh5Xos1AnX5iItreGCc=
-----END CERTIFICATE-----
)EOF";

MqttManager::MqttManager(ControlLogic *control, HardwareManager *hardware,
                         APIHandler *api, SafetyManager *safety)
    : _control(control), _hardware(hardware), _api(api), _safety(safety),
      _lastReconnectAttempt(0), _lastStatusPublish(0), _lastKp(-1.0f),
      _lastKi(-1.0f), _lastKd(-1.0f), _isFirstPublishPostBoot(true),
      _lastMetricsPublish(0) {
  _mqttClient.setClient(_wifiClient);
  _mqttClient.setBufferSize(1024);
}

void MqttManager::begin() {
  setupTls();
  _mqttClient.setBufferSize(
      2048); // Ensure buffer is large enough for status JSON
  _mqttClient.setServer(MQTT_BROKER_URL, MQTT_BROKER_PORT);
  _mqttClient.setCallback(
      [this](char *topic, byte *payload, unsigned int length) {
        this->callback(topic, payload, length);
      });
}

void MqttManager::setupTls() { _wifiClient.setCACert(root_ca); }

void MqttManager::update() {
  if (!_mqttClient.connected()) {
    long now = millis();
    // CRITICAL FIX: Only attempt MQTT reconnect if WiFi is actually connected
    if (WiFi.status() == WL_CONNECTED) {
      if (now - _lastReconnectAttempt >
          10000) { // Increased to 10s for stability
        _lastReconnectAttempt = now;
        if (reconnect()) {
          _lastReconnectAttempt = 0;
        }
      }
    } else {
      // If WiFi is not connected, reset the timer so we don't burst connect
      // immediately after WiFi up
      _lastReconnectAttempt = now;
    }
  } else {
    _mqttClient.loop();

    // Automatic PID parameter synchronization
    // If parameters changed (e.g. via REST API), broadcast them to all MQTT
    // clients
    float cKp, cKi, cKd;
    _control->getPIDParameters(cKp, cKi, cKd);
    if (abs(cKp - _lastKp) > 0.001f || abs(cKi - _lastKi) > 0.001f ||
        abs(cKd - _lastKd) > 0.001f) {
      _lastKp = cKp;
      _lastKi = cKi;
      _lastKd = cKd;
      publishPIDParameters();
      DEBUG_PRINTLN("[MQTT] Detected PID parameter change, broadcasting...");
    }

    // Humidity PI sync
    float chKp, chKi;
    uint64_t chVer;
    _control->getHumidityPIParameters(chKp, chKi, chVer);
    if (abs(chKp - _lastHKp) > 0.001f || abs(chKi - _lastHKi) > 0.001f) {
      _lastHKp = chKp;
      _lastHKi = chKi;
      publishPIDParameters();
      DEBUG_PRINTLN("[MQTT] Detected Humidity PI change, broadcasting...");
    }

    // Publish metrics every 5 minutes
    unsigned long now = millis();
    if (now - _lastMetricsPublish > 300000) { // 5 minutes
      _lastMetricsPublish = now;
      publishMetrics();
    }
  }
}

void MqttManager::loop() { update(); }

boolean MqttManager::reconnect() {
  DEBUG_PRINT("Attempting MQTT connection...");

  // SET STATIC CLIENT ID: Using a static ID (device ID) ensures that
  // if the ESP32 reconnects, the broker immediately terminates the
  // old session. This prevents 'ghost' offline messages from the LWT.
  String clientId = String("ESP32-") + DEVICE_ID;

  _mqttClient.setKeepAlive(30); // Higher keepalive

  String availTopic = String("chamber/") + DEVICE_ID + "/availability";
  const char *willTopic = availTopic.c_str();

  if (_mqttClient.connect(clientId.c_str(), MQTT_USERNAME, MQTT_PASSWORD,
                          willTopic, 1, true, "offline")) {
    DEBUG_PRINTLN("connected");
    String setTopic = String("chamber/") + DEVICE_ID + "/set";
    String presetSetTopic = String("chamber/") + DEVICE_ID + "/preset/set";
    String pidSetTopic = String("chamber/") + DEVICE_ID + "/pid/set";
    String humPidSetTopic =
        String("chamber/") + DEVICE_ID + "/pid/humidity/set";
    String autotuneSetTopic = String("chamber/") + DEVICE_ID + "/autotune/set";
    _mqttClient.subscribe(setTopic.c_str());
    _mqttClient.subscribe(presetSetTopic.c_str());
    _mqttClient.subscribe(pidSetTopic.c_str());
    _mqttClient.subscribe(humPidSetTopic.c_str());
    _mqttClient.subscribe(autotuneSetTopic.c_str());

    publishLog("success", "MQTT", "Connesso al Broker");
    publishPresets();
    publishPIDParameters();
    return true;
  } else {
    DEBUG_PRINT("failed, rc=");
    DEBUG_PRINT(_mqttClient.state());
    DEBUG_PRINTLN(" (Will retry after WiFi is stable)");
    return false;
  }
}

void MqttManager::callback(char *topic, byte *payload, unsigned int length) {
  char jsonBuffer[length + 1];
  memcpy(jsonBuffer, payload, length);
  jsonBuffer[length] = '\0';

  // Use DynamicJsonDocument for larger payloads and safer memory
  DynamicJsonDocument doc(2048);
  DeserializationError error = deserializeJson(doc, jsonBuffer);

  if (error) {
    DEBUG_PRINTF("[MQTT] JSON Parse Error: %s\n", error.c_str());
    return;
  }

  String sTopic = String(topic);
  DEBUG_PRINTF("[MQTT] Received on Topic: %s (Length: %d)\n", sTopic.c_str(),
               length);

  // --- ROBUST ROUTING ---
  // Using endsWith is safer against leading slashes or varying base topics
  bool isPresetSet = sTopic.endsWith("/preset/set");
  bool isManualSet = sTopic.endsWith("/set") && !isPresetSet;

  DEBUG_PRINTF("[MQTT] Routing -> Manual: %d, Preset: %d\n", isManualSet,
               isPresetSet);

  // 1. CONTROL COMMANDS (Only from .../set)
  if (isManualSet) {
    DEBUG_PRINTLN("[MQTT] Target: Control/Active");

    // Manual Setpoints
    if (doc.containsKey("temperature")) {
      float t = doc["temperature"];
      _control->setTemperatureSetpoint(t);
      DEBUG_PRINTF("[MQTT] Setpoint Temp -> %.1f\n", t);
    }
    if (doc.containsKey("humidity")) {
      float h = doc["humidity"];
      _control->setHumiditySetpoint(h);
      DEBUG_PRINTF("[MQTT] Setpoint Hum -> %.1f\n", h);
    }

    // Mode & Actions
    if (doc.containsKey("mode")) {
      const char *mode = doc["mode"];
      if (strcmp(mode, "auto") == 0)
        _control->setMode(MODE_AUTO);
      else if (strcmp(mode, "manual") == 0)
        _control->setMode(MODE_MANUAL);
    }

    if (doc.containsKey("action")) {
      String action = doc["action"].as<String>();
      if (action == "start_program") {
        String name = doc["name"] | "Programma";
        float temp = doc["temperature"] | 0.0f;
        float hum = doc["humidity"] | 0.0f;
        uint32_t duration = doc["durationMinutes"] | 0;
        if (duration > 0)
          _control->startProgram(name, temp, hum, duration);
      } else if (action == "stop_program") {
        _control->stopProgram();
      }
    }
  }

  // 2. PRESET MANAGEMENT (Only from .../preset/set)
  if (isPresetSet) {
    DEBUG_PRINTLN("[MQTT] Target: Preset Database");
    String action = doc["action"].as<String>();
    String msg;

    if (action == "create_preset") {
      DEBUG_PRINTLN("[MQTT] Executing handleCreatePreset...");
      if (_api->handleCreatePreset(payload, length, msg)) {
        publishLog("success", "Presets", "Programma creato");
        publishPresets();
      } else {
        DEBUG_PRINTF("[MQTT] Create Failed: %s\n", msg.c_str());
        publishLog("error", "Presets", msg.c_str());
      }
    } else if (action == "update_preset") {
      String id = doc["id"] | "";
      if (id != "" && _api->handleUpdatePreset(id, payload, length, msg)) {
        publishLog("success", "Presets", "Programma aggiornato");
        publishPresets();
      } else
        publishLog("error", "Presets", "Update fallito");
    } else if (action == "delete_preset") {
      String id = doc["id"] | "";
      if (id != "" && _api->handleDeletePreset(id, msg)) {
        publishLog("success", "Presets", "Programma eliminato");
        publishPresets();
      } else
        publishLog("error", "Presets", "Eliminazione fallita");
    } else if (action == "request_presets") {
      publishPresets();
    }
  }

  // 3. PID PARAMETERS (Only from .../pid/set)
  bool isPidSet = sTopic.endsWith("/pid/set");
  if (isPidSet) {
    DEBUG_PRINTLN("[MQTT] Target: PID Parameters");
    uint64_t version =
        doc["ver"] | 0ULL; // Extract version 64-bit (0 if not present)

    if (doc.containsKey("reset") && doc["reset"] == true) {
      DEBUG_PRINTLN("[MQTT] Resetting PID to defaults");
      _control->setPIDParameters(PID_KP, PID_KI, PID_KD, version);
      publishLog("success", "Control",
                 "Parametri PID ripristinati ai valori di default via MQTT");
    } else if (doc.containsKey("kp") && doc.containsKey("ki") &&
               doc.containsKey("kd")) {
      float kp = doc["kp"];
      float ki = doc["ki"];
      float kd = doc["kd"];
      _control->setPIDParameters(kp, ki, kd, version);
      publishLog("success", "Control", "Parametri PID aggiornati via MQTT");
    }
    publishPIDStatus(version, "ram"); // Immediate confirmation with version
  }

  // 4. HUMIDITY PI PARAMETERS (Only from .../pid/humidity/set)
  bool isHumPidSet = sTopic.endsWith("/pid/humidity/set");
  if (isHumPidSet) {
    DEBUG_PRINTLN("[MQTT] Target: Humidity PI Parameters");
    uint64_t version = doc["ver"] | 0ULL;
    if (doc.containsKey("reset") && doc["reset"] == true) {
      DEBUG_PRINTLN("[MQTT] Resetting Hum PI to defaults");
      _control->setHumidityPIParameters(HUM_PI_KP, HUM_PI_KI, version);
      _lastHKp = HUM_PI_KP;
      _lastHKi = HUM_PI_KI;
      publishLog("success", "Control",
                 "Parametri PI Umidità ripristinati via MQTT");
    } else if (doc.containsKey("kp") && doc.containsKey("ki")) {
      float kp = doc["kp"];
      float ki = doc["ki"];
      _control->setHumidityPIParameters(kp, ki, version);
      _lastHKp = kp; // Update cache immediately to prevent ghost update loop
      _lastHKi = ki;
      publishLog("success", "Control",
                 "Parametri PI Umidità aggiornati via MQTT");
    }
    publishPIDStatus(version, "status");
  }

  // 5. AUTOTUNE CONTROL (Only from .../autotune/set)
  bool isAutotuneSet = sTopic.endsWith("/autotune/set");
  if (isAutotuneSet) {
    DEBUG_PRINTLN("[MQTT] Target: Autotune Control");
    String action = doc["action"] | "";
    String type = doc["type"] | "temp"; // default to temp
    String msg;

    if (action == "start") {
      if (type == "thermal" || type == "temp") {
        _api->handleAutotuneStart(msg);
        publishLog("info", "Autotune", "Calibrazione Termica avviata via MQTT");
      } else if (type == "humidity" || type == "hum") {
        _api->handleHumidityAutotuneStart(msg);
        publishLog("info", "Autotune", "Calibrazione Umidità avviata via MQTT");
      }
    } else if (action == "abort") {
      if (type == "thermal" || type == "temp") {
        _api->handleAutotuneAbort(msg);
        publishLog("info", "Autotune",
                   "Calibrazione Termica interrotta via MQTT");
      } else if (type == "humidity" || type == "hum") {
        _api->handleHumidityAutotuneAbort(msg);
        publishLog("info", "Autotune",
                   "Calibrazione Umidità interrotta via MQTT");
      }
    }
  }
}

void MqttManager::publishPresets() {
  if (!_mqttClient.connected())
    return;

  String json = _api->getPresetsJson();
  String topic = String("chamber/") + DEVICE_ID + "/preset/list";

  // Publish with retain so clients get the list immediately on connect
  _mqttClient.publish(topic.c_str(), json.c_str(), true);

  DEBUG_PRINTLN("--- DEBUG: MQTT presets published ---");
}

void MqttManager::publishPIDParameters() {
  // Legacy method - calls new versioned method
  publishPIDStatus(0, "status");
}

void MqttManager::publishPIDStatus(uint64_t clientVer, const char *status) {
  if (!_mqttClient.connected())
    return;

  float kp, ki, kd;
  _control->getPIDParameters(kp, ki, kd);

  StaticJsonDocument<512> doc;
  doc["kp"] = round(kp * 100) / 100.0;
  doc["ki"] = round(ki * 100) / 100.0;
  doc["kd"] = round(kd * 100) / 100.0;
  doc["ver"] = clientVer;
  doc["fw_seq"] = _control->getFwSeq();
  doc["status"] = status;

  // Add Humidity PI
  float h_kp, h_ki;
  uint64_t h_ver;
  _control->getHumidityPIParameters(h_kp, h_ki, h_ver);
  JsonObject h_pid = doc.createNestedObject("humidity_pid");
  h_pid["kp"] = round(h_kp * 100) / 100.0;
  h_pid["ki"] = round(h_ki * 100) / 100.0;

  // Boot flag: notify clients of firmware restart
  if (_isFirstPublishPostBoot) {
    doc["boot"] = true;
    _isFirstPublishPostBoot = false;
    DEBUG_PRINTLN("[PID] Boot flag set - first publish after restart");
  }

  String buffer;
  serializeJson(doc, buffer);
  String topic = String("chamber/") + DEVICE_ID + "/pid/status";
  _mqttClient.publish(topic.c_str(), buffer.c_str(), true); // Retained

  DEBUG_PRINTF("[PID] Published status: ver=%llu, fw_seq=%u, status=%s\n",
               clientVer, _control->getFwSeq(), status);
}

void MqttManager::publishStatus(float temp, float hum, bool heater,
                                bool humidifier, const char *mode) {
  if (!_mqttClient.connected())
    return;

  if (millis() - _lastStatusPublish > MQTT_STATUS_INTERVAL) {
    _lastStatusPublish = millis();
    DynamicJsonDocument doc(2048);
    doc["temperature"] = temp;
    doc["humidity"] = hum;
    doc["heater"] = heater;
    doc["humidifier"] = humidifier;
    doc["mode"] = mode;
    doc["device_id"] = DEVICE_ID;
    doc["ip"] = WiFi.localIP().toString();
    doc["uptime"] = millis() / 1000;
    doc["version"] = FIRMWARE_VERSION;
    doc["sensor"] = "SHT40";
    doc["rssi"] = WiFi.RSSI();
    doc["heater_power"] = HEATER_TOTAL_POWER;

    // Calculate energy (Wh) = P(W) * t(h)
    // heaterOnTime is in ms, so t(h) = heaterOnTime / 3600000
    unsigned long heaterMs = _safety->getHeaterOnTime();
    float cycleWh = (HEATER_TOTAL_POWER * heaterMs) / 3600000.0f;
    doc["cycle_energy"] = cycleWh;
    doc["cycle_cost"] = (cycleWh / 1000.0f) * ENERGY_COST_KWH;

    // PID Debugging
    float p, i, d, out;
    _control->getPIDDebug(p, i, d, out);
    JsonObject pidDebug = doc.createNestedObject("pid_debug");
    pidDebug["p"] = p;
    pidDebug["i"] = i;
    pidDebug["d"] = d;
    pidDebug["output"] = out;

    // Humidity Debug
    float h_dc, h_int;
    _control->getHumidityDebug(h_dc, h_int);
    JsonObject humDebug = doc.createNestedObject("humidity_debug");
    humDebug["dc"] = round(h_dc * 10) / 10.0;
    humDebug["int"] = round(h_int * 10) / 10.0;

    JsonObject setpoints = doc.createNestedObject("setpoints");
    setpoints["temperature"] = _control->getTemperatureSetpoint();
    setpoints["humidity"] = _control->getHumiditySetpoint();

    JsonObject limits = doc.createNestedObject("limits");
    limits["tempMax"] = TEMP_SAFETY_MAX;
    limits["tempMin"] = TEMP_SAFETY_MIN;
    limits["heaterTimeout"] = MAX_HEATER_ON_TIME / 60000;

    JsonObject activeProg = doc.createNestedObject("active_program");
    bool isActive = _control->isProgramActive();
    activeProg["active"] = isActive;
    if (isActive) {
      activeProg["name"] = _control->getProgramName();
      activeProg["remaining"] = _control->getProgramRemainingSeconds();
    }

    DEBUG_PRINTF(
        "--- DEBUG: MQTT status publishing. programActive: %d, name: %s ---\n",
        isActive, isActive ? _control->getProgramName().c_str() : "N/A");

    // Autotune Status Integration
    JsonObject atStatus = doc.createNestedObject("autotune");
    bool humRunning = _control->isHumidityAutotuneRunning();
    bool thermalRunning = autotune.isRunning();

    atStatus["running"] = humRunning || thermalRunning;
    atStatus["type"] =
        humRunning ? "humidity" : (thermalRunning ? "thermal" : "none");

    if (thermalRunning) {
      atStatus["state"] = autotune.getStateString();
      atStatus["progress"] = autotune.getProgress();
    } else if (humRunning) {
      atStatus["state"] = String((int)_control->getHumidityAutotuneState());
      atStatus["progress"] = 50; // Match APIHandler behavior
    } else {
      atStatus["state"] = "Idle";
      atStatus["progress"] = 0;
    }

    String buffer;
    serializeJson(doc, buffer);
    String topic = String("chamber/") + DEVICE_ID + "/status";
    _mqttClient.publish(topic.c_str(), buffer.c_str(), true);

    // Heartbeat di disponibilità: inviamo online insieme ai dati per garantire
    // sincronia
    String availTopic = String("chamber/") + DEVICE_ID + "/availability";
    _mqttClient.publish(availTopic.c_str(), "online", true);
  }
}

void MqttManager::publishLog(const char *level, const char *component,
                             const char *message) {
  if (!_mqttClient.connected())
    return;
  StaticJsonDocument<256> doc;
  doc["level"] = level;
  doc["component"] = component;
  doc["message"] = message;
  char buffer[256];
  serializeJson(doc, buffer);
  String topic = String("chamber/") + DEVICE_ID + "/log";
  _mqttClient.publish(topic.c_str(), buffer, false);
}

void MqttManager::publishMetrics() {
  if (!_mqttClient.connected())
    return;

  StaticJsonDocument<256> doc;
  doc["pid_writes"] = _control->metrics.totalWrites;
  doc["pid_errors"] = _control->metrics.failedWrites;
  doc["nvs_crc_errors"] = _control->metrics.crcErrors;
  doc["fw_seq"] = _control->getFwSeq();

  String buffer;
  serializeJson(doc, buffer);
  String topic = String("chamber/") + DEVICE_ID + "/metrics";
  _mqttClient.publish(topic.c_str(), buffer.c_str(), false);

  DEBUG_PRINTF("[Metrics] Published: writes=%u, errors=%u, crc_errors=%u\n",
               _control->metrics.totalWrites, _control->metrics.failedWrites,
               _control->metrics.crcErrors);
}
