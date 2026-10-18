// Web Server - HTTP REST API and WebSocket server
// Handles all web communication and serves static files

#ifndef WEB_SERVER_H
#define WEB_SERVER_H

#include "APIHandler.h"
#include "Config.h"
#include "NetworkManager.h"
#include <Arduino.h>
#include <AsyncTCP.h>
#include <ESPAsyncWebServer.h>
#include <LittleFS.h>
#include <functional>

class WebServerManager {
public:
  WebServerManager(NetworkManager *network, APIHandler *api);

  // Initialization
  bool begin();

  // Update method (call in loop for WebSocket broadcasts)
  void update(float temp, float humidity);
  void broadcastUpdate(float temp, float humidity);

private:
  // Component references
  NetworkManager *network;
  APIHandler *api;

  // Web server and WebSocket
  AsyncWebServer server;
  AsyncWebSocket ws;

  // Timing
  unsigned long lastWSBroadcast;

  // Setup methods
  void setupRoutes();
  void setupStaticFiles();
  void setupWebSocket();
  void setupAPIEndpoints();

  // File system
  void listDir(const char *dirname, uint8_t levels);
  bool setupFileSystem();

  void onWebSocketEvent(AsyncWebSocket *server, AsyncWebSocketClient *client,
                        AwsEventType type, void *arg, uint8_t *data,
                        size_t len);

  // API helpers
  void sendJsonResponse(AsyncWebServerRequest *request, int code, bool success,
                        const String &message);

  // Write protection: every write endpoint and OTA require the shared token
  // (X-Api-Token header) when API_TOKEN is configured. See secrets.h.
  bool isAuthorized(AsyncWebServerRequest *request);
  bool requireWriteAuth(AsyncWebServerRequest *request);
};

#endif // WEB_SERVER_H