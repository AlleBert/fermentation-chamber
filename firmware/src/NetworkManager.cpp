#include "NetworkManager.h"
#include <ESPmDNS.h>

NetworkManager::NetworkManager() : lastReconnectAttempt(0) {}

bool NetworkManager::begin() {
  DEBUG_PRINTLN("Initializing Network Manager...");
  // Deliberately no network update listener: until a signed update path
  // exists, firmware can only be flashed over USB.
  DEBUG_PRINTLN("Update path: usb-only (no LAN ota)");
  return connect();
}

bool NetworkManager::connect() {
  if (WIFI_SSID[0] == '\0') {
    DEBUG_PRINTLN("WiFi is not configured.");
    return false;
  }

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

  onConnected();
  _wasConnected = true;
  return true;
}

void NetworkManager::onConnected() {
  // NTP and mDNS were started once, inside the initial connect. After the AP
  // comes back up the interface has a new (or re-asserted) address and the
  // responder is gone, so fermentation-chamber.local stops resolving and the
  // clock falls back to 1970 - and the only way to get either back was a
  // reboot.
  DEBUG_PRINTLN("Initializing NTP...");
  configTime(0, 0, NTP_SERVER);
  setenv("TZ", TZ_INFO, 1);
  tzset();

  MDNS.end();
  if (!MDNS.begin(WIFI_HOSTNAME)) {
    DEBUG_PRINTLN("Error setting up MDNS responder!");
  } else {
    DEBUG_PRINTLN("mDNS responder started: fermentation-chamber.local");
    MDNS.addService("http", "tcp", 80);
  }
}

void NetworkManager::update() {
  const bool up = (WiFi.status() == WL_CONNECTED);

  // Edge-triggered service (re)start.
  if (up && !_wasConnected)
    onConnected();
  _wasConnected = up;

  // Simple reconnection logic if needed
  if (WIFI_SSID[0] != '\0' && WiFi.status() != WL_CONNECTED) {
    unsigned long now = millis();
    if (now - lastReconnectAttempt > 30000) { // Try to reconnect every 30s
      DEBUG_PRINTLN("WiFi lost! Attempting reconnection...");
      lastReconnectAttempt = now;
      WiFi.reconnect();
    }
  }
}

bool NetworkManager::isConnected() { return WiFi.status() == WL_CONNECTED; }

int NetworkManager::getRSSI() {
  return WiFi.status() == WL_CONNECTED ? WiFi.RSSI() : 0;
}

String NetworkManager::getIPAddress() {
  if (isConnected()) {
    return WiFi.localIP().toString();
  }
  return "0.0.0.0";
}
