// Implementations backing the host stubs. See stub/Arduino.h for why.
#include "stub/Arduino.h"
#include "esp_system.h"
#include "stub/LittleFS.h"
#include "stub/Preferences.h"
#include "RuntimeConfig.h"

#include <cstdarg>
#include <cstring>

// --------------------------------------------------------------- fake clock
unsigned long g_millis_now = 0;
unsigned long millis() { return g_millis_now; }
void clockSet(unsigned long ms) { g_millis_now = ms; }
void clockAdvance(unsigned long ms) { g_millis_now += ms; }

// ---------------------------------------------------------- serial capture
std::string g_serial;
SerialStub Serial;
void serialClear() { g_serial.clear(); }
bool serialHas(const char *needle) { return g_serial.find(needle) != std::string::npos; }
size_t serialCount(const char *needle) {
  size_t count = 0, pos = 0;
  while ((pos = g_serial.find(needle, pos)) != std::string::npos) {
    ++count;
    pos += strlen(needle);
  }
  return count;
}

void SerialStub::printf(const char *fmt, ...) {
  char buf[2048];
  va_list ap;
  va_start(ap, fmt);
  int n = vsnprintf(buf, sizeof buf, fmt, ap);
  va_end(ap);
  if (n > 0)
    g_serial.append(buf, n < (int)sizeof buf ? (size_t)n : sizeof buf - 1);
}

size_t File::printf(const char *fmt, ...) {
  char buf[2048];
  va_list ap;
  va_start(ap, fmt);
  int n = vsnprintf(buf, sizeof buf, fmt, ap);
  va_end(ap);
  if (n <= 0)
    return 0;
  size_t len = n < (int)sizeof buf ? (size_t)n : sizeof buf - 1;
  return write(reinterpret_cast<const uint8_t *>(buf), len);
}

// ---------------------------------------------------------------- NVS stub
NvsStore g_nvs;

static std::string pack(const void *p, size_t n) {
  return std::string(reinterpret_cast<const char *>(p), n);
}
static bool unpack(const std::string &raw, void *p, size_t n) {
  if (raw.size() != n)
    return false;
  memcpy(p, raw.data(), n);
  return true;
}

// Faithful reproduction of what the firmware writes: same keys, same CRC over the
// same padded fields. The old format is what every already-provisioned chamber has
// in flash right now, so loading it must keep working after the apiToken field is
// added - that is the migration this exists to test.
void NvsStore::seedNetConfig(const NetConfig &c, bool withTokenField) {
  const std::string ns = "net_cfg|";
  created["net_cfg"] = true;
  kv[ns + "ssid"] = std::string(c.ssid, sizeof(c.ssid));
  kv[ns + "wpass"] = std::string(c.wifiPassword, sizeof(c.wifiPassword));
  kv[ns + "broker"] = std::string(c.broker, sizeof(c.broker));
  const uint32_t port = c.port;
  kv[ns + "port"] = std::string(reinterpret_cast<const char *>(&port), sizeof(port));
  kv[ns + "muser"] = std::string(c.mqttUser, sizeof(c.mqttUser));
  kv[ns + "mpass"] = std::string(c.mqttPassword, sizeof(c.mqttPassword));
  kv[ns + "devid"] = std::string(c.deviceId, sizeof(c.deviceId));
  if (withTokenField) {
    kv[ns + "atoken"] = std::string(c.apiToken, sizeof(c.apiToken));
    const uint32_t crc = RuntimeConfig::checksumOf(c);
    kv[ns + "crc"] = std::string(reinterpret_cast<const char *>(&crc), sizeof(crc));
  } else {
    const uint32_t crc = RuntimeConfig::legacyChecksumOf(c);
    kv[ns + "crc"] = std::string(reinterpret_cast<const char *>(&crc), sizeof(crc));
  }
}

bool Preferences::clear() {
  if (!open_)
    return false;
  const std::string prefix = ns_ + "|";
  for (auto it = g_nvs.kv.begin(); it != g_nvs.kv.end();) {
    if (it->first.compare(0, prefix.size(), prefix) == 0)
      it = g_nvs.kv.erase(it);
    else
      ++it;
  }
  return true;
}

bool Preferences::begin(const char *name, bool readOnly) {
  if (g_nvs.failNext)
    return false; // like a damaged NVS partition: the open itself fails
  ns_ = name;
  // Faithful to the real library: a read-only open of a namespace that was
  // never created fails, and the caller skips its whole body.
  if (readOnly && !g_nvs.created.count(name))
    return false;
  if (!readOnly)
    g_nvs.created[name] = true;
  open_ = true;
  return true;
}

void Preferences::end() { open_ = false; }

#define PUT(type, name)                                                      \
  uint8_t Preferences::name(const char *key, type v) {                       \
    if (!open_)                                                              \
      return 0;                                                              \
    g_nvs.kv[ns_ + "|" + key] = pack(&v, sizeof v);                          \
    return sizeof v;                                                         \
  }
#define GET(type, name, dflt)                                                \
  type Preferences::name(const char *key, type def) {                        \
    (void)dflt;                                                              \
    if (!open_)                                                              \
      return def;                                                            \
    auto it = g_nvs.kv.find(ns_ + "|" + key);                                \
    if (it == g_nvs.kv.end())                                                \
      return def;                                                            \
    type v{};                                                                \
    return unpack(it->second, &v, sizeof v) ? v : def;                       \
  }

PUT(float, putFloat)
GET(float, getFloat, 0.0f)
PUT(uint32_t, putUInt)
GET(uint32_t, getUInt, 0u)

// ------------------------------------------------------------- esp_system stub
esp_reset_reason_t g_stubResetReason = ESP_RST_POWERON;
esp_reset_reason_t esp_reset_reason() { return g_stubResetReason; }
PUT(unsigned long, putULong)
GET(unsigned long, getULong, 0ul)
PUT(unsigned long long, putULong64)
GET(unsigned long long, getULong64, 0ull)
PUT(bool, putBool)
GET(bool, getBool, false)
PUT(int, putInt)
GET(int, getInt, 0)
uint8_t Preferences::putString(const char *key, const char *v) {
  if (!open_)
    return 0;
  const std::string s(v ? v : "");
  g_nvs.kv[ns_ + "|" + key] = s;
  return (uint8_t)s.size();
}

uint8_t Preferences::putString(const char *key, const String &v) {
  return putString(key, v.c_str());
}

String Preferences::getString(const char *key, const char *def) {
  if (!open_)
    return String(def);
  auto it = g_nvs.kv.find(ns_ + "|" + key);
  return it == g_nvs.kv.end() ? String(def) : String(it->second.c_str());
}

String Preferences::getString(const char *key, const String &def) {
  if (!open_)
    return def;
  auto it = g_nvs.kv.find(ns_ + "|" + key);
  return it == g_nvs.kv.end() ? def : String(it->second.c_str());
}

PUT(uint8_t, putUChar)
GET(uint8_t, getUChar, 0)

// ------------------------------------------------------------- LittleFS stub
FsStore g_fs;
LittleFSStub LittleFS;
