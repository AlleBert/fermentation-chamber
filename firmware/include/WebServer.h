// Web Server - HTTP REST API and WebSocket server
// Handles all web communication and serves static files

#ifndef WEB_SERVER_H
#define WEB_SERVER_H

#include <Arduino.h>
#include <WiFi.h>
#include <ESPAsyncWebServer.h>
#include <AsyncTCP.h>
#include <ArduinoJson.h>
#include <LittleFS.h>
#include "Config.h"
#include "HardwareManager.h"
#include "ControlLogic.h"
#include "SafetyManager.h"

class WebServerManager {
public:
  WebServerManager(HardwareManager* hw, ControlLogic* ctrl, SafetyManager* safety);
  
  // Initialization
  bool begin();
  
  // Update method (call in loop for WebSocket broadcasts)
  void update(float temp, float humidity);
  
  // WiFi management
  bool connectWiFi();
  String getIPAddress();

private:
  // Component references
  HardwareManager* hardware;
  ControlLogic* control;
  SafetyManager* safety;
  
  // Web server and WebSocket
  AsyncWebServer* server;
  AsyncWebSocket* ws;
  
  // Timing
  unsigned long lastWSBroadcast;
  
  // Setup methods
  void setupRoutes();
  void setupWebSocket();
  bool setupFileSystem();
  
  // REST API handlers
  void handleGetStatus(AsyncWebServerRequest* request);
  void handleSetSetpoints(AsyncWebServerRequest* request, uint8_t* data, size_t len);
  void handleSetHeater(AsyncWebServerRequest* request, uint8_t* data, size_t len);
  void handleSetHumidifier(AsyncWebServerRequest* request, uint8_t* data, size_t len);
  void handleSetMode(AsyncWebServerRequest* request, uint8_t* data, size_t len);
  void handleSetPID(AsyncWebServerRequest* request, uint8_t* data, size_t len);
  
  // WebSocket handlers
  void onWebSocketEvent(AsyncWebSocket* server, AsyncWebSocketClient* client,
                       AwsEventType type, void* arg, uint8_t* data, size_t len);
  void broadcastUpdate(float temp, float humidity);
  
  // Helper methods
  void sendJsonResponse(AsyncWebServerRequest* request, int code, 
                       bool success, const String& message);
  String getModeString(ControlMode mode);
};

#endif // WEB_SERVER_H
