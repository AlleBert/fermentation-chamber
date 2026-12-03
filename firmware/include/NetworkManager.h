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

  // (Re)start the services that only exist once the radio is up: NTP
  // and mDNS. Called on the disconnected -> connected edge.
  void onConnected();

  bool wasConnected() const { return _wasConnected; }

  // Check connection status and reconnect if needed
  void update();

  // Status helpers
  bool isConnected();
  String getIPAddress();
  int getRSSI();

private:
  unsigned long lastReconnectAttempt;
  bool _wasConnected = false;
  bool connect();
};

#endif // NETWORK_MANAGER_H
