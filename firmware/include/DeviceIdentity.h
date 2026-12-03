// Per-unit identity, so one binary can serve two boards.
//
// DEVICE_ID came from Config.h, which meant the only way to give a second board
// its own id was to rebuild - and the update mechanism addresses a signed
// manifest to a device id, so a fleet that shares one id would flash each other.
// The stored value wins; the compiled macro is the fallback for an unprovisioned
// board (and for a CRC mismatch, which must never make a device anonymous).
//
// Credentials are deliberately NOT stored here: they stay in the build-time
// secrets header, and changing them means a USB reflash. Provisioning a password
// over the LAN would need an endpoint whose own security is the thing being
// established.

#ifndef DEVICE_IDENTITY_H
#define DEVICE_IDENTITY_H

#include <Arduino.h>

class DeviceIdentity {
public:
  // Loads from NVS, falling back to the compiled defaults. Call once in setup().
  void begin();

  const char *deviceId() const { return _deviceId; }
  bool provisioned() const { return _fromNvs; }

  // Persists a new id. False if it is empty, too long, or NVS refused the write.
  bool setDeviceId(const char *id);

  static const size_t kMaxIdLength = 31;

private:
  char _deviceId[kMaxIdLength + 1] = {0};
  bool _fromNvs = false;
};

extern DeviceIdentity identity;

#endif // DEVICE_IDENTITY_H
