#ifndef NETWORK_MANAGER_H
#define NETWORK_MANAGER_H

#include "Config.h"
#include <Arduino.h>
#include <WiFi.h>

class NetworkManager {
public:
  NetworkManager();

  // Initialize WiFi connection
  bool begin();

  // Check connection status and reconnect if needed
  void update();

  // Status helpers
  bool isConnected();
  String getIPAddress();

  // OTA Updates
  void setupOTA();
  void handleOTA();

private:
  unsigned long lastReconnectAttempt;
  bool connect();
};

#endif // NETWORK_MANAGER_H
