#include "NetworkManager.h"
#include <ArduinoOTA.h>
#include <ESPmDNS.h>

NetworkManager::NetworkManager() : lastReconnectAttempt(0) {}

bool NetworkManager::begin() {
  DEBUG_PRINTLN("Initializing Network Manager...");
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

  // Initialize NTP
  DEBUG_PRINTLN("Initializing NTP...");
  configTime(0, 0, NTP_SERVER);
  setenv("TZ", TZ_INFO, 1);
  tzset();

  // Setup OTA
  setupOTA();

  // Setup mDNS
  if (!MDNS.begin(WIFI_HOSTNAME)) {
    DEBUG_PRINTLN("Error setting up MDNS responder!");
  } else {
    DEBUG_PRINTLN("mDNS responder started: fermentation-chamber.local");
    MDNS.addService("http", "tcp", 80);
  }

  return true;
}

void NetworkManager::update() {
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

String NetworkManager::getIPAddress() {
  if (isConnected()) {
    return WiFi.localIP().toString();
  }
  return "0.0.0.0";
}
void NetworkManager::setupOTA() {
  ArduinoOTA.setHostname(WIFI_HOSTNAME);

  ArduinoOTA.onStart([]() {
    String type;
    if (ArduinoOTA.getCommand() == U_FLASH) {
      type = "sketch";
    } else { // U_SPIFFS
      type = "filesystem";
    }
    // NOTE: if updating SPIFFS this would be the place to unmount SPIFFS using
    // SPIFFS.end()
    Serial.println("Start updating " + type);
  });

  ArduinoOTA.onEnd([]() { Serial.println("\nEnd"); });

  ArduinoOTA.onProgress([](unsigned int progress, unsigned int total) {
    Serial.printf("Progress: %u%%\r", (progress / (total / 100)));
  });

  ArduinoOTA.onError([](ota_error_t error) {
    Serial.printf("Error[%u]: ", error);
    if (error == OTA_AUTH_ERROR)
      Serial.println("Auth Failed");
    else if (error == OTA_BEGIN_ERROR)
      Serial.println("Begin Failed");
    else if (error == OTA_CONNECT_ERROR)
      Serial.println("Connect Failed");
    else if (error == OTA_RECEIVE_ERROR)
      Serial.println("Receive Failed");
    else if (error == OTA_END_ERROR)
      Serial.println("End Failed");
  });

  ArduinoOTA.begin();
}

void NetworkManager::handleOTA() { ArduinoOTA.handle(); }
