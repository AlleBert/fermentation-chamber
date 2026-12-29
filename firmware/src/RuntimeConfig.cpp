#include "RuntimeConfig.h"

#include "Config.h"
#include <Preferences.h>
#include <cstring>
#include <rom/crc.h>

RuntimeConfig netconf;

namespace {
const char *const NS = "net_cfg";

void copyBounded(char *dst, size_t cap, const char *src) {
  if (!src) {
    dst[0] = '\0';
    return;
  }
  strncpy(dst, src, cap - 1);
  dst[cap - 1] = '\0';
}

bool hasChars(const char *s) { return s && s[0] != '\0'; }

uint32_t legacyChecksumOf(const NetConfig &c) {
  uint32_t crc = crc32_le(0, (const uint8_t *)c.ssid, sizeof(c.ssid));
  crc = crc32_le(crc, (const uint8_t *)c.wifiPassword, sizeof(c.wifiPassword));
  crc = crc32_le(crc, (const uint8_t *)c.broker, sizeof(c.broker));
  crc = crc32_le(crc, (const uint8_t *)&c.port, sizeof(c.port));
  crc = crc32_le(crc, (const uint8_t *)c.mqttUser, sizeof(c.mqttUser));
  crc = crc32_le(crc, (const uint8_t *)c.mqttPassword, sizeof(c.mqttPassword));
  return crc32_le(crc, (const uint8_t *)c.deviceId, sizeof(c.deviceId));
}
} // namespace

// Public: the host stub has to be able to write a block in the old format, or the
// migration test would be asserting nothing.
uint32_t RuntimeConfig::legacyChecksumOf(const NetConfig &c) {
  // :: is load-bearing. Unqualified, this name finds the member function itself and
  // recurses until the stack dies - which surfaced as a segfault inside an
  // unrelated autotune test, because the crash lands wherever the stack happens to
  // run out.
  return ::legacyChecksumOf(c);
}

uint32_t RuntimeConfig::checksumOf(const NetConfig &c) {
  uint32_t crc = legacyChecksumOf(c);
  return crc32_le(crc, (const uint8_t *)c.apiToken, sizeof(c.apiToken));
}

// ------------------------------------------------------------------ validation
// These rules exist so a typo cannot produce a device that silently never
// connects: the checks are the ones the radio and the MQTT client would fail on
// anyway, just with a readable message instead of silence.

bool RuntimeConfig::validSsid(const char *s) {
  if (!hasChars(s))
    return true; // empty means "forget the network"
  size_t n = strlen(s);
  if (n > 32)
    return false;
  for (size_t i = 0; i < n; i++) {
    const unsigned char c = (unsigned char)s[i];
    if (c < 32 || c > 126)
      return false; // no control characters, no UTF-8 in an SSID typed here
    // Quotes and backslashes are refused even though 802.11 would allow them.
    // The device that could not join anything was looking for a network named
    // `"DOMOTICA" // Change this`: a copied .env line, quotes and all. A real
    // SSID with a quote in it is rare; a silently unjoinable chamber is not.
    if (c == '"' || c == '\\')
      return false;
  }
  return true;
}

bool RuntimeConfig::validWifiPassword(const char *s) {
  if (!hasChars(s))
    return true; // an open network is allowed
  size_t n = strlen(s);
  if (n < 8 || n > 63)
    return false; // the WPA2-Personal window
  for (size_t i = 0; i < n; i++) {
    const unsigned char c = (unsigned char)s[i];
    if (c < 32 || c > 126 || c == '"' || c == '\\')
      return false; // same rule as the SSID: this field arrives pasted, often quoted
  }
  return true;
}

bool RuntimeConfig::validBroker(const char *s) {
  if (!hasChars(s))
    return true;
  // Bare hostname: a scheme, a port or a path here is the single most common
  // mistake and produces a connection failure with no useful error.
  if (strstr(s, "://") || strchr(s, '/') || strchr(s, ':') || strchr(s, ' '))
    return false;
  return strlen(s) <= 128;
}

