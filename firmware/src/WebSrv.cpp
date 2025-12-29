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
    DEBUG_PRINTLN("ERROR: WiFi connection failed");
    return false;
  }

  // Setup WebSocket
  setupWebSocket();

  // Setup REST API routes
  setupRoutes();

  // Start server
  server.begin();

  DEBUG_PRINTLN("Web server started successfully");
  DEBUG_PRINTLN("Access at: http://" + network->getIPAddress());

  return true;
}

void WebServerManager::setupRoutes() {
  // Serve static files from LittleFS
  server.on("/", HTTP_GET, [](AsyncWebServerRequest *request) {
    if (LittleFS.exists("/index.html")) {
      request->send(LittleFS, "/index.html", "text/html");
    } else {
      request->send(404, "text/plain", "index.html not found");
    }
  });

  server.serveStatic("/", LittleFS, "/").setDefaultFile("index.html");

  // API: Get Status
  server.on("/api/status", HTTP_GET, [this](AsyncWebServerRequest *request) {
    String json = api->getStatusJson(network);
    request->send(200, "application/json", json);
  });

  // API: OTA Firmware Update
  server.on(
      "/api/ota", HTTP_POST,
      [](AsyncWebServerRequest *request) {
        bool success = !Update.hasError();
        AsyncWebServerResponse *response = request->beginResponse(
            success ? 200 : 500, "application/json",
            success ? "{\"success\":true,\"message\":\"Update completato. "
                      "Riavvio...\"}"
                    : "{\"success\":false,\"message\":\"Errore durante "
                      "l'aggiornamento\"}");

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
        if (index == 0) {
          DEBUG_PRINTF("Inizio OTA: %s\n", filename.c_str());
          if (!Update.begin(UPDATE_SIZE_UNKNOWN)) {
            Update.printError(Serial);
          }
        }

        if (!Update.hasError()) {
          if (Update.write(data, len) != len) {
            Update.printError(Serial);
          }
        }

        if (final) {
          if (Update.end(true)) {
            DEBUG_PRINTF("OTA Success: %u bytes\n", index + len);
          } else {
            Update.printError(Serial);
          }
        }
      });

  // API: Set Setpoints
  server.on(
      "/api/setpoints", HTTP_POST, [](AsyncWebServerRequest *request) {}, NULL,
      [this](AsyncWebServerRequest *request, uint8_t *data, size_t len,
             size_t index, size_t total) {
        String msg;
        if (api->handleSetSetpoints(data, len, msg)) {
          request->send(200, "application/json",
                        "{\"success\":true,\"message\":\"" + msg + "\"}");
        } else {
          request->send(400, "application/json",
                        "{\"success\":false,\"message\":\"" + msg + "\"}");
        }
      });

  // API: Set Heater Manual
  server.on(
      "/api/heater", HTTP_POST, [](AsyncWebServerRequest *request) {}, NULL,
      [this](AsyncWebServerRequest *request, uint8_t *data, size_t len,
             size_t index, size_t total) {
        String msg;
        if (api->handleSetHeater(data, len, msg)) {
          request->send(200, "application/json",
                        "{\"success\":true,\"message\":\"" + msg + "\"}");
        } else {
          int code = (msg == "Not in manual mode") ? 403 : 400;
          request->send(code, "application/json",
                        "{\"success\":false,\"message\":\"" + msg + "\"}");
        }
      });

  // API: Set Humidifier Manual
  server.on(
      "/api/humidifier", HTTP_POST, [](AsyncWebServerRequest *request) {}, NULL,
      [this](AsyncWebServerRequest *request, uint8_t *data, size_t len,
             size_t index, size_t total) {
        String msg;
        if (api->handleSetHumidifier(data, len, msg)) {
          request->send(200, "application/json",
                        "{\"success\":true,\"message\":\"" + msg + "\"}");
        } else {
          int code = (msg == "Not in manual mode") ? 403 : 400;
          request->send(code, "application/json",
                        "{\"success\":false,\"message\":\"" + msg + "\"}");
        }
      });

  // API: Set Mode
  server.on(
      "/api/mode", HTTP_POST, [](AsyncWebServerRequest *request) {}, NULL,
      [this](AsyncWebServerRequest *request, uint8_t *data, size_t len,
             size_t index, size_t total) {
        String msg;
        if (api->handleSetMode(data, len, msg)) {
          request->send(200, "application/json",
                        "{\"success\":true,\"message\":\"" + msg + "\"}");
        } else {
          request->send(400, "application/json",
                        "{\"success\":false,\"message\":\"" + msg + "\"}");
        }
      });

  // API: Set PID Parameters
  server.on(
      "/api/pid", HTTP_POST, [](AsyncWebServerRequest *request) {}, NULL,
      [this](AsyncWebServerRequest *request, uint8_t *data, size_t len,
             size_t index, size_t total) {
        String msg;
        if (api->handleSetPID(data, len, msg)) {
          request->send(200, "application/json",
                        "{\"success\":true,\"message\":\"" + msg + "\"}");
        } else {
          request->send(400, "application/json",
                        "{\"success\":false,\"message\":\"" + msg + "\"}");
        }
      });

  // ============================================
  // PID Autotune API Endpoints
  // ============================================

  // API: Get Autotune Status
  server.on("/api/autotune/status", HTTP_GET,
            [this](AsyncWebServerRequest *request) {
              String json = api->getAutotuneStatusJson();
              request->send(200, "application/json", json);
            });

  // API: Start Autotune
  server.on(
      "/api/autotune/start", HTTP_POST, [this](AsyncWebServerRequest *request) {
        String msg;
        if (api->handleAutotuneStart(msg)) {
          request->send(200, "application/json",
                        "{\"success\":true,\"message\":\"" + msg + "\"}");
        } else {
          request->send(400, "application/json",
                        "{\"success\":false,\"message\":\"" + msg + "\"}");
        }
      });

  // API: Abort Autotune
  server.on(
      "/api/autotune/abort", HTTP_POST, [this](AsyncWebServerRequest *request) {
        String msg;
        if (api->handleAutotuneAbort(msg)) {
          request->send(200, "application/json",
                        "{\"success\":true,\"message\":\"" + msg + "\"}");
        } else {
          request->send(400, "application/json",
                        "{\"success\":false,\"message\":\"" + msg + "\"}");
        }
      });

  // API: Get Autotune Results
  server.on("/api/autotune/results", HTTP_GET,
            [this](AsyncWebServerRequest *request) {
              String json = api->getAutotuneResultsJson();
              request->send(200, "application/json", json);
            });

  // API: Download Autotune Log (CSV)
  server.on("/api/autotune/log", HTTP_GET,
            [this](AsyncWebServerRequest *request) {
              String csv = api->getAutotuneLogCsv();
              request->send(200, "text/csv", csv);
            });

  // ============================================
  // Preset Management API Endpoints
  // ============================================

  // API: Get All Presets
  server.on("/api/presets", HTTP_GET, [this](AsyncWebServerRequest *request) {
    String json = api->getPresetsJson();
    request->send(200, "application/json", json);
  });

  // API: Create Preset
  server.on(
      "/api/presets", HTTP_POST, [](AsyncWebServerRequest *request) {}, NULL,
      [this](AsyncWebServerRequest *request, uint8_t *data, size_t len,
             size_t index, size_t total) {
        String msg;
        if (api->handleCreatePreset(data, len, msg)) {
          request->send(200, "application/json",
                        "{\"success\":true,\"message\":\"" + msg + "\"}");
        } else {
          request->send(400, "application/json",
                        "{\"success\":false,\"message\":\"" + msg + "\"}");
        }
      });

  // API: Update Preset
  server.on(
      "/api/presets/*", HTTP_PUT, [](AsyncWebServerRequest *request) {}, NULL,
      [this](AsyncWebServerRequest *request, uint8_t *data, size_t len,
             size_t index, size_t total) {
        String url = request->url();
        int lastSlash = url.lastIndexOf('/');
        String id = url.substring(lastSlash + 1);

        String msg;
        if (api->handleUpdatePreset(id, data, len, msg)) {
          request->send(200, "application/json",
                        "{\"success\":true,\"message\":\"" + msg + "\"}");
        } else {
          request->send(400, "application/json",
                        "{\"success\":false,\"message\":\"" + msg + "\"}");
        }
      });

  // API: Delete Preset
  server.on(
      "/api/presets/*", HTTP_DELETE, [this](AsyncWebServerRequest *request) {
        String url = request->url();
        int lastSlash = url.lastIndexOf('/');
        String id = url.substring(lastSlash + 1);

        String msg;
        if (api->handleDeletePreset(id, msg)) {
          request->send(200, "application/json",
                        "{\"success\":true,\"message\":\"" + msg + "\"}");
        } else {
          request->send(400, "application/json",
                        "{\"success\":false,\"message\":\"" + msg + "\"}");
        }
      });

  server.onNotFound([](AsyncWebServerRequest *request) {
    if (request->method() == HTTP_OPTIONS) {
      request->send(200);
    } else {
      request->send(404, "text/plain", "Not found");
    }
  });
}

void WebServerManager::setupWebSocket() {
  ws.onEvent([this](AsyncWebSocket *server, AsyncWebSocketClient *client,
                    AwsEventType type, void *arg, uint8_t *data, size_t len) {
    this->onWebSocketEvent(server, client, type, arg, data, len);
  });
  server.addHandler(&ws);
}

bool WebServerManager::setupFileSystem() {
  // LittleFS initialization is now handled in main.cpp for the entire system
  return true;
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
  String json = api->getStatusJson(network);
  ws.textAll(json);
}
