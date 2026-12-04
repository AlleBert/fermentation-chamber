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

  bool hasWifi() const { return _active.ssid[0] != '\0'; }
  bool hasBroker() const { return _active.broker[0] != '\0'; }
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

private:
  NetConfig _active;
  bool _storedValid = false;
  bool _overriding = false;
};

extern RuntimeConfig netconf;

#endif // RUNTIME_CONFIG_H
