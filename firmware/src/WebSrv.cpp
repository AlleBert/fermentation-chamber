#include "WebSrv.h"
#include "AuthToken.h"

// The recovery portal. Deliberately served by the firmware rather than from the
// built bundle: it has to work when the device has no network at all and its
// LittleFS copy is stale, which is exactly the case it exists for.
static const char SETUP_PAGE_HTML[] = R"HTML(<!doctype html>
<html lang="it"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Cella - configurazione rete</title>
<style>
 body{font:15px/1.5 system-ui,sans-serif;margin:0;padding:20px;background:#faf7f2;color:#1f2937}
 h1{font-size:19px;margin:0 0 4px} p.s{margin:0 0 18px;color:#6b7280;font-size:13px}
 label{display:block;font-size:12px;margin:12px 0 3px;color:#374151}
 input{width:100%;padding:9px;border:1px solid #d1d5db;border-radius:8px;font-size:15px}
 button{margin-top:18px;width:100%;padding:13px;border:0;border-radius:10px;background:#b08968;color:#fff;font-size:15px}
 #out{margin-top:14px;font-size:13px;white-space:pre-wrap}
</style></head><body>
<h1>Configurazione rete</h1>
<p class="s">La scheda non ha una rete valida. Inserisci WiFi e broker; niente
 di quello che scrivi viene mostrato di nuovo per intero.</p>
<form id="f">
 <label>SSID della rete (2,4 GHz)</label><input name="ssid" required maxlength="32">
 <label>Password WiFi</label><input name="wifiPassword" type="password" maxlength="63">
 <label>Broker MQTT (solo host)</label><input name="broker" maxlength="128">
 <label>Porta</label><input name="port" type="number" value="8883">
 <label>Utente MQTT</label><input name="mqttUser" maxlength="64">
 <label>Password MQTT</label><input name="mqttPassword" type="password" maxlength="128">
 <label>Identificativo scheda</label><input name="deviceId" maxlength="32">
 <label>Token dispositivo (X-Api-Token)</label><input name="token" type="password" required>
 <button>Salva e applica</button>
</form>
<div id="out"></div>
<script>
const $=document.getElementById.bind(document);
async function load(){try{const r=await fetch('/api/config');const j=await r.json();
 $('out').textContent='Attuale: SSID '+(j.ssid||'(vuoto)')+'  broker '+(j.broker||'(vuoto)')+
 '  id '+(j.device_id||'(vuoto)')+'\npassword impostate: WiFi '+(j.wifi_password_set?'si':'no')+
 ', MQTT '+(j.mqtt_password_set?'si':'no');
 if(j.ssid)$('f').ssid.value=j.ssid; if(j.broker)$('f').broker.value=j.broker;
 if(j.mqtt_user)$('f').mqttUser.value=j.mqtt_user; if(j.device_id)$('f').deviceId.value=j.device_id;
 }catch(e){$('out').textContent='lettura fallita: '+e}}
$('f').addEventListener('submit',async ev=>{ev.preventDefault();
 const d=Object.fromEntries(new FormData(ev).entries());
 const token=d.token;delete d.token;d.deviceId||(d.deviceId=undefined);
 $('out').textContent='invio...';
 try{const r=await fetch('/api/config',{method:'POST',headers:{'Content-Type':'application/json','X-Api-Token':token},body:JSON.stringify(d)});
  const j=await r.json();
  $('out').textContent=(r.ok?'OK: ':'ERRORE (HTTP '+r.status+'): ')+(j.message||'')+(r.ok?'\nRiavvia la scheda per applicare il broker.':'');
 }catch(e){$('out').textContent='invio fallito: '+e}});
load();
</script></body></html>)HTML";
#include <LittleFS.h>

WebServerManager::WebServerManager(NetworkLink *network, APIHandler *api)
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

  if (strlen(netconf.apiToken()) == 0) {
    DEBUG_PRINTLN("WARNING: no API token (neither net_cfg nor the build) - every "
                  "write will be rejected (unauthorized). Only a WOKWI_SIM build "
                  "can reach this state.");
  } else {
    DEBUG_PRINTLN("API token protection enabled (write API)");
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
    if (url.startsWith("/api/")) {
      // Unknown API route, or a known one with the wrong method: answer
      // instead of leaving the client waiting. A stale settings page may
      // still post to a route that no longer exists.
      sendJsonResponse(request, 404, false, "Endpoint non trovato");
      return;
    }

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

    // Only serve a gzip body to a client that said it can decode one. The
    // device UI's own fetch, curl and any non-browser client used to receive
    // binary with Content-Encoding: gzip regardless of what it asked for.
    bool acceptsGzip = false;
    if (request->hasHeader("Accept-Encoding")) {
      String enc = request->header("Accept-Encoding");
      acceptsGzip = enc.indexOf("gzip") >= 0;
    }

    String gzPath = path + ".gz";
    bool gzExists = acceptsGzip && LittleFS.exists(gzPath);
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

      // max-age=3600 on index.html keeps a stale app shell in the browser for an
      // hour after a flash. Only content-hashed assets (main-Dbh4xovi.js style)
      // may be cached long; the entry points must not be.
      bool contentHashed = false;
      int slash = path.lastIndexOf('/');
      String leaf = slash >= 0 ? path.substring(slash + 1) : path;
      int dot = leaf.lastIndexOf('.');
      String stem = dot > 0 ? leaf.substring(0, dot) : leaf;
      if (dot > 0 && stem.length() > 9 && stem[stem.length() - 9] == '-')
        contentHashed = true; // name-<hash>.ext

      response->addHeader("Cache-Control",
                          contentHashed ? "public, max-age=31536000, immutable"
                                        : "no-cache");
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

  // Plain read of the (non-secret) network view: reachable without a token so a
  // phone joined to the recovery access point can see what is currently set.
  server.on("/api/config", HTTP_GET, [this](AsyncWebServerRequest *request) {
    request->send(200, "application/json", api->getConfigJson());
  });

  server.on(
      "/setup", HTTP_GET, [this](AsyncWebServerRequest *request) {
        request->send(200, "text/html", String(SETUP_PAGE_HTML));
      });

  server.on("/api/status", HTTP_GET, [this](AsyncWebServerRequest *request) {
    request->send(200, "application/json", api->getStatusJson(network));
  });

  server.on(
      "/api/update/status", HTTP_GET,
      [this](AsyncWebServerRequest *request) {
        request->send(200, "application/json", api->getUpdateStatusJson());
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
      {"/api/config", &APIHandler::handleSaveConfig},
      {"/api/pid/humidity", &APIHandler::handleSetHumidityPID},
      {"/api/presets", &APIHandler::handleCreatePreset},
      {"/api/program/start", &APIHandler::handleStartProgram}};

  // The body callback fires once per TCP chunk. One assembler serves the whole
  // server (all of these handlers run on the single AsyncTCP task), and a second
  // connection starting a body while another is mid-flight is refused rather
  // than silently merged into the wrong request.
  static RequestBody body;
  static int bodyOwner = -1;

  for (const auto &endpoint : dataEndpoints) {
    server.on(
        endpoint.path, HTTP_POST, [](AsyncWebServerRequest *request) {}, NULL,
        [this, endpoint, bodyPtr = &body, owner = &bodyOwner](
            AsyncWebServerRequest *request, uint8_t *data, size_t len,
            size_t index, size_t total) {
          if (!requireWriteAuth(request)) {
            return;
          }
          const int serial = (int)(uintptr_t)request;
          if (index == 0) {
            bodyPtr->reset();
            *owner = serial;
          } else if (*owner != serial) {
            sendJsonResponse(request, 400, false,
                             "Corpo richiesta interrotto da un'altra "
                             "connessione");
            return;
          }

          if (!bodyPtr->append(data, len, index, total,
                               RequestBody::capacity())) {
            if (bodyPtr->rejected()) {
              *owner = -1;
              sendJsonResponse(request, 413, false,
                               "Payload troppo grande o frammenti non in "
                               "ordine");
            }
            return; // incomplete: wait for the rest, answer nothing yet
          }

          String msg;
          bool success =
              (api->*(endpoint.handler))(const_cast<uint8_t *>(bodyPtr->data()),
                                         bodyPtr->length(), msg);
          *owner = -1;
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
      {"/api/safety/reset", &APIHandler::handleResetSafety},
      {"/api/rearm", &APIHandler::handleRearm}};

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
        const long serial = (long)(uintptr_t)request;
        if (index == 0) {
          putBody.reset();
          putOwner = serial;
        } else if (putOwner != serial) {
          sendJsonResponse(request, 400, false,
                           "Corpo richiesta interrotto da un'altra connessione");
          return;
        }
        if (!putBody.append(data, len, index, total, RequestBody::capacity())) {
          if (putBody.rejected()) {
            putOwner = -1;
            sendJsonResponse(request, 413, false,
                             "Payload troppo grande o frammenti non in ordine");
          }
          return;
        }
        String url = request->url();
        String id = url.substring(url.lastIndexOf('/') + 1);
        String msg;
        bool success = api->handleUpdatePreset(
            id, const_cast<uint8_t *>(putBody.data()), putBody.length(), msg);
        putOwner = -1;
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
}

void WebServerManager::sendJsonResponse(AsyncWebServerRequest *request,
                                        int code, bool success,
                                        const String &message) {
  String json = "{\"success\":" + String(success ? "true" : "false") +
                ",\"message\":\"" + message + "\"}";
  request->send(code, "application/json", json);
}

bool WebServerManager::isAuthorized(AsyncWebServerRequest *request) {
  // Fail closed: an empty token can never authorize a write, in ANY build.
  // Compared against netconf.apiToken() - NVS first, compiled build as fallback -
  // so a release built by CI (which cannot know the secret) neither rejects the
  // operator's real token nor accepts its own throwaway one.
  const char *expected = netconf.apiToken();
  if (expected[0] == '\0') {
    return false;
  }
  if (!request->hasHeader("X-Api-Token")) {
    return false;
  }
  const String supplied = request->header("X-Api-Token");
  // Constant-time compare; no early exit, no timing leak on partial match.
  return tokenMatches(supplied.c_str(), expected);
}

bool WebServerManager::requireWriteAuth(AsyncWebServerRequest *request) {
  const uint32_t now = millis();

  // Identify the peer for the per-IP lockout. A null client() cannot be keyed;
  // such a request still has to pass the token check, and it simply does not
  // participate in failure accounting.
  String ipKey;
  AsyncClient *client = request->client();
  if (client != nullptr) {
    ipKey = client->remoteIP().toString();
  }

  if (ipKey.length() > 0 &&
      authLockout.check(ipKey.c_str(), now) == LockoutVerdict::LOCKED) {
    // Refuse before reading the token: a locked client gets no oracle on
    // token validity, and a locked request neither counts nor extends.
    DEBUG_PRINTF("[AUTH] 429 locked out %s %s (ip=%s)\n",
                 request->methodToString(), request->url().c_str(),
                 ipKey.c_str());
    request->send(429, "application/json",
                  "{\"success\":false,\"message\":\"Troppi tentativi; "
                  "riprova piu' tardi\"}");
    return false;
  }

  if (isAuthorized(request)) {
    if (ipKey.length() > 0)
      authLockout.reset(ipKey.c_str()); // success forgets this IP
    return true;
  }

  // Count the failure. If the table is saturated with live counters the
  // attempt cannot be accounted for, so refuse it as locked rather than let a
  // rotating set of addresses defeat the brake.
  if (ipKey.length() > 0 && !authLockout.recordFailure(ipKey.c_str(), now)) {
    DEBUG_PRINTF("[AUTH] 429 lockout table saturated (%s)\n", ipKey.c_str());
    request->send(429, "application/json",
                  "{\"success\":false,\"message\":\"Troppi tentativi; "
                  "riprova piu' tardi\"}");
    return false;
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
    if (type == WS_EVT_CONNECT) {
      forgetWsClient(client->id());
      DEBUG_PRINTF("WS client #%u connected (unauthenticated)\n", client->id());
    } else if (type == WS_EVT_DISCONNECT) {
      forgetWsClient(client->id());
      DEBUG_PRINTF("WS client #%u disconnected\n", client->id());
    } else if (type == WS_EVT_DATA && data && len) {
      AwsFrameInfo *info = (AwsFrameInfo *)arg;
      if (!info->final || info->index != 0 || info->len != len ||
          info->opcode != WS_TEXT)
        return; // fragmented or binary: not an auth message
      StaticJsonDocument<256> doc;
      if (deserializeJson(doc, data, len) != DeserializationError::Ok)
        return;
      const char *kind = doc["type"] | "";
      const char *token = doc["token"] | "";
      if (strcmp(kind, "auth") != 0)
        return;
      if (tokenMatches(token)) {
        markWsAuthenticated(client->id());
        client->text("{\"type\":\"auth\",\"ok\":true}");
        DEBUG_PRINTF("WS client #%u authenticated\n", client->id());
      } else {
        // Never say why: the socket stays open and silent.
        client->text("{\"type\":\"auth\",\"ok\":false}");
        DEBUG_PRINTF("WS client #%u auth rejected\n", client->id());
      }
    }
  });
  server.addHandler(&ws);
}




bool WebServerManager::isWsAuthenticated(uint32_t id) const {
  for (unsigned char i = 0; i < kAuthSlots; i++)
    if (_wsIds[i] == id && _wsAuthed[i])
      return true;
  return false;
}

void WebServerManager::markWsAuthenticated(uint32_t id) {
  int freeSlot = -1;
  for (unsigned char i = 0; i < kAuthSlots; i++) {
    if (_wsIds[i] == id) {
      _wsAuthed[i] = true;
      return;
    }
    if (_wsIds[i] == 0 && freeSlot < 0)
      freeSlot = (int)i;
  }
  if (freeSlot >= 0) {
    _wsIds[freeSlot] = id;
    _wsAuthed[freeSlot] = true;
  }
}

void WebServerManager::forgetWsClient(uint32_t id) {
  for (unsigned char i = 0; i < kAuthSlots; i++)
    if (_wsIds[i] == id) {
      _wsIds[i] = 0;
      _wsAuthed[i] = false;
    }
}

void WebServerManager::sendToAuthenticated(const String &frame) {
  // ws.textAll() would stream live chamber telemetry to any host on the LAN that
  // opened a socket.
  for (unsigned char i = 0; i < kAuthSlots; i++) {
    if (!_wsAuthed[i] || _wsIds[i] == 0)
      continue;
    AsyncWebSocketClient *c = ws.client(_wsIds[i]);
    if (c && c->status() == WS_CONNECTED)
      c->text(frame);
  }
}

void WebServerManager::update(float temp, float humidity) {
  ws.cleanupClients(WS_MAX_CLIENTS);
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
  sendToAuthenticated(frame);
}
// Measured, then removed: stopping the UI server before the update fetch freed
// 124 bytes of heap and 0 bytes of contiguous block (59380 -> 59380), because
// AsyncTCP's pools are not what the TLS handshake is competing with. The
// function is gone rather than kept as a plausible-looking no-op.
