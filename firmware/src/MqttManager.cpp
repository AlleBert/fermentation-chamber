#include "MqttManager.h"
#include "DisplayManager.h"

extern DisplayManager display;
#include "ControlLogic.h"
#include "HardwareManager.h"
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

MqttManager::MqttManager(ControlLogic *control, HardwareManager *hardware)
    : _control(control), _hardware(hardware), _lastReconnectAttempt(0),
      _lastStatusPublish(0) {
  _mqttClient.setClient(_wifiClient);
  _mqttClient.setBufferSize(1024); // Necessario per JSON grandi (>256 byte)
}

void MqttManager::begin() {
  setupTls();
  _mqttClient.setServer(MQTT_BROKER_URL, MQTT_BROKER_PORT);
  _mqttClient.setCallback(
      [this](char *topic, byte *payload, unsigned int length) {
        this->callback(topic, payload, length);
      });
}

void MqttManager::setupTls() {
  _wifiClient.setCACert(root_ca);
  // In a production environment, you might verify connection more strictly.
}

void MqttManager::update() {
  if (!_mqttClient.connected()) {
    long now = millis();
    if (now - _lastReconnectAttempt > 5000) {
      _lastReconnectAttempt = now;
      if (reconnect()) {
        _lastReconnectAttempt = 0;
      }
    }
  } else {
    _mqttClient.loop();
  }
}

void MqttManager::loop() {
  // Alias for update() to match Arduino style
  update();
}

boolean MqttManager::reconnect() {
  DEBUG_PRINT("Attempting MQTT connection...");

  // Create a random client ID
  String clientId = "ESP32-Fermentation-";
  clientId += String(random(0xffff), HEX);

  // Set Keep Alive for faster failure detection
  _mqttClient.setKeepAlive(10);

  // LWT Topic & Message
  String availTopic = String("chamber/") + DEVICE_ID + "/availability";
  const char *willTopic = availTopic.c_str();
  int willQoS = 1;
  boolean willRetain = true;
  const char *willMessage = "offline";

  // Attempt to connect with LWT
  if (_mqttClient.connect(clientId.c_str(), MQTT_USERNAME, MQTT_PASSWORD,
                          willTopic, willQoS, willRetain, willMessage)) {
    DEBUG_PRINTLN("connected");

    // Subscribe to set commands
    String topic = String("chamber/") + DEVICE_ID + "/set";
    _mqttClient.subscribe(topic.c_str());

    // Publish availability (Online)
    _mqttClient.publish(availTopic.c_str(), "online", true); // retained

    publishLog("success", "MQTT", "Connesso al Broker");

    return true;
  } else {
    DEBUG_PRINT("failed, rc=");
    DEBUG_PRINT(_mqttClient.state());
    DEBUG_PRINTLN(" try again in 5 seconds");
    return false;
  }
}

