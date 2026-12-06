#include "MqttCommand.h"

#include <cmath>
#include <cstring>

namespace {

constexpr size_t kProgramNameCapacity = sizeof(Command::programName);

constexpr const char *kDefaultProgramName = "Programma";

// Copy a C string into a fixed NUL-terminated buffer, truncating as needed.
void copyTruncated(char *dst, size_t capacity, const char *src) {
  if (capacity == 0)
    return;
  size_t n = std::strlen(src);
  if (n > capacity - 1)
    n = capacity - 1;
  std::memcpy(dst, src, n);
  dst[n] = '\0';
}

// Read an optional numeric key. Returns false (rejects) when the key is
// present but not numeric; returns true with `value` unchanged when absent.
bool readOptionalNumber(const JsonObjectConst &doc, const char *key,
                        float &value, bool &present) {
  present = doc.containsKey(key);
  if (!present)
    return true;
  return readNumber(doc[key], value);
}

} // namespace

bool readNumber(JsonVariantConst v, float &out) {
  if (v.isNull() || v.isUnbound())
    return false;
  // Booleans are a distinct JSON type; ArduinoJson must not coerce them.
  if (v.is<bool>())
    return false;
  // Accept only genuine numbers. Nothing else (strings, arrays, objects,
  // null) qualifies, and bool is rejected above even though some coercion
  // paths would turn it into 1.
  if (!(v.is<int>() || v.is<long>() || v.is<float>() || v.is<double>()))
    return false;

  double value = v.as<double>();
  if (!std::isfinite(value))
    return false; // NaN / Inf

  float narrowed = static_cast<float>(value);
  if (!std::isfinite(narrowed))
    return false; // finite double that overflows float -> +/-Inf

  out = narrowed;
  return true;
}

bool readVersion(JsonVariantConst v, uint64_t &out) {
  if (v.isNull() || v.isUnbound())
    return false;
  if (v.is<bool>())
    return false;

  // Integers are the only acceptable shape. `is<uint64_t>` covers values up
  // to 2^64-1; `is<int64_t>` covers the signed half so we can reject negatives
  // explicitly instead of letting them wrap.
  if (v.is<uint64_t>()) {
    out = v.as<uint64_t>();
    return true;
  }
  if (v.is<int64_t>()) {
    const int64_t signedValue = v.as<int64_t>();
    if (signedValue < 0)
      return false;
    out = static_cast<uint64_t>(signedValue);
    return true;
  }
  // Anything else (float, string, array, object) is rejected: a fractional
  // timestamp is not a timestamp, and a string would be coerced silently.
  return false;
}

