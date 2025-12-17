// Web Server Implementation
// Complete REST API and WebSocket server for ESP32

#include "WebServer.h"

WebServerManager::WebServerManager(HardwareManager *hw, ControlLogic *ctrl,
                                   SafetyManager *safety)
    : hardware(hw), control(ctrl), safety(safety), server(nullptr), ws(nullptr),
      lastWSBroadcast(0) {}

bool WebServerManager::begin() {
  DEBUG_PRINTLN("Initializing Web Server...");

  // Initialize filesystem
  if (!setupFileSystem()) {
    DEBUG_PRINTLN(
        "ERROR: Filesystem initialization failed. Web server cannot start.");
    return false;
  }

  // Connect to WiFi
  if (!connectWiFi()) {
    DEBUG_PRINTLN("ERROR: WiFi connection failed");
    return false;
  }

  // Create server and WebSocket
  // Create server and WebSocket
  server = new AsyncWebServer(WEB_SERVER_PORT);
  ws = new AsyncWebSocket("/ws");

  if (!server || !ws) {
    DEBUG_PRINTLN("ERROR: Failed to allocate WebServer or WebSocket objects");
    return false;
  }

  // Setup WebSocket
  setupWebSocket();

  // Setup REST API routes
  setupRoutes();

  // Start server
  server->begin();

  DEBUG_PRINTLN("Web server started successfully");
  DEBUG_PRINTLN("Access at: http://" + getIPAddress());

  return true;
}

bool WebServerManager::connectWiFi() {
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

  return true;
}

String WebServerManager::getIPAddress() { return WiFi.localIP().toString(); }

bool WebServerManager::setupFileSystem() {
  if (!LittleFS.begin(true)) {
    DEBUG_PRINTLN("LittleFS mount failed");
    return false;
  }

  DEBUG_PRINTLN("LittleFS mounted successfully");

  // Debug: List files
  File root = LittleFS.open("/");
  File file = root.openNextFile();
  while (file) {
    DEBUG_PRINT("FILE: ");
    DEBUG_PRINT(file.name());
    DEBUG_PRINT(" - SIZE: ");
    DEBUG_PRINTLN(file.size());
    file = root.openNextFile();
  }

  return true;
}

void WebServerManager::setupWebSocket() {
  if (!ws || !server)
    return;

  // WebSocket event handler (using lambda to capture 'this')
  ws->onEvent([this](AsyncWebSocket *server, AsyncWebSocketClient *client,
                     AwsEventType type, void *arg, uint8_t *data, size_t len) {
    this->onWebSocketEvent(server, client, type, arg, data, len);
  });

  server->addHandler(ws);
  DEBUG_PRINTLN("WebSocket configured at /ws");
}

// Helper to determine content type
String getContentType(String filename) {
  if (filename.endsWith(".html"))
    return "text/html";
  else if (filename.endsWith(".css"))
    return "text/css";
  else if (filename.endsWith(".js"))
    return "application/javascript";
  else if (filename.endsWith(".ico"))
    return "image/x-icon";
  else if (filename.endsWith(".svg"))
    return "image/svg+xml";
  else if (filename.endsWith(".json"))
    return "application/json";
  else if (filename.endsWith(".png"))
    return "image/png";
  else if (filename.endsWith(".jpg"))
    return "image/jpeg";
  return "text/plain";
}

void WebServerManager::setupRoutes() {
  if (!server)
    return;

  // ======================
  // REST API
  // ======================

  server->on("/api/status", HTTP_GET, [this](AsyncWebServerRequest *request) {
    handleGetStatus(request);
  });

  server->on(
      "/api/setpoints", HTTP_POST, [](AsyncWebServerRequest *) {}, NULL,
      [this](AsyncWebServerRequest *request, uint8_t *data, size_t len, size_t,
             size_t) { handleSetSetpoints(request, data, len); });

  server->on(
      "/api/heater", HTTP_POST, [](AsyncWebServerRequest *) {}, NULL,
      [this](AsyncWebServerRequest *request, uint8_t *data, size_t len, size_t,
             size_t) { handleSetHeater(request, data, len); });

  server->on(
      "/api/humidifier", HTTP_POST, [](AsyncWebServerRequest *) {}, NULL,
      [this](AsyncWebServerRequest *request, uint8_t *data, size_t len, size_t,
             size_t) { handleSetHumidifier(request, data, len); });

  server->on(
      "/api/mode", HTTP_POST, [](AsyncWebServerRequest *) {}, NULL,
      [this](AsyncWebServerRequest *request, uint8_t *data, size_t len, size_t,
             size_t) { handleSetMode(request, data, len); });

  server->on(
      "/api/pid", HTTP_POST, [](AsyncWebServerRequest *) {}, NULL,
      [this](AsyncWebServerRequest *request, uint8_t *data, size_t len, size_t,
             size_t) { handleSetPID(request, data, len); });

  // ======================
  // STATIC FILES (MANUAL)
  // ======================

  // NOTE: Removed serveStatic entirely to prevent library crashes.
  // All static file serving is now handled by onNotFound below.

  // Explicitly serve root
  server->on("/", HTTP_GET, [](AsyncWebServerRequest *request) {
    request->send(LittleFS, "/index.html", "text/html");
  });

  // ======================
  // SPA FALLBACK & 404 & STATIC
  // ======================

  server->onNotFound([](AsyncWebServerRequest *request) {
    // Safety check
    if (!request)
      return;

    String path = request->url();

    if (request->method() == HTTP_GET) {
      // 1. API/WS check -> 404
      if (path.startsWith("/api") || path.startsWith("/ws")) {
        request->send(404, "text/plain", "Not found");
        return;
      }

      // 2. Try to serve file from LittleFS (handling /assets, images, etc.)
      // We check exact path first
      if (LittleFS.exists(path)) {
        String contentType = getContentType(path);
        request->send(LittleFS, path, contentType);
        return;
      }

      // 3. Try .gz version
      if (LittleFS.exists(path + ".gz")) {
        String contentType = getContentType(path);
        request->send(LittleFS, path + ".gz", contentType);
        return;
      }

      // 4. SPA Fallback: Serve index.html for unknown paths (client-side
      // routing) Only if it looks like a page request (no extension or .html)
      if (path.indexOf('.') == -1 || path.endsWith(".html")) {
        request->send(LittleFS, "/index.html", "text/html");
        return;
      }
    }

    request->send(404, "text/plain", "Not found");
  });

  DEBUG_PRINTLN("Routes configured: PURE MANUAL MODE (No serveStatic)");
}

