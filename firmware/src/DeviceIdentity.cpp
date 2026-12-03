#include "DeviceIdentity.h"
#include "Config.h"
#include <Preferences.h>
#include <rom/crc.h>
#include <string.h>

DeviceIdentity identity;

namespace {
const char *const NS = "device_cfg";
uint32_t checksum(const char *id) { return crc32_le(0, (const uint8_t *)id, strlen(id)); }
} // namespace

void DeviceIdentity::begin() {
  strncpy(_deviceId, DEVICE_ID, sizeof(_deviceId) - 1);
  _deviceId[sizeof(_deviceId) - 1] = '\0';

  Preferences prefs;
  if (!prefs.begin(NS, true)) {
    DEBUG_PRINTLN("[ID] no device_cfg namespace - using compiled identity");
    return;
  }
  const String stored = prefs.getString("devid", "");
  const uint32_t crc = prefs.getUInt("crc", 0);
  prefs.end();

  if (stored.length() == 0) {
    DEBUG_PRINTLN("[ID] device_cfg empty - using compiled identity");
    return;
  }
  if (crc != checksum(stored.c_str())) {
    // Never fall back to "anonymous": an id with no CRC is unusable for
    // addressing an update, so keep the compiled one and say so.
    DEBUG_PRINTLN("[ID] device_cfg CRC mismatch - keeping compiled identity");
    return;
  }
  strncpy(_deviceId, stored.c_str(), sizeof(_deviceId) - 1);
  _deviceId[sizeof(_deviceId) - 1] = '\0';
  _fromNvs = true;
  DEBUG_PRINTF("[ID] provisioned device id: %s\n", _deviceId);
}

bool DeviceIdentity::setDeviceId(const char *id) {
  if (!id || id[0] == '\0' || strlen(id) > kMaxIdLength)
    return false;
  for (const char *c = id; *c; c++) {
    // A topic segment: no slashes, spaces or wildcards.
    if (*c == '/' || *c == '+' || *c == '#' || *c == ' ' || (unsigned char)*c < 32)
      return false;
  }

  Preferences prefs;
  if (!prefs.begin(NS, false))
    return false;
  prefs.putString("devid", id);
  prefs.putUInt("crc", checksum(id));
  prefs.end();

  strncpy(_deviceId, id, sizeof(_deviceId) - 1);
  _deviceId[sizeof(_deviceId) - 1] = '\0';
  _fromNvs = true;
  DEBUG_PRINTF("[ID] device id set to %s (reboot to reconnect the broker)\n",
               _deviceId);
  return true;
}
