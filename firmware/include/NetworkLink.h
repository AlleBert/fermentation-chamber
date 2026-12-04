// WiFi association, NTP and mDNS for the chamber.
//
// This class used to be called NetworkManager. CI's build broke on it: the
// Arduino-ESP32 core ships its own global `class NetworkManager` in
// libraries/Network/src/NetworkManager.h, and our header's guard name was the
// same, so which definition survived depended on include order and on the core
// version the runner happened to resolve. My local platform did not expose it,
// so four builds passed before CI caught it. Renamed, and the platform is pinned
// in platformio.ini so "it builds" means the same thing on every machine.

#ifndef NETWORK_LINK_H
#define NETWORK_LINK_H

#include "Config.h"
#include <Arduino.h>
#include <WiFi.h>

class NetworkLink {
public:
  NetworkLink();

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

#endif // NETWORK_LINK_H
