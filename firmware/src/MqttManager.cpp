#include "MqttManager.h"
#include "APIHandler.h"
#include "DisplayManager.h"

extern DisplayManager display;
#include "ControlLogic.h"
#include "HardwareManager.h"
#include <ArduinoJson.h>
#include <memory>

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
                         APIHandler *api)
    : _control(control), _hardware(hardware), _api(api),
      _lastReconnectAttempt(0), _lastStatusPublish(0) {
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
    String topic = String("chamber/") + DEVICE_ID + "/set";
    _mqttClient.subscribe(topic.c_str());
    // Segnale online rimosso da qui e spostato in publishStatus per heartbeat
    // continuo
    publishLog("success", "MQTT", "Connesso al Broker");
    publishPresets(); // Broadcast presets on connection
    return true;
  } else {
    DEBUG_PRINT("failed, rc=");
    DEBUG_PRINT(_mqttClient.state());
    DEBUG_PRINTLN(" (Will retry after WiFi is stable)");
    return false;
  }
}

void MqttManager::callback(char *topic, byte *payload, unsigned int length) {
  // Use a heap-allocated buffer for the JSON string to save stack space
  std::unique_ptr<char[]> jsonBuffer(new char[length + 1]);
  memcpy(jsonBuffer.get(), payload, length);
  jsonBuffer[length] = '\0';

  // Use DynamicJsonDocument on the heap for better stability with larger
  // messages
  DynamicJsonDocument doc(1024);
  DeserializationError error = deserializeJson(doc, jsonBuffer.get());

  if (error) {
    DEBUG_PRINTLN("JSON Parse Error");
    return;
  }

  DEBUG_PRINTF("MQTT Received: %s\n", jsonBuffer.get());

  // CRITICAL FIX: Only process manual setpoints if NO action is present
  // and the message is NOT a preset-related update.
  bool isAction = doc.containsKey("action");

  if (!isAction) {
    DEBUG_PRINTLN("Processing as Manual Command");

    // Mode control
    if (doc.containsKey("mode")) {
      const char *mode = doc["mode"];
      if (strcmp(mode, "auto") == 0)
        _control->setMode(MODE_AUTO);
      else if (strcmp(mode, "manual") == 0)
        _control->setMode(MODE_MANUAL);
    }

    // Manual Setpoints: Only update if explicitly provided and no action is in
    // progress
    if (doc.containsKey("temperature")) {
      float t = doc["temperature"];
      _control->setTemperatureSetpoint(t);
      DEBUG_PRINTF("Manual Temp Setpoint updated to: %.1f\n", t);
    }

    if (doc.containsKey("humidity")) {
      float h = doc["humidity"];
      _control->setHumiditySetpoint(h);
      DEBUG_PRINTF("Manual Hum Setpoint updated to: %.1f\n", h);
    }
  }

  // Handle Program Actions
  if (doc.containsKey("action")) {
    DEBUG_PRINTLN("Processing as Action Command");
    String action = doc["action"].as<String>();
    if (action == "start_program") {
      String name = doc["name"] | "Programma";
      float temp = doc["temperature"] | 0.0f;
      float hum = doc["humidity"] | 0.0f;
      uint32_t duration = doc["durationMinutes"] | 0;
      if (duration > 0) {
        _control->startProgram(name, temp, hum, duration);
      }
    } else if (action == "stop_program") {
      _control->stopProgram();
    } else if (action == "create_preset") {
      String msg;
      // Pass the heap-allocated buffer to avoid nested stack allocations
      if (_api->handleCreatePreset(payload, length, msg)) {
        publishLog("success", "Presets", "Programma creato via MQTT");
        publishPresets();
      } else {
        publishLog("error", "Presets", msg.c_str());
      }
    } else if (action == "update_preset") {
      String id = doc["id"] | "";
      String msg;
      if (id != "" && _api->handleUpdatePreset(id, payload, length, msg)) {
        publishLog("success", "Presets", "Programma aggiornato via MQTT");
        publishPresets();
      } else {
        publishLog("error", "Presets", msg == "" ? "ID mancante" : msg.c_str());
      }
    } else if (action == "delete_preset") {
      String id = doc["id"] | "";
      String msg;
      if (id != "" && _api->handleDeletePreset(id, msg)) {
        publishLog("success", "Presets", "Programma eliminato via MQTT");
        publishPresets();
      } else {
        publishLog("error", "Presets", msg == "" ? "ID mancante" : msg.c_str());
      }
    } else if (action == "request_presets") {
      publishPresets();
    }
  }
}

void MqttManager::publishPresets() {
  if (!_mqttClient.connected())
    return;

  String json = _api->getPresetsJson();
  String topic = String("chamber/") + DEVICE_ID + "/presets";

  // Publish with retain so clients get the list immediately on connect
  _mqttClient.publish(topic.c_str(), json.c_str(), true);

  DEBUG_PRINTLN("--- DEBUG: MQTT presets published ---");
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