void WebServerManager::handleGetStatus(AsyncWebServerRequest *request) {
  // Create JSON response
  StaticJsonDocument<512> doc;

  // Get current readings (from last update)
  float temp, humidity;
  hardware->readSensor(temp, humidity);

  doc["temperature"] = round(temp * 10) / 10.0;
  doc["humidity"] = round(humidity * 10) / 10.0;

  JsonObject setpoints = doc.createNestedObject("setpoints");
  setpoints["temperature"] = control->getTemperatureSetpoint();
  setpoints["humidity"] = control->getHumiditySetpoint();

  doc["heater"] = hardware->getHeaterState();
  doc["humidifier"] = hardware->getHumidifierState();
  doc["fan"] = hardware->getFanState();
  doc["mode"] = getModeString(control->getMode());
  doc["uptime"] = millis() / 1000;

  // System Info
  doc["ip"] = getIPAddress();
  doc["version"] = FIRMWARE_VERSION;
  doc["sensor"] = "SHT40"; // Hardcoded for now as per plan

  // Add safety limits
  JsonObject limits = doc.createNestedObject("limits");
  limits["tempMax"] = TEMP_SAFETY_MAX;
  limits["tempMin"] = TEMP_SAFETY_MIN;
  limits["heaterTimeout"] = MAX_HEATER_ON_TIME / 60000; // ms to minutes

  // Add errors if any
  JsonArray errors = doc.createNestedArray("errors");
  if (safety->isEmergencyShutdown()) {
    errors.add("EMERGENCY SHUTDOWN: " + safety->getLastError());
  }
  if (!hardware->isSensorHealthy()) {
    errors.add("Sensor malfunction");
  }

  String response;
  serializeJson(doc, response);

  request->send(200, "application/json", response);
}

void WebServerManager::handleSetSetpoints(AsyncWebServerRequest *request,
                                          uint8_t *data, size_t len) {
  StaticJsonDocument<200> doc;
  DeserializationError error = deserializeJson(doc, data, len);

  if (error) {
    sendJsonResponse(request, 400, false, "Invalid JSON");
    return;
  }

  if (!doc.containsKey("temperature") || !doc.containsKey("humidity")) {
    sendJsonResponse(request, 400, false, "Missing temperature or humidity");
    return;
  }

  float temp = doc["temperature"];
  float humidity = doc["humidity"];

  // Validate ranges
  if (temp < TEMP_MIN || temp > TEMP_MAX) {
    sendJsonResponse(request, 400, false, "Temperature out of range");
    return;
  }

  if (humidity < HUMIDITY_MIN || humidity > HUMIDITY_MAX) {
    sendJsonResponse(request, 400, false, "Humidity out of range");
    return;
  }

  // Update setpoints
  control->setTemperatureSetpoint(temp);
  control->setHumiditySetpoint(humidity);

  sendJsonResponse(request, 200, true, "Setpoints updated");
}

void WebServerManager::handleSetHeater(AsyncWebServerRequest *request,
                                       uint8_t *data, size_t len) {
  StaticJsonDocument<100> doc;
  DeserializationError error = deserializeJson(doc, data, len);

  if (error || !doc.containsKey("state")) {
    sendJsonResponse(request, 400, false, "Invalid request");
    return;
  }

  bool state = doc["state"];

  if (control->setManualHeater(state)) {
    sendJsonResponse(request, 200, true, state ? "Heater ON" : "Heater OFF");
  } else {
    sendJsonResponse(request, 403, false, "Not in manual mode");
  }
}

