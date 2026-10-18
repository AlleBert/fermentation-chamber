#include "WebSrv.h"
#include <LittleFS.h>
#include <Update.h>

WebServerManager::WebServerManager(NetworkManager *network, APIHandler *api)
    : network(network), api(api), server(WEB_SERVER_PORT), ws("/ws"),
      lastWSBroadcast(0) {}

bool WebServerManager::begin() {
  DEBUG_PRINTLN("Initializing Web Server...");

  if (!setupFileSystem()) {
    DEBUG_PRINTLN("ERROR: Filesystem initialization failed.");
    return false;
  }

  if (!network->begin()) {
    DEBUG_PRINTLN("WARNING: WiFi connection timed out.");
  }

  setupRoutes();
  server.begin();

  if (strlen(API_TOKEN) == 0) {
    DEBUG_PRINTLN("WARNING: API_TOKEN is empty - write API and OTA are "
                  "UNPROTECTED (development/simulation only)");
  } else {
    DEBUG_PRINTLN("API token protection enabled (write API + OTA)");
  }

  DEBUG_PRINTLN("Web server started successfully");
  DEBUG_PRINTLN("Access at: http://" + network->getIPAddress());

  return true;
}

bool WebServerManager::setupFileSystem() {
  DEBUG_PRINTLN("WebSrv: Filesystem ready.");
  return true;
}

void WebServerManager::listDir(const char *dirname, uint8_t levels) {
  DEBUG_PRINTF("=== Listing directory: %s ===\n", dirname);
  File root = LittleFS.open(dirname);
  if (!root || !root.isDirectory()) {
    DEBUG_PRINTLN("!!! FAILED to open directory");
    return;
  }

  File file = root.openNextFile();
  int fileCount = 0;
  int dirCount = 0;

  while (file) {
    if (file.isDirectory()) {
      dirCount++;
      DEBUG_PRINTF("  [DIR]  %s\n", file.path());
      if (levels)
        listDir(file.path(), levels - 1);
    } else {
      fileCount++;
      DEBUG_PRINTF("  [FILE] %s (size: %u bytes)\n", file.path(), file.size());
    }
    file = root.openNextFile();
  }
  DEBUG_PRINTF("=== Total: %d files, %d directories ===\n", fileCount,
               dirCount);
}

void WebServerManager::setupRoutes() {
  setupAPIEndpoints();
  setupWebSocket();
  setupStaticFiles();
}

void WebServerManager::setupStaticFiles() {
  server.onNotFound([this](AsyncWebServerRequest *request) {
    String url = request->url();
    if (url.startsWith("/api/"))
      return;

    String path = url;
    if (path == "/")
      path = "/index.html";

    // Determine content type
    String contentType = "text/plain";
    if (path.endsWith(".html"))
      contentType = "text/html";
    else if (path.endsWith(".css"))
      contentType = "text/css";
    else if (path.endsWith(".js"))
      contentType = "application/javascript";
    else if (path.endsWith(".json"))
      contentType = "application/json";
    else if (path.endsWith(".png"))
      contentType = "image/png";
    else if (path.endsWith(".jpg"))
      contentType = "image/jpeg";
    else if (path.endsWith(".ico"))
      contentType = "image/x-icon";
    else if (path.endsWith(".svg"))
      contentType = "image/svg+xml";

    String gzPath = path + ".gz";
    bool gzExists = LittleFS.exists(gzPath);
    bool fileExists = LittleFS.exists(path);

    if (gzExists || fileExists) {
      String finalPath = gzExists ? gzPath : path;
      DEBUG_PRINTF("[REQ] %s (Free Heap: %u bytes)\n", finalPath.c_str(),
                   ESP.getFreeHeap());

      // Use the FS and path based beginResponse - it handles file
      // opening/closing and chunking internally and safely for asynchronous
      // responses.
      AsyncWebServerResponse *response =
          request->beginResponse(LittleFS, finalPath, contentType);

      if (gzExists) {
        response->addHeader("Content-Encoding", "gzip");
      }

      response->addHeader("Cache-Control", "max-age=3600");
      response->addHeader("Connection", "close");

      request->send(response);
      return;
    }

    DEBUG_PRINTF("[404] %s (Free Heap: %u bytes)\n", url.c_str(),
                 ESP.getFreeHeap());
    request->send(404, "text/plain", "File Not Found");
  });
}

