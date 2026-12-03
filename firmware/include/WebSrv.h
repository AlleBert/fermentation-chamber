// Web Server - HTTP REST API and WebSocket server
// Handles all web communication and serves static files

#ifndef WEB_SERVER_H
#define WEB_SERVER_H

#include "APIHandler.h"
#include "AuthLockout.h"
#include "Config.h"
#include "NetworkManager.h"
#include <Arduino.h>
#include <AsyncTCP.h>
#include <ESPAsyncWebServer.h>
#include <LittleFS.h>
#include <functional>

#include "RequestBody.h"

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

  // A socket may open without proving the token (this build of
  // ESPAsyncWebServer exposes no hook on the upgrade request), but it receives
  // nothing until it does. Slots are capped, so an unauthenticated peer can at
  // most occupy one of WS_MAX_CLIENTS.
  static const unsigned char kAuthSlots = WS_MAX_CLIENTS;
  bool isWsAuthenticated(uint32_t id) const;
  void markWsAuthenticated(uint32_t id);
  void forgetWsClient(uint32_t id);
  void sendToAuthenticated(const String &frame);
  uint32_t _wsIds[kAuthSlots] = {0};
  bool _wsAuthed[kAuthSlots] = {false};

  // Chunk reassembly for the PUT /api/presets/{id} body (see RequestBody.h).
  RequestBody putBody;
  long putOwner = -1;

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

  // Per-IP brute-force lockout. The policy lives in AuthLockout.h so the host
  // suite can prove it; this member is only the state. A saturated table fails
  // closed (429) rather than evicting a live counter, otherwise a few rotating
  // addresses would reset each other and the lockout would never fire.
  AuthLockout authLockout{AUTH_MAX_FAILS, AUTH_LOCKOUT_MS};
};

#endif // WEB_SERVER_H