bool RuntimeConfig::validApiToken(const char *s) {
  if (!hasChars(s))
    return true; // empty means "keep the compiled default"
  size_t n = strlen(s);
  if (n < 32 || n > 64)
    return false;
  for (size_t i = 0; i < n; i++) {
    const unsigned char ch = (unsigned char)s[i];
    // Spaces are excluded outright: this value is also a WiFi passphrase, and a
    // passphrase with a space is a support ticket waiting for someone who copies
    // it off a phone keyboard.
    if (ch < 33 || ch > 126 || ch == '"' || ch == '\\')
      return false;
  }
  return true;
}

bool RuntimeConfig::validDeviceId(const char *s) {
  if (!hasChars(s))
    return false;
  if (strlen(s) > 32)
    return false;
  for (size_t i = 0; s[i]; i++) {
    const char c = s[i];
    const bool alnum = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                       (c >= '0' && c <= '9');
    // These land in MQTT topic segments. A slash or a wildcard would silently
    // republish the device into someone else's tree.
    if (!alnum && c != '-' && c != '_' && c != '.')
      return false;
  }
  return true;
}

// ------------------------------------------------------------------------ load
void RuntimeConfig::begin() {
  // Compiled defaults first: everything below may override a field, and a device
  // with no stored block behaves exactly like the binary it was flashed with.
  copyBounded(_active.ssid, sizeof(_active.ssid), WIFI_SSID);
  copyBounded(_active.wifiPassword, sizeof(_active.wifiPassword), WIFI_PASSWORD);
  copyBounded(_active.broker, sizeof(_active.broker), MQTT_BROKER_URL);
  _active.port = MQTT_BROKER_PORT;
  copyBounded(_active.mqttUser, sizeof(_active.mqttUser), MQTT_USERNAME);
  copyBounded(_active.mqttPassword, sizeof(_active.mqttPassword), MQTT_PASSWORD);
  copyBounded(_active.deviceId, sizeof(_active.deviceId), DEVICE_ID);
  copyBounded(_active.apiToken, sizeof(_active.apiToken), API_TOKEN);
  _apiTokenStored = false;
  _storedValid = false;
  _overriding = false;

  Preferences prefs;
  if (!prefs.begin(NS, true)) {
    DEBUG_PRINTLN("[NET] no net_cfg - compiled defaults");
    return;
  }

  NetConfig stored;
  copyBounded(stored.ssid, sizeof(stored.ssid), prefs.getString("ssid", "").c_str());
  copyBounded(stored.wifiPassword, sizeof(stored.wifiPassword),
              prefs.getString("wpass", "").c_str());
  copyBounded(stored.broker, sizeof(stored.broker),
              prefs.getString("broker", "").c_str());
  stored.port = (uint16_t)prefs.getUInt("port", 0);
  copyBounded(stored.mqttUser, sizeof(stored.mqttUser),
              prefs.getString("muser", "").c_str());
  copyBounded(stored.mqttPassword, sizeof(stored.mqttPassword),
              prefs.getString("mpass", "").c_str());
  copyBounded(stored.deviceId, sizeof(stored.deviceId),
              prefs.getString("devid", "").c_str());
  copyBounded(stored.apiToken, sizeof(stored.apiToken),
              prefs.getString("atoken", "").c_str());
  const uint32_t crc = prefs.getUInt("crc", 0);
  prefs.end();

  if (crc == 0 || (crc != checksumOf(stored) && crc != legacyChecksumOf(stored))) {
    // Corrupt: keep the compiled values and say so, rather than half-applying a
    // block whose password may not belong to its ssid.
    DEBUG_PRINTLN("[NET] net_cfg CRC mismatch - compiled defaults kept");
    return;
  }

  _storedValid = true;
  if (hasChars(stored.ssid) || hasChars(stored.broker) || hasChars(stored.deviceId))
    _overriding = true;

  // A valid stored block is the truth, field by field. An empty ssid is applied
  // deliberately: it means "this device has no network yet", which is what puts
  // it into setup-access-point mode. broker/port/deviceId fall back to the
  // compiled values when stored empty, because an unaddressable device with no
  // id would be worse than an unprovisioned one.
  copyBounded(_active.ssid, sizeof(_active.ssid), stored.ssid);
  copyBounded(_active.wifiPassword, sizeof(_active.wifiPassword), stored.wifiPassword);
  if (hasChars(stored.broker))
    copyBounded(_active.broker, sizeof(_active.broker), stored.broker);
  if (stored.port >= 1 && stored.port <= 65535)
    _active.port = stored.port;
  if (hasChars(stored.mqttUser))
    copyBounded(_active.mqttUser, sizeof(_active.mqttUser), stored.mqttUser);
  if (hasChars(stored.mqttPassword))
    copyBounded(_active.mqttPassword, sizeof(_active.mqttPassword), stored.mqttPassword);
  if (validDeviceId(stored.deviceId))
    copyBounded(_active.deviceId, sizeof(_active.deviceId), stored.deviceId);
  // A stored token wins over the compiled one - that is the entire purpose of this
  // field. Empty (including from a block written before the field existed) keeps
  // the compiled default, so a device that has never been given one still works.
  if (validApiToken(stored.apiToken) && hasChars(stored.apiToken)) {
    copyBounded(_active.apiToken, sizeof(_active.apiToken), stored.apiToken);
    _apiTokenStored = true;
  }

  DEBUG_PRINTF("[NET] provisioned: ssid=%s broker=%s id=%s\n", _active.ssid,
               _active.broker, _active.deviceId);
}

