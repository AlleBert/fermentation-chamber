// A bounded queue of API mutations, drained from the Arduino loop task.
//
// AsyncTCP invokes the HTTP body callback on the network task, not on the task
// that runs loop(). Anything those handlers used to do there - write NVS, write
// LittleFS, change a setpoint, clear a safety latch - raced with the control
// loop that reads the same state on every tick. LittleFS and Preferences are not
// reentrant, so this was not a theoretical concern: a preset save concurrent
// with a debounced PID save is a corrupted filesystem.
//
// Handlers now parse and validate on the network task (pure work on their own
// buffer), push a description of the mutation here, and loop() applies it. The
// queue is bounded and counts what it dropped, so a client hammering the device
// cannot exhaust memory; it degrades to a refusal the client can see.
//
// Header-only and dependency-free so tests/host can pin the semantics without a
// web server.

#ifndef API_QUEUE_H
#define API_QUEUE_H

#include <cstddef>
#include <cstdint>

struct ApiOp {
  enum Kind : uint8_t {
    SETPOINTS = 0,
    HEATER,
    HUMIDIFIER,
    MODE,
    PID,
    HUM_PID,
    PROGRAM_START,
    PROGRAM_STOP,
    SAFETY_RESET,
    REARM,
    NET_CONFIG,
    AUTOTUNE_START,
    AUTOTUNE_ABORT,
    PRESET_CREATE,
    PRESET_UPDATE,
    PRESET_DELETE,
  };

  Kind kind = SETPOINTS;
  float a = 0.0f, b = 0.0f, c = 0.0f;
  uint32_t durationMinutes = 0;
  uint64_t version = 0;
  bool flag = false;       // boolean payload / manual mode
  char id[24] = {0};       // preset id
  char name[40] = {0};     // program or preset name
  char body[256] = {0};    // raw JSON for the preset operations
  uint16_t bodyLen = 0;
};

class ApiQueue {
public:
  static const uint8_t kCapacity = 16;

  // False when the queue is full: the caller must tell the client, not silently
  // drop. Nothing already queued is ever overwritten.
  bool push(const ApiOp &op) {
    if (_count >= kCapacity) {
      _dropped++;
      return false;
    }
    _slots[(_head + _count) % kCapacity] = op;
    _count++;
    return true;
  }

  bool pop(ApiOp &out) {
    if (_count == 0)
      return false;
    out = _slots[_head];
    _head = (_head + 1) % kCapacity;
    _count--;
    return true;
  }

  bool empty() const { return _count == 0; }
  uint8_t size() const { return _count; }
  uint8_t capacity() const { return kCapacity; }
  uint32_t dropped() const { return _dropped; }
  void clearDropped() { _dropped = 0; }

private:
  ApiOp _slots[kCapacity];
  uint8_t _head = 0;
  uint8_t _count = 0;
  uint32_t _dropped = 0;
};

#endif // API_QUEUE_H