CommandKind parseCommand(const char *json, size_t len, Command &out) {
  if (json == nullptr || len == 0)
    return CommandKind::NONE;

  // Payload-sized arena; 2 KB fixed allocations fail on the tight heap the
  // display leaves behind.
  DynamicJsonDocument doc(len + 1024);
  DeserializationError error = deserializeJson(doc, json, len);
  if (error)
    return CommandKind::NONE; // `out` untouched

  if (!doc.is<JsonObjectConst>())
    return CommandKind::NONE; // `out` untouched

  const JsonObjectConst root = doc.as<JsonObjectConst>();

  Command tmp; // local; `out` is written only on success

  // ---- msgId: optional correlation string -------------------------------
  // Read before any early return so every accepted command can be acked.
  // A non-string id is ignored rather than coerced: echoing 1728000000000 as a
  // number would not match what the sender stored.
  if (root.containsKey("msgId") || root.containsKey("id")) {
    JsonVariantConst idVar =
        root.containsKey("msgId") ? root["msgId"] : root["id"];
    if (idVar.is<const char *>())
      copyTruncated(tmp.msgId, sizeof(tmp.msgId), idVar.as<const char *>());
  }

  // ---- action key: start_program / stop_program -------------------------
  if (root.containsKey("action")) {
    JsonVariantConst action = root["action"];
    if (!action.is<const char *>())
      return CommandKind::NONE; // never strcmp a nullptr / non-string
    const char *actionStr = action.as<const char *>();

    if (std::strcmp(actionStr, "stop_program") == 0) {
      tmp.kind = CommandKind::STOP_PROGRAM;
      out = tmp;
      return CommandKind::STOP_PROGRAM;
    }

    if (std::strcmp(actionStr, "start_program") != 0)
      return CommandKind::NONE; // unknown action

    // Optional numeric program setpoints; present-but-not-numeric rejects.
    float temperature = 0.0f, humidity = 0.0f;
    bool hasTemperature = false, hasHumidity = false;
    if (!readOptionalNumber(root, "temperature", temperature, hasTemperature))
      return CommandKind::NONE;
    if (!readOptionalNumber(root, "humidity", humidity, hasHumidity))
      return CommandKind::NONE;

    // name: optional, but must be a string when present; truncated to fit.
    const char *name = kDefaultProgramName;
    if (root.containsKey("name")) {
      JsonVariantConst nameVar = root["name"];
      if (!nameVar.is<const char *>())
        return CommandKind::NONE;
      name = nameVar.as<const char *>();
    }
    copyTruncated(tmp.programName, kProgramNameCapacity, name);

    // durationMinutes: required numeric, strictly positive; zero-length
    // programs are not a command. Fractional values truncate; <1 rejects.
    float duration = 0.0f;
    if (!readNumber(root["durationMinutes"], duration))
      return CommandKind::NONE; // absent or not numeric
    if (!(duration > 0.0f))
      return CommandKind::NONE; // zero-length program is not a command
    uint32_t minutes;
    if (duration >= 4294967295.0f)
      minutes = 0xFFFFFFFFu;
    else
      minutes = static_cast<uint32_t>(duration);
    if (minutes == 0u)
      return CommandKind::NONE; // 0 < duration < 1 truncates to 0

    tmp.kind = CommandKind::START_PROGRAM;
    tmp.temperature = temperature;
    tmp.humidity = humidity;
    tmp.hasTemperature = hasTemperature;
    tmp.hasHumidity = hasHumidity;
    tmp.durationMinutes = minutes;
    out = tmp;
    return CommandKind::START_PROGRAM;
  }

  // ---- no action key: optional mode + setpoints -------------------------
  bool hasMode = false;
  bool hasTemperature = false;
  bool hasHumidity = false;
  float temperature = 0.0f, humidity = 0.0f;

  // mode key: "auto" | "manual"; wrong type / unknown string -> NONE.
  if (root.containsKey("mode")) {
    JsonVariantConst modeVar = root["mode"];
    if (!modeVar.is<const char *>())
      return CommandKind::NONE; // {"mode":1} / null / bool / array -> NONE
    const char *modeStr = modeVar.as<const char *>(); // never nullptr
    if (std::strcmp(modeStr, "auto") == 0)
      tmp.mode = CommandMode::AUTO;
    else if (std::strcmp(modeStr, "manual") == 0)
      tmp.mode = CommandMode::MANUAL;
    else
      return CommandKind::NONE; // unknown mode string
    hasMode = true;
  }

  // Optional numeric setpoints; present-but-not-numeric rejects.
  if (!readOptionalNumber(root, "temperature", temperature, hasTemperature))
    return CommandKind::NONE;
  if (!readOptionalNumber(root, "humidity", humidity, hasHumidity))
    return CommandKind::NONE;

  tmp.temperature = temperature;
  tmp.humidity = humidity;
  tmp.hasTemperature = hasTemperature;
  tmp.hasHumidity = hasHumidity;

  if (hasMode)
    tmp.kind = CommandKind::SET_MODE;
  else if (hasTemperature || hasHumidity)
    tmp.kind = CommandKind::SET_SETPOINTS;
  else
    return CommandKind::NONE; // nothing recognized; `out` untouched

  out = tmp;
  return tmp.kind;
}

// PARTITION: no such CommandKind exists (controller ruling R1); every
// unrecognized or partitioned message returns CommandKind::NONE with `out`
// left untouched.
