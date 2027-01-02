// Host stub of the ESP32 Preferences (NVS) library.
//
// The reason this exists is a limit of the Wokwi tier: simulated NVS does not
// survive between runs, so "write -> reboot -> read back" cannot be tested
// there at all. An in-memory namespace store that persists for the lifetime of
// a test process makes it testable, including the failure modes:
//   - begin(ns, /*readOnly=*/true) on a namespace that was never created MUST
//     return false, exactly like the real library. That is what makes
//     ControlLogic::loadPIDParametersFromFlash() silently skip its whole body
//     on a fresh device (finding C3), and a test can now prove it.
//   - values round-trip bit-exactly, so CRC32 validation is meaningful.
#ifndef TEST_HOST_PREFERENCES_H
#define TEST_HOST_PREFERENCES_H

#include <cstdint>
#include <map>
#include <string>

// Defined in firmware/include/RuntimeConfig.h; included by stubs.cpp.
struct NetConfig;

struct NvsStore {
  bool failNext = false; // tests simulate an unwritable NVS partition
  std::map<std::string, std::string> kv; // "namespace|key" -> raw bytes
  std::map<std::string, bool> created;   // namespace -> exists on "flash"

  void reset() {
    kv.clear();
    created.clear();
  }
  // Writes net_cfg the way the firmware does, in either checksum format: with
  // withTokenField=false it reproduces a block stored by the firmware that existed
  // before apiToken was added, which is the migration case that must not break.
  void seedNetConfig(const NetConfig &c, bool withTokenField);

  bool has(const std::string &ns, const std::string &key) {
    return kv.find(ns + "|" + key) != kv.end();
  }
};

extern NvsStore g_nvs;

class Preferences {
private:
public:
  bool begin(const char *name, bool readOnly = false);
  void end();
  bool clear();

  bool isKey(const char *key) { return open_ && g_nvs.has(ns_, key); }

  uint8_t putFloat(const char *key, float v);
  uint8_t putUInt(const char *key, uint32_t v);
  uint8_t putULong(const char *key, unsigned long v);
  uint8_t putULong64(const char *key, unsigned long long v);
  uint8_t putBool(const char *key, bool v);
  uint8_t putUChar(const char *key, uint8_t v);
  uint8_t putString(const char *key, const char *v);
  uint8_t putString(const char *key, const String &v);
  String getString(const char *key, const char *def = "");
  String getString(const char *key, const String &def);

  float getFloat(const char *key, float def = 0.0f);
  uint32_t getUInt(const char *key, uint32_t def = 0);
  int getInt(const char *key, int def = 0);
  uint8_t putInt(const char *key, int v);
  unsigned long getULong(const char *key, unsigned long def = 0);
  unsigned long long getULong64(const char *key, unsigned long long def = 0);
  bool getBool(const char *key, bool def = false);
  uint8_t getUChar(const char *key, uint8_t def = 0);

private:
  std::string ns_;
  bool open_ = false;
};

#endif // TEST_HOST_PREFERENCES_H
