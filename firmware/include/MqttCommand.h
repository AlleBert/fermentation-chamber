#ifndef MQTT_COMMAND_H
#define MQTT_COMMAND_H

#include <ArduinoJson.h>
#include <cstddef>
#include <cstdint>
#include <type_traits>

// Kind of command carried by a `chamber/<id>/set` payload.
//
// Exactly these values exist. OTA_REQUEST is deliberately NOT a value here:
// there is no OTA update path yet. Task 16 adds OTA_REQUEST when the update
// path exists. (Controller ruling R1.)
enum class CommandKind : uint8_t {
  NONE = 0,       // no command recognized; `out` is left untouched
  SET_SETPOINTS,  // temperature and/or humidity setpoint
  SET_MODE,       // "mode": "auto" | "manual"
  START_PROGRAM,  // "action": "start_program"
  STOP_PROGRAM    // "action": "stop_program"
};

// Mode requested by a SET_MODE command.
enum class CommandMode : uint8_t { AUTO = 0, MANUAL = 1 };

// A parsed `chamber/<id>/set` command.
//
// Trivially copyable and fully initialised: no String, no pointers, no heap,
// no padding-dependent state beyond member initializers. Safe to memcpy.
struct Command {
  CommandKind kind = CommandKind::NONE;
  CommandMode mode = CommandMode::AUTO; // valid when kind == SET_MODE
  float temperature = 0.0f;             // setpoint / program temperature
  float humidity = 0.0f;                // setpoint / program humidity
  bool hasTemperature = false;          // absent distinguished from 0.0
  bool hasHumidity = false;             // 0 C is a legitimate setpoint
  char programName[48] = {0};           // NUL-terminated, truncated
  uint32_t durationMinutes = 0;         // START_PROGRAM, always > 0
  // Correlation id echoed on chamber/<id>/set/ack. A command with no id still
  // gets an ack with msgId "" - the dashboard's optimistic UI needs to know the
  // command was refused, not only when it can match one.
  char msgId[24] = {0};
};

static_assert(std::is_trivially_copyable<Command>::value,
              "Command must be trivially copyable");

// Capacity of Command::programName.
static constexpr size_t COMMAND_PROGRAM_NAME_CAPACITY = sizeof(Command::programName);
static constexpr size_t COMMAND_MSG_ID_CAPACITY = sizeof(Command::msgId);

// Parse one `chamber/<id>/set` payload.
//
// Returns CommandKind::NONE for malformed JSON, empty input, a non-object
// root, unknown keys-only messages, unknown action/mode strings, and any
// known key carrying the wrong JSON type (bool/string/null/array/object/
// NaN/Inf where a number is required). `out` is NOT modified unless a
// command is recognized; on success it is overwritten in full. Unknown keys
// are ignored. Strings are never returned as nullptr. The caller enforces
// the payload length cap (R4); no buffer is built here.
CommandKind parseCommand(const char *json, size_t len, Command &out);

// Shared numeric reader for ArduinoJson variants.
//
// Accepts only real JSON numbers (is<int> / is<long> / is<float> /
// is<double>): rejects bool, strings, null, arrays, objects, and NaN/Inf,
// both in the source and after conversion to float. `out` is not modified
// unless true is returned.
bool readNumber(JsonVariantConst v, float &out);

// Reader for the PID/version counters (`ver`).
//
// These are millisecond epoch values (~1.7e12) compared for last-write-wins,
// so they must NEVER travel through a float: float32 has ~24 bits of mantissa
// and would collapse distinct timestamps into the same value, which makes a
// stale PID update look current. Accepts only non-negative integers; returns
// false for bools, strings, nulls, fractions and negatives.
bool readVersion(JsonVariantConst v, uint64_t &out);

#endif // MQTT_COMMAND_H
