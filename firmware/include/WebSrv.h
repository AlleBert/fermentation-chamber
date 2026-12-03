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

  // Write protection: every write endpoint requires the shared token
  // (X-Api-Token header). Fails closed when API_TOKEN is empty; compared in
  // constant time. See AuthToken.h / secrets.h.
  bool isAuthorized(AsyncWebServerRequest *request);
  bool requireWriteAuth(AsyncWebServerRequest *request);

  // Per-IP brute-force lockout: a tiny fixed-size table counting consecutive
  // 401s. After AUTH_MAX_FAILS within AUTH_LOCKOUT_MS an IP gets 429; a
  // successful auth resets its counter; a full table evicts the entry with
  // the oldest last-failure. See Config.h.
  struct AuthLockoutEntry {
    bool inUse;
    char ip[16]; // dotted-quad IPv4 + NUL
    uint32_t lastFailureMs;
    uint16_t consecutiveFails;
  };
  static constexpr uint8_t kAuthLockoutSize = 4;
  AuthLockoutEntry authLockout[kAuthLockoutSize] = {};
  int authLockoutFind(const char *ip) const;
  void authLockoutClear(int slot);
  int authLockoutRecordFailure(const char *ip, uint32_t nowMs);
};

#endif // WEB_SERVER_H