void WebServerManager::handleSetHumidifier(AsyncWebServerRequest *request,
                                           uint8_t *data, size_t len) {
  StaticJsonDocument<100> doc;
  DeserializationError error = deserializeJson(doc, data, len);

  if (error || !doc.containsKey("state")) {
    sendJsonResponse(request, 400, false, "Invalid request");
    return;
  }

  bool state = doc["state"];

  if (control->setManualHumidifier(state)) {
    sendJsonResponse(request, 200, true,
                     state ? "Humidifier ON" : "Humidifier OFF");
  } else {
    sendJsonResponse(request, 403, false, "Not in manual mode");
  }
}

void WebServerManager::handleSetMode(AsyncWebServerRequest *request,
                                     uint8_t *data, size_t len) {
  StaticJsonDocument<100> doc;
  DeserializationError error = deserializeJson(doc, data, len);

  if (error || !doc.containsKey("mode")) {
    sendJsonResponse(request, 400, false, "Invalid request");
    return;
  }

  String modeStr = doc["mode"].as<String>();

  if (modeStr == "auto") {
    control->setMode(MODE_AUTO);
    sendJsonResponse(request, 200, true, "Switched to AUTO mode");
  } else if (modeStr == "manual") {
    control->setMode(MODE_MANUAL);
    sendJsonResponse(request, 200, true, "Switched to MANUAL mode");
  } else {
    sendJsonResponse(request, 400, false, "Invalid mode");
  }
}

void WebServerManager::handleSetPID(AsyncWebServerRequest *request,
                                    uint8_t *data, size_t len) {
  StaticJsonDocument<200> doc;
  DeserializationError error = deserializeJson(doc, data, len);

  if (error) {
    sendJsonResponse(request, 400, false, "Invalid JSON");
    return;
  }

  if (!doc.containsKey("kp") || !doc.containsKey("ki") ||
      !doc.containsKey("kd")) {
    sendJsonResponse(request, 400, false, "Missing PID parameters");
    return;
  }

  float kp = doc["kp"];
  float ki = doc["ki"];
  float kd = doc["kd"];

  control->setPIDParameters(kp, ki, kd);
  sendJsonResponse(request, 200, true, "PID parameters updated");
}

void WebServerManager::onWebSocketEvent(AsyncWebSocket *server,
                                        AsyncWebSocketClient *client,
                                        AwsEventType type, void *arg,
                                        uint8_t *data, size_t len) {
  if (type == WS_EVT_CONNECT) {
    DEBUG_PRINTF("WebSocket client #%u connected\n", client->id());
  } else if (type == WS_EVT_DISCONNECT) {
    DEBUG_PRINTF("WebSocket client #%u disconnected\n", client->id());
  } else if (type == WS_EVT_DATA) {
    // Handle incoming WebSocket data (e.g., ping messages)
    AwsFrameInfo *info = (AwsFrameInfo *)arg;
    if (info->final && info->index == 0 && info->len == len) {
      if (info->opcode == WS_TEXT) {
        if (info->opcode == WS_TEXT) {
          String message;
          message.reserve(len);
          for (size_t i = 0; i < len; i++) {
            message += (char)data[i];
          }

          DEBUG_PRINTF("WebSocket message: %s\n", message.c_str());

          if (message == "{\"type\":\"ping\"}") {
            client->text("{\"type\":\"pong\"}");
          }
        }
      }
    }
  }
}

void WebServerManager::broadcastUpdate(float temp, float humidity) {
  if (ws->count() == 0) {
    return; // No clients connected
  }

  StaticJsonDocument<256> doc;
  doc["type"] = "update";

  JsonObject data = doc.createNestedObject("data");
  data["temperature"] = round(temp * 10) / 10.0;
  data["humidity"] = round(humidity * 10) / 10.0;
  data["heater"] = hardware->getHeaterState();
  data["humidifier"] = hardware->getHumidifierState();
  data["fan"] = hardware->getFanState();
  data["timestamp"] = millis() / 1000;

  String message;
  serializeJson(doc, message);

  ws->textAll(message);
}

void WebServerManager::update(float temp, float humidity) {
  // Clean up WebSocket clients
  ws->cleanupClients();

  // Broadcast updates at regular intervals
  if (millis() - lastWSBroadcast > WS_BROADCAST_INTERVAL) {
    broadcastUpdate(temp, humidity);
    lastWSBroadcast = millis();
  }
}

void WebServerManager::sendJsonResponse(AsyncWebServerRequest *request,
                                        int code, bool success,
                                        const String &message) {
  StaticJsonDocument<200> doc;
  doc["success"] = success;
  doc["message"] = message;

  String response;
  serializeJson(doc, response);

  request->send(code, "application/json", response);
}

String WebServerManager::getModeString(ControlMode mode) {
  return (mode == MODE_AUTO) ? "auto" : "manual";
}
