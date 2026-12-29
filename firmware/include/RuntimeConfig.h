// Runtime network configuration, stored in NVS.
//
// Credentials used to exist only as compile-time macros. That had two
// consequences that turned out to matter in the field:
//
//   - a device moved to another WiFi is unreachable forever and needs a USB
//     visit, because the SSID it hunts for is baked into the binary;
//   - a CI-built release cannot carry real credentials (CI must not have them),
//     so every signed update would have wiped the network settings and
//     bricked connectivity. The update mechanism was therefore unusable.
//
// Stored here, the values live in the NVS partition, which an app update does not
// touch: reflash the program, keep the network.
//
// The compiled macros remain as FALLBACKS only, so a factory image still joins the
// network it was built for.
//
// Security note, stated plainly: NVS on a plain ESP32 is not encrypted. Anyone
// with physical access and a debug probe can read these bytes. That is no worse
// than the flash they were in before, and the device is behind a locked door with
// 230 V inside; the thing that protects the network is that no inbound port is
// open. Do not pretend otherwise in the docs.

#ifndef RUNTIME_CONFIG_H
#define RUNTIME_CONFIG_H

#include <Arduino.h>
#include <stdint.h>

struct NetConfig {
  char ssid[33] = {0};
  char wifiPassword[65] = {0};
  char broker[129] = {0};
  uint16_t port = 8883;
  char mqttUser[65] = {0};
  char mqttPassword[129] = {0};
  char deviceId[33] = {0};
  // Local admin token. Also the recovery access point's passphrase, which is why
  // it belongs here rather than in the binary: a release built by CI cannot know
  // it, and if it came from the binary every update would silently replace the
  // only way back into a device whose WiFi broke.
  char apiToken[65] = {0};
};

class RuntimeConfig {
public:
  // Loads from NVS and overlays the compiled defaults underneath. Call once in
  // setup(), before anything reads a network parameter.
  void begin();

  const NetConfig &current() const { return _active; }

  // Field accessors. Always return a usable C string (possibly empty).
  const char *ssid() const { return _active.ssid; }
  const char *wifiPassword() const { return _active.wifiPassword; }
  const char *broker() const { return _active.broker; }
  uint16_t port() const { return _active.port; }
  const char *mqttUser() const { return _active.mqttUser; }
  const char *mqttPassword() const { return _active.mqttPassword; }
  const char *deviceId() const { return _active.deviceId; }
  // Never returned by any read endpoint: this is the secret the setup AP and the
  // write API are protected by. Callers compare against it (AuthToken) or use it
  // as the softAP passphrase (NetworkLink).
  const char *apiToken() const { return _active.apiToken; }

  bool hasWifi() const { return _active.ssid[0] != '\0'; }
  bool hasBroker() const { return _active.broker[0] != '\0'; }
  bool hasApiToken() const { return _active.apiToken[0] != '\0'; }

  // True only when the token came from NVS. A device provisioned before this
  // field existed reports false, which is the signal the release checklist uses
  // to say "store the token before letting CI install anything".
  bool apiTokenStored() const { return _apiTokenStored; }
  bool storedProvisioned() const { return _storedValid; }

  // True when at least one value came from NVS rather than the compiled build.
  bool overriding() const { return _overriding; }

  // Validate and persist a full configuration. Empty strings mean "keep the
  // compiled default" except ssid, where empty means "forget the network" (the
  // device will then fall back to the setup access point).
  bool save(const NetConfig &candidate, String &error);

  // Removes the stored block; the compiled defaults become active again.
  bool clear();

  // Re-reads NVS into the active view (used after save() without a reboot).
  void reload();

  // Field validation, exposed for tests and for the API handler's error text.
  static bool validSsid(const char *s);
  static bool validWifiPassword(const char *s);
  static bool validBroker(const char *s);
  static bool validDeviceId(const char *s);
  // Empty means "keep the compiled default", like the other optional fields.
  // Otherwise: 32..64 printable characters, no quotes, no backslash, no spaces -
  // the same paste hazard the SSID rule refuses, and a short token would defeat a
  // 32-char secret entirely.
  static bool validApiToken(const char *s);

  // Checksum of a stored block, current and pre-apiToken form. The legacy one is
  // kept ONLY so a device provisioned by earlier firmware still recognises its own
  // network settings: extending the covered fields without a legacy path makes the
  // existing block read as corrupt, and the device loses the WiFi it lives on.
  static uint32_t checksumOf(const NetConfig &c);
  static uint32_t legacyChecksumOf(const NetConfig &c);

private:
  NetConfig _active;
  bool _apiTokenStored = false;
  bool _storedValid = false;
  bool _overriding = false;
};

extern RuntimeConfig netconf;

#endif // RUNTIME_CONFIG_H