void WebServerManager::setupAPIEndpoints() {
  DEBUG_PRINTLN("Registering API endpoints...");

  server.on("/api/status", HTTP_GET, [this](AsyncWebServerRequest *request) {
    request->send(200, "application/json", api->getStatusJson(network));
  });

  server.on(
      "/api/autotune/status", HTTP_GET, [this](AsyncWebServerRequest *request) {
        request->send(200, "application/json", api->getAutotuneStatusJson());
      });

  server.on("/api/autotune/results", HTTP_GET,
            [this](AsyncWebServerRequest *request) {
              request->send(200, "application/json",
                            api->getAutotuneResultsJson());
            });

  server.on("/api/autotune/humidity/status", HTTP_GET,
            [this](AsyncWebServerRequest *request) {
              request->send(200, "application/json",
                            api->getHumidityAutotuneStatusJson());
            });

  server.on("/api/autotune/humidity/results", HTTP_GET,
            [this](AsyncWebServerRequest *request) {
              request->send(200, "application/json",
                            api->getHumidityAutotuneResultsJson());
            });

  server.on("/api/autotune/log", HTTP_GET,
            [this](AsyncWebServerRequest *request) {
              request->send(200, "text/csv", api->getAutotuneLogCsv());
            });

  server.on("/api/presets", HTTP_GET, [this](AsyncWebServerRequest *request) {
    request->send(200, "application/json", api->getPresetsJson());
  });

  struct DataEndpoint {
    const char *path;
    bool (APIHandler::*handler)(uint8_t *, size_t, String &);
  };

  const DataEndpoint dataEndpoints[] = {
      {"/api/setpoints", &APIHandler::handleSetSetpoints},
      {"/api/heater", &APIHandler::handleSetHeater},
      {"/api/humidifier", &APIHandler::handleSetHumidifier},
      {"/api/mode", &APIHandler::handleSetMode},
      {"/api/pid", &APIHandler::handleSetPID},
      {"/api/pid/humidity", &APIHandler::handleSetHumidityPID},
      {"/api/presets", &APIHandler::handleCreatePreset},
      {"/api/program/start", &APIHandler::handleStartProgram}};

  for (const auto &endpoint : dataEndpoints) {
    server.on(
        endpoint.path, HTTP_POST, [](AsyncWebServerRequest *request) {}, NULL,
        [this, endpoint](AsyncWebServerRequest *request, uint8_t *data,
                         size_t len, size_t index, size_t total) {
          if (!requireWriteAuth(request)) {
            return;
          }
          String msg;
          bool success = (api->*(endpoint.handler))(data, len, msg);
          sendJsonResponse(request, success ? 200 : 400, success, msg);
        });
  }

  struct ActionEndpoint {
    const char *path;
    bool (APIHandler::*handler)(String &);
  };

  const ActionEndpoint actionEndpoints[] = {
      {"/api/autotune/start", &APIHandler::handleAutotuneStart},
      {"/api/autotune/abort", &APIHandler::handleAutotuneAbort},
      {"/api/autotune/humidity/start",
       &APIHandler::handleHumidityAutotuneStart},
      {"/api/autotune/humidity/abort",
       &APIHandler::handleHumidityAutotuneAbort},
      {"/api/program/stop", &APIHandler::handleStopProgram},
      {"/api/safety/reset", &APIHandler::handleResetSafety}};

  for (const auto &endpoint : actionEndpoints) {
    server.on(endpoint.path, HTTP_POST,
              [this, endpoint](AsyncWebServerRequest *request) {
                if (!requireWriteAuth(request)) {
                  return;
                }
                String msg;
                bool success = (api->*(endpoint.handler))(msg);
                sendJsonResponse(request, success ? 200 : 400, success, msg);
              });
  }

  server.on(
      "/api/presets/*", HTTP_PUT, [](AsyncWebServerRequest *request) {}, NULL,
      [this](AsyncWebServerRequest *request, uint8_t *data, size_t len,
             size_t index, size_t total) {
        if (!requireWriteAuth(request)) {
          return;
        }
        String url = request->url();
        String id = url.substring(url.lastIndexOf('/') + 1);
        String msg;
        bool success = api->handleUpdatePreset(id, data, len, msg);
        sendJsonResponse(request, success ? 200 : 400, success, msg);
      });

  server.on("/api/presets/*", HTTP_DELETE,
            [this](AsyncWebServerRequest *request) {
              if (!requireWriteAuth(request)) {
                return;
              }
              String url = request->url();
              String id = url.substring(url.lastIndexOf('/') + 1);
              String msg;
              bool success = api->handleDeletePreset(id, msg);
              sendJsonResponse(request, success ? 200 : 400, success, msg);
            });

  server.on(
      "/api/ota", HTTP_POST,
      [this](AsyncWebServerRequest *request) {
        if (!requireWriteAuth(request)) {
          return;
        }
        bool success = !Update.hasError();
        String json = success
                          ? "{\"success\":true,\"message\":\"Update "
                            "completato. Riavvio...\"}"
                          : "{\"success\":false,\"message\":\"Errore OTA\"}";
        AsyncWebServerResponse *response = request->beginResponse(
            success ? 200 : 500, "application/json", json);
        response->addHeader("Connection", "close");
        if (success) {
          request->onDisconnect([]() {
            delay(100);
            ESP.restart();
          });
        }
        request->send(response);
      },
      [this](AsyncWebServerRequest *request, String filename, size_t index,
             uint8_t *data, size_t len, bool final) {
        if (index == 0) {
          // Never touch flash for an unauthenticated upload; the 401 itself is
          // sent by the completion handler.
          if (!isAuthorized(request)) {
            DEBUG_PRINTLN("[AUTH] rejected OTA upload");
            return;
          }
          if (!Update.begin(UPDATE_SIZE_UNKNOWN)) {
            Update.printError(Serial);
          }
        }
        if (!Update.hasError()) {
          Update.write(data, len);
        }
        if (final) {
          Update.end(true);
        }
      });
}

