#include "WebSrv.h"
#include <LittleFS.h>
#include <Update.h>

WebServerManager::WebServerManager(NetworkManager *network, APIHandler *api)
    : network(network), api(api), server(WEB_SERVER_PORT), ws("/ws"),
      lastWSBroadcast(0) {}

bool WebServerManager::begin() {
  DEBUG_PRINTLN("Initializing Web Server...");

  // Initialize filesystem
  if (!setupFileSystem()) {
    DEBUG_PRINTLN(
        "ERROR: Filesystem initialization failed. Web server cannot start.");
    return false;
  }

  // Connect to WiFi via NetworkManager
  if (!network->begin()) {
    DEBUG_PRINTLN(
        "WARNING: WiFi connection timed out, but continuing startup...");
    // Do not return false, let the server start! WiFi might connect later.
  }

  // Setup all routes (includes WebSocket and APIs)
  setupRoutes();

  // Start server
  server.begin();

  DEBUG_PRINTLN("Web server started successfully");
  DEBUG_PRINTLN("Access at: http://" + network->getIPAddress());

  return true;
}

bool WebServerManager::setupFileSystem() {
  DEBUG_PRINTLN("WebSrv: Filesystem ready.");
  // listDir("/", 2); // Silent startup
  return true;
}

void WebServerManager::listDir(const char *dirname, uint8_t levels) {
  DEBUG_PRINTF("=== Listing directory: %s ===\n", dirname);
  File root = LittleFS.open(dirname);
  if (!root) {
    DEBUG_PRINTLN("!!! FAILED to open directory");
    return;
  }
  if (!root.isDirectory()) {
    DEBUG_PRINTLN("!!! NOT a directory");
    return;
  }

  File file = root.openNextFile();
  int fileCount = 0;
  int dirCount = 0;

  while (file) {
    if (file.isDirectory()) {
      dirCount++;
      DEBUG_PRINTF("  [DIR]  %s\n", file.path());
      if (levels) {
        listDir(file.path(), levels - 1);
      }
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

  // Static files with automatic GZIP support
  // DISABLE serveStatic TO DEBUG WITH CUSTOM HANDLER
  // auto *handler = &server.serveStatic("/", LittleFS, "/");

  // handler->setDefaultFile("index.html");
  // handler->setCacheControl("max-age=3600"); // 1 hour cache for development

  // CRITICAL: Enable automatic .gz file serving
  // When browser requests /file.js, server will first try /file.js.gz
  // handler->setTryGzipFirst(true);

  DEBUG_PRINTLN("Static handler configured:");
  DEBUG_PRINTLN("  - Default file: index.html");
  DEBUG_PRINTLN("  - Cache control: max-age=3600");
  DEBUG_PRINTLN("  - Try GZIP first: ENABLED");

  // Add custom request handler for serving files from LittleFS
  server.onNotFound([this](AsyncWebServerRequest *request) {
    String url = request->url();

    // Ignore API requests - they should be handled by registered routes.
    // If they reach here, it's a real 404 for the API.
    if (url.startsWith("/api/")) {
      return;
    }

    // Check if file exists (without .gz)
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

    // Check for GZIP version
    String gzPath = path + ".gz";
    bool gzExists = LittleFS.exists(gzPath);
    bool fileExists = LittleFS.exists(path);

    // Try to serve the file
    if (gzExists) {
      AsyncWebServerResponse *response =
          request->beginResponse(LittleFS, gzPath, contentType);

      if (response == NULL) {
        DEBUG_PRINTF("!!! ERROR: Failed to serve %s (OOM/MaxFiles)\n",
                     url.c_str());
        request->send(500, "text/plain", "Internal Server Error");
        return;
      }

      response->addHeader("Content-Encoding", "gzip");
      response->addHeader("Cache-Control", "max-age=3600");
      response->addHeader("Connection", "close");
      request->send(response);
      return;

    } else if (fileExists) {
      AsyncWebServerResponse *response =
          request->beginResponse(LittleFS, path, contentType);

      if (response == NULL) {
        DEBUG_PRINTF("!!! ERROR: Failed to serve %s\n", url.c_str());
        request->send(500, "text/plain", "Internal Server Error");
        return;
      }

      response->addHeader("Cache-Control", "max-age=3600");
      response->addHeader("Connection", "close");
      request->send(response);
      return;
    }

    // File not found
    DEBUG_PRINTF("404: %s\n", url.c_str());
    request->send(404, "text/plain", "File Not Found");
  });
}

void WebServerManager::setupAPIEndpoints() {
  DEBUG_PRINTLN("Registering API endpoints...");
  // GET endpoints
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

  server.on("/api/autotune/log", HTTP_GET,
            [this](AsyncWebServerRequest *request) {
              request->send(200, "text/csv", api->getAutotuneLogCsv());
            });

  server.on("/api/presets", HTTP_GET, [this](AsyncWebServerRequest *request) {
    request->send(200, "application/json", api->getPresetsJson());
  });

  // POST endpoints with data body (JSON payload)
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
      {"/api/presets", &APIHandler::handleCreatePreset},
      {"/api/program/start", &APIHandler::handleStartProgram}};

  // Register data endpoints (with JSON body)
  for (const auto &endpoint : dataEndpoints) {
    server.on(
        endpoint.path, HTTP_POST,
        [](AsyncWebServerRequest *request) {}, // Empty handler
        NULL,                                  // No upload handler
        [this, endpoint](AsyncWebServerRequest *request, uint8_t *data,
                         size_t len, size_t index, size_t total) {
          String msg;
          bool success = (api->*(endpoint.handler))(data, len, msg);

          int statusCode = 200;
          if (!success) {
            // Determine appropriate status code based on message
            statusCode = (msg == "Not in manual mode") ? 403 : 400;
          }
          sendJsonResponse(request, statusCode, success, msg);
        });
  }

  // POST endpoints WITHOUT data body (simple actions)
  struct ActionEndpoint {
    const char *path;
    bool (APIHandler::*handler)(String &);
  };

  const ActionEndpoint actionEndpoints[] = {
      {"/api/autotune/start", &APIHandler::handleAutotuneStart},
      {"/api/autotune/abort", &APIHandler::handleAutotuneAbort},
      {"/api/program/stop", &APIHandler::handleStopProgram}};

  // Register action endpoints (no body)
  for (const auto &endpoint : actionEndpoints) {
    server.on(endpoint.path, HTTP_POST,
              [this, endpoint](AsyncWebServerRequest *request) {
                String msg;
                bool success = (api->*(endpoint.handler))(msg);
                sendJsonResponse(request, success ? 200 : 400, success, msg);
              });
  }

  // PUT endpoint for preset (handles ID in URL)
  server.on(
      "/api/presets/*", HTTP_PUT, [](AsyncWebServerRequest *request) {}, NULL,
      [this](AsyncWebServerRequest *request, uint8_t *data, size_t len,
             size_t index, size_t total) {
        String url = request->url();
        int lastSlash = url.lastIndexOf('/');
        String id = url.substring(lastSlash + 1);

        String msg;
        bool success = api->handleUpdatePreset(id, data, len, msg);
        sendJsonResponse(request, success ? 200 : 400, success, msg);
      });

  // DELETE endpoint for preset
  server.on("/api/presets/*", HTTP_DELETE,
            [this](AsyncWebServerRequest *request) {
              String url = request->url();
              int lastSlash = url.lastIndexOf('/');
              String id = url.substring(lastSlash + 1);

              String msg;
              bool success = api->handleDeletePreset(id, msg);
              sendJsonResponse(request, success ? 200 : 400, success, msg);
            });

  // OTA endpoint (special, requires separate handling)
  server.on(
      "/api/ota", HTTP_POST,
      [](AsyncWebServerRequest *request) {
        bool success = !Update.hasError();
        String json =
            success ? "{\"success\":true,\"message\":\"Update "
                      "completato. Riavvio...\"}"
                    : String("{\"success\":false,\"message\":\"Errore OTA: ") +
                          Update.errorString() + "\"}";

        AsyncWebServerResponse *response = request->beginResponse(
            success ? 200 : 500, "application/json", json);
        response->addHeader("Connection", "close");
        response->addHeader("Access-Control-Allow-Origin", "*");

        if (success) {
          request->onDisconnect([]() {
            DEBUG_PRINTLN("Restarting for OTA...");
            delay(100);
            ESP.restart();
          });
        }

        request->send(response);
      },
      [this](AsyncWebServerRequest *request, String filename, size_t index,
             uint8_t *data, size_t len, bool final) {
        static size_t totalSize = 0;

        if (index == 0) {
          DEBUG_PRINTF("Inizio OTA: %s\n", filename.c_str());
          totalSize = 0;
          if (!Update.begin(UPDATE_SIZE_UNKNOWN)) {
            DEBUG_PRINTF("OTA Begin Error: %s\n", Update.errorString());
            Update.printError(Serial);
          }
        }

        if (!Update.hasError()) {
          size_t written = Update.write(data, len);
          if (written != len) {
            Update.printError(Serial);
          } else {
            totalSize += written;
          }
        }

        if (final) {
          DEBUG_PRINTF("OTA: %u bytes totali\n", totalSize);
          if (Update.end(true)) {
            DEBUG_PRINTLN("OTA completato con successo");
          } else {
            DEBUG_PRINTF("OTA End Error: %s\n", Update.errorString());
            Update.printError(Serial);
          }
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

void WebServerManager::setupWebSocket() {
  ws.onEvent([this](AsyncWebSocket *server, AsyncWebSocketClient *client,
                    AwsEventType type, void *arg, uint8_t *data, size_t len) {
    this->onWebSocketEvent(server, client, type, arg, data, len);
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
  if (type == WS_EVT_CONNECT) {
    DEBUG_PRINTF("WebSocket client #%u connected\n", client->id());
  } else if (type == WS_EVT_DISCONNECT) {
    DEBUG_PRINTF("WebSocket client #%u disconnected\n", client->id());
  }
}

void WebServerManager::broadcastUpdate(float temp, float humidity) {
  ws.textAll(api->getStatusJson(network));
}