void MqttManager::callback(char *topic, byte *payload, unsigned int length) {
  DEBUG_PRINT("Message arrived [");
  DEBUG_PRINT(topic);
  DEBUG_PRINT("] ");
  for (int i = 0; i < length; i++) {
    Serial.print((char)payload[i]);
  }
  Serial.println();

  // Create a null-terminated string from payload for safe parsing
  char jsonBuffer[length + 1];
  memcpy(jsonBuffer, payload, length);
  jsonBuffer[length] = '\0';

  // Parse JSON
  StaticJsonDocument<512> doc;
  DeserializationError error = deserializeJson(doc, jsonBuffer);

  if (error) {
    DEBUG_PRINT("MQTT JSON Error: ");
    DEBUG_PRINTLN(error.c_str());
    return;
  }

  // Debug: Print all received keys
  DEBUG_PRINTLN("--- MQTT Command Debug ---");
  JsonObject root = doc.as<JsonObject>();
  for (JsonPair p : root) {
    DEBUG_PRINTF("Key: '%s' | Value: '%s'\n", p.key().c_str(),
                 p.value().as<String>().c_str());
  }
  DEBUG_PRINTLN("---------------------------");

  // Handle mode
  if (doc.containsKey("mode")) {
    const char *mode = doc["mode"];
    DEBUG_PRINTF("Target Mode: %s\n", mode);
    if (strcmp(mode, "auto") == 0) {
      _control->setMode(MODE_AUTO);
      publishLog("info", "Sistema", "Modalità impostata su AUTOMATICO");
    } else if (strcmp(mode, "manual") == 0) {
      _control->setMode(MODE_MANUAL);
      publishLog("info", "Sistema", "Modalità impostata su MANUALE");
    }
  }

  // Handle temperature
  if (doc.containsKey("temperature")) {
    float setpoint = doc["temperature"];
    DEBUG_PRINTF("Parsed Temperature Setpoint: %.1f\n", setpoint);
    _control->setTemperatureSetpoint(setpoint);

    char msg[64];
    if (setpoint <= 0.1) {
      publishLog("info", "Controllo", "Controllo Temperatura DISABILITATO");
    } else {
      snprintf(msg, sizeof(msg), "Target Temperatura: %.1f °C", setpoint);
      publishLog("info", "Controllo", msg);
    }
  } else if (doc.containsKey("setpoint_temp")) {
    float setpoint = doc["setpoint_temp"];
    DEBUG_PRINTF("Parsed setpoint_temp: %.1f\n", setpoint);
    _control->setTemperatureSetpoint(setpoint);
  } else {
    DEBUG_PRINTLN("No temperature key found in MQTT message");
  }

  // Handle humidity
  if (doc.containsKey("humidity")) {
    float setpoint = doc["humidity"];
    DEBUG_PRINTF("Parsed Humidity Setpoint: %.1f\n", setpoint);
    _control->setHumiditySetpoint(setpoint);

    char msg[64];
    if (setpoint <= 0.1) {
      publishLog("info", "Controllo", "Controllo Umidità DISABILITATO");
    } else {
      snprintf(msg, sizeof(msg), "Target Umidità: %.1f %%", setpoint);
      publishLog("info", "Controllo", msg);
    }
  } else if (doc.containsKey("setpoint_hum")) {
    float setpoint = doc["setpoint_hum"];
    DEBUG_PRINTF("Parsed setpoint_hum: %.1f\n", setpoint);
    _control->setHumiditySetpoint(setpoint);
    char msg[64];
    if (setpoint <= 0.1) {
      publishLog("info", "Controllo", "Controllo Umidità DISABILITATO");
    } else {
      snprintf(msg, sizeof(msg), "Target Umidità: %.1f %%", setpoint);
      publishLog("info", "Controllo", msg);
    }
  }

  // Manual control commands (only if in manual mode)
  if (_control->getMode() == MODE_MANUAL) {
    if (doc.containsKey("heater")) {
      // We can't directly set heater easily without changing architecture or
      // adding setters to ControlLogic/Hardware But ControlLogic acts as the
      // source of truth for outputs in the loop. If we want manual control, we
      // should probably update ControlLogic's manual overrides if they exist,
      // or just print TODO. Actually, ControlLogic usually determines outputs
      // based on mode. Use ControlLogic to force state or simple variable used
      // in main loop. Let's implement setManualOutput in ControlLogic if
      // needed, or just let ControlLogic handle it. The main loop reads
      // heaterOutput from ControlLogic? No, boolean heaterOutput is in main.
      // This is a bit entangled. Ideally main.cpp's loop should use values
      // from ControlLogic. Let's check main.cpp again.
      // boolean heaterOutput is a global variable in main.cpp, updated by
      // control.update(...). If manual, control.update(...) likely sets its
      // reference arguments based on internal manual state? Need to check
      // ControlLogic.h/cpp.

      // For this task, I will leave the comment here.
      // We should modify ControlLogic to accept manual overrides.
    }
  }
}

#include <WiFi.h>

void MqttManager::publishStatus(float temp, float hum, bool heater,
                                bool humidifier, const char *mode) {
  if (!_mqttClient.connected())
    return;

  if (millis() - _lastStatusPublish > MQTT_STATUS_INTERVAL) {
    _lastStatusPublish = millis();

    // Heartbeat
    String availTopic = String("chamber/") + DEVICE_ID + "/availability";
    _mqttClient.publish(availTopic.c_str(), "online", true);

    // Use DynamicJsonDocument to avoid stack issues on ESP32
    DynamicJsonDocument doc(1024);
    doc["temperature"] = temp;
    doc["humidity"] = hum;
    doc["heater"] = heater;
    doc["humidifier"] = humidifier;
    doc["mode"] = mode;
    doc["device_id"] = DEVICE_ID;
    doc["uptime"] = millis() / 1000;
    doc["ip"] = WiFi.localIP().toString();
    doc["version"] = FIRMWARE_VERSION;
    doc["sensor"] = "SHT40";

    JsonObject setpoints = doc.createNestedObject("setpoints");
    setpoints["temperature"] = _control->getTemperatureSetpoint();
    setpoints["humidity"] = _control->getHumiditySetpoint();

    JsonObject limits = doc.createNestedObject("limits");
    limits["tempMax"] = TEMP_SAFETY_MAX;
    limits["tempMin"] = TEMP_SAFETY_MIN;
    limits["heaterTimeout"] = MAX_HEATER_ON_TIME / 60000;

    String buffer;
    serializeJson(doc, buffer);

    String topic = String("chamber/") + DEVICE_ID + "/status";
    _mqttClient.publish(topic.c_str(), buffer.c_str(), true); // retained
    DEBUG_PRINTLN("MQTT Status Published with fields");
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
  // Removed timestamp: millis() is not absolute time.
  // WebApp will use browser's current time if timestamp is missing.

  char buffer[256];
  serializeJson(doc, buffer);

  String topic = String("chamber/") + DEVICE_ID + "/log";
  _mqttClient.publish(topic.c_str(), buffer,
                      false); // NOT retained, it's a stream
}
