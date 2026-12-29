#include "NetworkLink.h"
#include <esp_wifi.h>
#include <ESPmDNS.h>

NetworkLink::NetworkLink() : lastReconnectAttempt(0) {}

bool NetworkLink::begin() {
  DEBUG_PRINTLN("Initializing Network Manager...");
  // Deliberately no network update listener: until a signed update path
  // exists, firmware can only be flashed over USB.
  DEBUG_PRINTLN("Update path: usb-only (no LAN ota)");
  return connect();
}

bool NetworkLink::connect() {
  if (netconf.ssid()[0] == '\0') {
    DEBUG_PRINTLN("WiFi is not configured.");
    return false;
  }

  DEBUG_PRINTLN("Connecting to WiFi...");
  DEBUG_PRINT("SSID: ");
  DEBUG_PRINTLN(netconf.ssid());

  WiFi.mode(WIFI_STA);
  WiFi.setHostname(WIFI_HOSTNAME);
  // Support for hidden networks: connect=true forces connection even if SSID is
  // not broadcast
  WiFi.begin(netconf.ssid(), netconf.wifiPassword(), 0, NULL, true);

  unsigned long startTime = millis();
  while (WiFi.status() != WL_CONNECTED) {
    if (millis() - startTime > WIFI_TIMEOUT_MS) {
      DEBUG_PRINTLN("\nWiFi connection timeout!");
      return false;
    }
    delay(500);
    DEBUG_PRINT(".");
  }

  // The power-save mode arduino-esp32 leaves enabled by default (WIFI_PS_MIN_MODEM)
  // sleeps the station between DTIM beacons. On this network (TIM-09640480) that
  // costs the association ~20 s after every boot: BEACON_TIMEOUT fired at 12-22 s
  // into each update attempt, killing even a 485-byte manifest fetch, while short
  // idle MQTT keepalives looked healthy. Turning it off is the documented remedy
  // for missed beacons behind domestic routers, and it costs a few mA on a device
  // that is permanently mains-powered.
  WiFi.setSleep(false);

  DEBUG_PRINTLN("\nWiFi connected!");
  DEBUG_PRINT("IP Address: ");
  DEBUG_PRINTLN(WiFi.localIP());

  onConnected();
  _wasConnected = true;
  return true;
}

void NetworkLink::onConnected() {
  // NTP and mDNS were started once, inside the initial connect. After the AP
  // comes back up the interface has a new (or re-asserted) address and the
  // responder is gone, so fermentation-chamber.local stops resolving and the
  // clock falls back to 1970 - and the only way to get either back was a
  // reboot.
  DEBUG_PRINTLN("Initializing NTP...");
  // Multiple servers: the ESP32 SNTP client resolves the name once at init, and
  // a DNS-less attempt at boot (this runs seconds after the association) can
  // leave it starved forever. Backup servers, plus the re-arm in update(), make
  // the clock self-healing instead of "manifest fetch failed" forever.
  configTime(0, 0, NTP_SERVER, "time.google.com", "time.windows.com");
  setenv("TZ", TZ_INFO, 1);
  tzset();

  MDNS.end();
  if (!MDNS.begin(WIFI_HOSTNAME)) {
    DEBUG_PRINTLN("Error setting up MDNS responder!");
  } else {
    DEBUG_PRINTLN("mDNS responder started: fermentation-chamber.local");
    MDNS.addService("http", "tcp", 80);
  }
}

void NetworkLink::update() {
  const bool up = (WiFi.status() == WL_CONNECTED);

  // Clock watchdog: everything time-based (update lease, manifest expiry, log
  // stamps) assumes a synced clock, and on this ISP a failed first SNTP
  // exchange never retried on its own. While the clock is still pre-2020,
  // re-arm the client once a minute - configTime/sntp_init re-resolves the
  // servers, which is exactly what a boot-time DNS miss needs.
  {
    static uint32_t lastArmed = 0;
    const uint32_t now = (uint32_t)time(nullptr);
    if (up && now < 1577836800u /* 2020-01-01 */ &&
        (uint32_t)(millis() - lastArmed) > 60000) {
      lastArmed = millis();
      DEBUG_PRINTF("[NET] clock not synced (epoch=%lu), re-arming SNTP\n",
                   (unsigned long)now);
      configTime(0, 0, NTP_SERVER, "time.google.com", "time.windows.com");
  }
  }

  if (up) {
    if (_apActive) {
      // The stored network came back: drop the recovery AP so the portal is not
      // sitting open next to the production network.
      stopAccessPoint();
      DEBUG_PRINTLN("[NET] rete recuperata, access point di recupero spento");
    }
    _offlineSince = 0;
  } else if (_offlineSince == 0) {
    _offlineSince = millis();
  }

  // Edge-triggered service (re)start.
  if (up && !_wasConnected)
    onConnected();
  _wasConnected = up;

  // Nothing to join, or join has been failing long enough that nobody is going
  // to come press a button: open the portal.
  if (!up && !netconf.hasWifi()) {
    startAccessPoint();
  } else if (!up && _offlineSince != 0 &&
             (uint32_t)(millis() - _offlineSince) > SETUP_AP_AFTER_MS) {
    startAccessPoint();
  }

  // Simple reconnection logic if needed
  if (netconf.ssid()[0] != '\0' && WiFi.status() != WL_CONNECTED) {
    unsigned long now = millis();
    if (now - lastReconnectAttempt > 30000) { // Try to reconnect every 30s
      DEBUG_PRINTLN("WiFi lost! Attempting reconnection...");
      lastReconnectAttempt = now;
      WiFi.reconnect();
    }
  }
}

bool NetworkLink::startAccessPoint() {
  if (_apActive)
    return true;
  // The recovery AP's passphrase IS the admin token, so this is the moment where
  // a binary-baked secret would bite: a CI-built release carrying a throwaway
  // token would change the passphrase of a device nobody can reach any other way.
  // netconf.apiToken() prefers the value stored in NVS, which survives an update.
  const char *apPass = netconf.apiToken();
  if (apPass[0] == '\0') {
    // No token means no passphrase, and an open AP in the same room as a 230 V
    // load is not acceptable: refuse instead.
    DEBUG_PRINTLN("[NET] setup AP refused: nessun API token (NVS ne' build)");
    return false;
  }

  const char *id = netconf.deviceId();
  const char *tail = strlen(id) > 4 ? id + strlen(id) - 4 : id;
  char ssid[33];
  snprintf(ssid, sizeof(ssid), "CHAMBER-SETUP-%s", tail);

  WiFi.mode(WIFI_AP_STA);
  if (!WiFi.softAP(ssid, apPass)) {
    DEBUG_PRINTLN("[NET] softAP fallita");
    WiFi.mode(WIFI_STA);
    return false;
  }
  WiFi.softAPsetHostname(WIFI_HOSTNAME);
  _apActive = true;
  DEBUG_PRINTF("[NET] access point attivo: %s  ->  apri http://%s su /setup\n",
               ssid, accessPointIp().c_str());
  return true;
}

void NetworkLink::stopAccessPoint() {
  if (!_apActive)
    return;
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  _apActive = false;
}

String NetworkLink::accessPointIp() const {
  IPAddress ip = WiFi.softAPIP();
  return ip.toString();
}

bool NetworkLink::isConnected() { return WiFi.status() == WL_CONNECTED; }

int NetworkLink::getRSSI() {
  return WiFi.status() == WL_CONNECTED ? WiFi.RSSI() : 0;
}

String NetworkLink::getIPAddress() {
  if (isConnected()) {
    return WiFi.localIP().toString();
  }
  return "0.0.0.0";
}
