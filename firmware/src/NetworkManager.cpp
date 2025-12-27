#include "NetworkManager.h"

NetworkManager::NetworkManager() : lastReconnectAttempt(0) {}

bool NetworkManager::begin() {
  DEBUG_PRINTLN("Initializing Network Manager...");
  return connect();
}

bool NetworkManager::connect() {
  DEBUG_PRINTLN("Connecting to WiFi...");
  DEBUG_PRINT("SSID: ");
  DEBUG_PRINTLN(WIFI_SSID);

  WiFi.mode(WIFI_STA);
  WiFi.setHostname(WIFI_HOSTNAME);
  // Support for hidden networks: connect=true forces connection even if SSID is
  // not broadcast
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD, 0, NULL, true);

  unsigned long startTime = millis();
  while (WiFi.status() != WL_CONNECTED) {
    if (millis() - startTime > WIFI_TIMEOUT_MS) {
      DEBUG_PRINTLN("\nWiFi connection timeout!");
      return false;
    }
    delay(500);
    DEBUG_PRINT(".");
  }

  DEBUG_PRINTLN("\nWiFi connected!");
  DEBUG_PRINT("IP Address: ");
  DEBUG_PRINTLN(WiFi.localIP());

  // Initialize NTP
  DEBUG_PRINTLN("Initializing NTP...");
  configTime(0, 0, NTP_SERVER);
  setenv("TZ", TZ_INFO, 1);
  tzset();

  return true;
}

void NetworkManager::update() {
  // Simple reconnection logic if needed
  if (WiFi.status() != WL_CONNECTED) {
    unsigned long now = millis();
    if (now - lastReconnectAttempt > 30000) { // Try to reconnect every 30s
      DEBUG_PRINTLN("WiFi lost! Attempting reconnection...");
      lastReconnectAttempt = now;
      WiFi.reconnect();
    }
  }
}

bool NetworkManager::isConnected() { return WiFi.status() == WL_CONNECTED; }

String NetworkManager::getIPAddress() {
  if (isConnected()) {
    return WiFi.localIP().toString();
  }
  return "0.0.0.0";
}