void WebServerManager::sendJsonResponse(AsyncWebServerRequest *request,
                                        int code, bool success,
                                        const String &message) {
  String json = "{\"success\":" + String(success ? "true" : "false") +
                ",\"message\":\"" + message + "\"}";
  request->send(code, "application/json", json);
}

bool WebServerManager::isAuthorized(AsyncWebServerRequest *request) {
  if (strlen(API_TOKEN) == 0) {
    return true; // No token configured: development/simulation only.
  }
  return request->hasHeader("X-Api-Token") &&
         request->header("X-Api-Token") == API_TOKEN;
}

bool WebServerManager::requireWriteAuth(AsyncWebServerRequest *request) {
  if (isAuthorized(request)) {
    return true;
  }
  DEBUG_PRINTF("[AUTH] rejected %s %s\n", request->methodToString(),
               request->url().c_str());
  request->send(401, "application/json",
                "{\"success\":false,\"message\":\"Token API mancante o non "
                "valido\"}");
  return false;
}

void WebServerManager::setupWebSocket() {
  ws.onEvent([this](AsyncWebSocket *server, AsyncWebSocketClient *client,
                    AwsEventType type, void *arg, uint8_t *data, size_t len) {
    if (type == WS_EVT_CONNECT)
      DEBUG_PRINTF("WS client #%u connected\n", client->id());
    else if (type == WS_EVT_DISCONNECT)
      DEBUG_PRINTF("WS client #%u disconnected\n", client->id());
  });
  server.addHandler(&ws);
}

void WebServerManager::update(float temp, float humidity) {
  ws.cleanupClients();
  if (millis() - lastWSBroadcast >= WS_BROADCAST_INTERVAL) {
    broadcastUpdate(temp, humidity);
    lastWSBroadcast = millis();
  }
}

void WebServerManager::onWebSocketEvent(AsyncWebSocket *server,
                                        AsyncWebSocketClient *client,
                                        AwsEventType type, void *arg,
                                        uint8_t *data, size_t len) {
  // logic handled in setupWebSocket lambda
}

void WebServerManager::broadcastUpdate(float temp, float humidity) {
  // Frame shape is part of the published contract (shared/api-contract.json):
  //   {"type":"update","data":<SystemStatus>}
  // The webapp client ignores anything else.
  String frame = "{\"type\":\"update\",\"data\":";
  frame += api->getStatusJson(network);
  frame += "}";
  ws.textAll(frame);
}