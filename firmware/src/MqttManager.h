#ifndef MQTT_MANAGER_H
#define MQTT_MANAGER_H

#include "Config.h"
#include <Arduino.h>
#include <PubSubClient.h>
#include <WiFiClientSecure.h>

// Forward declarations
class ControlLogic;
class HardwareManager;

class MqttManager {
public:
  MqttManager(ControlLogic *control, HardwareManager *hardware);
  void begin();
  void update();
  void loop();

  bool isConnected();
  void publishStatus(float temp, float hum, bool heater, bool humidifier,
                     bool fan, const char *mode);
  void publishLog(const char *level, const char *component,
                  const char *message);

private:
  ControlLogic *_control;
  HardwareManager *_hardware;

  WiFiClientSecure _wifiClient;
  PubSubClient _mqttClient;

  // Connection timing
  unsigned long _lastReconnectAttempt;
  unsigned long _lastStatusPublish;

  // internal methods
  boolean reconnect();
  void callback(char *topic, byte *payload, unsigned int length);
  void setupTls();
};

#endif