void RuntimeConfig::reload() { begin(); }

// ----------------------------------------------------------------------- write
bool RuntimeConfig::save(const NetConfig &candidate, String &error) {
  if (!validSsid(candidate.ssid)) {
    error = "SSID non valido (1-32 caratteri stampabili)";
    return false;
  }
  if (!validWifiPassword(candidate.wifiPassword)) {
    error = "Password WiFi non valida (8-63 caratteri, o vuota per rete aperta)";
    return false;
  }
  if (!validBroker(candidate.broker)) {
    error = "Broker non valido: solo hostname, senza scheme, porta o path";
    return false;
  }
  if (candidate.port != 0 && candidate.port > 65535) {
    error = "Porta fuori range";
    return false;
  }
  if (candidate.deviceId[0] && !validDeviceId(candidate.deviceId)) {
    error = "Device id non valido (solo lettere, numeri, '-', '_', '.')";
    return false;
  }
  if (!validApiToken(candidate.apiToken)) {
    error = "API token non valido (32-64 caratteri, senza spazi, virgolette o "
            "backslash)";
    return false;
  }

  Preferences prefs;
  if (!prefs.begin(NS, false)) {
    error = "NVS non disponibile";
    return false;
  }
  prefs.putString("ssid", candidate.ssid);
  prefs.putString("wpass", candidate.wifiPassword);
  prefs.putString("broker", candidate.broker);
  prefs.putUInt("port", candidate.port ? candidate.port : MQTT_BROKER_PORT);
  prefs.putString("muser", candidate.mqttUser);
  prefs.putString("mpass", candidate.mqttPassword);
  prefs.putString("devid", candidate.deviceId);
  prefs.putString("atoken", candidate.apiToken);

  // The checksum covers the padded struct, so read the defaults the same way we
  // wrote them: a field left empty keeps the compiled value locally but is
  // stored empty, and reload() must not treat that as corruption.
  prefs.putUInt("crc", checksumOf(candidate));
  prefs.end();

  reload();
  DEBUG_PRINTLN("[NET] net_cfg saved - riavvio per applicare il broker");
  return true;
}

bool RuntimeConfig::clear() {
  Preferences prefs;
  if (!prefs.begin(NS, false))
    return false;
  prefs.clear();
  prefs.end();
  reload();
  return true;
}
