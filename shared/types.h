// C++ type definitions for Fermentation Chamber API
// This file is shared between firmware and documentation

#ifndef SHARED_TYPES_H
#define SHARED_TYPES_H

#include <Arduino.h>

// Control mode enumeration
enum ControlMode {
  MODE_AUTO,
  MODE_MANUAL
};

// System status structure
struct SystemStatus {
  float temperature;
  float humidity;
  float tempSetpoint;
  float humiditySetpoint;
  bool heaterState;
  bool humidifierState;
  bool fanState;
  ControlMode mode;
  uint32_t uptime;
  // Why the device last restarted ("sw_cpu", "brownout", "poweron", ...) and
  // how many boots it has lived: the reboot that ate the 2027-01-02 autotune
  // was invisible from the network; now it has a name and a number.
  String resetReason;
  uint32_t rebootCount;
  uint8_t errorCount;
  String errors[5]; // Max 5 error messages
};

// Setpoints structure
struct Setpoints {
  float temperature;
  float humidity;
};

// PID parameters structure
struct PIDParams {
  float kp;
  float ki;
  float kd;
};

// WebSocket update structure.
// NOTE: the device sends its whole status object as `data` (same shape as
// GET /api/status). The fields below are the subset clients may rely on;
// treat the rest as additive. See shared/api-contract.json (websocket).
struct WSUpdate {
  float temperature;
  float humidity;
  bool heater;
  bool humidifier;
  bool fan;
  uint32_t timestamp;
};

// Configuration constants
namespace Config {
  constexpr float TEMP_MIN = 15.0f;
  constexpr float TEMP_MAX = 40.0f;
  constexpr float HUMIDITY_MIN = 40.0f;
  constexpr float HUMIDITY_MAX = 90.0f;
  constexpr uint16_t WS_UPDATE_INTERVAL = 1000; // ms
  constexpr uint16_t SENSOR_READ_INTERVAL = 500; // ms
}

#endif // SHARED_TYPES_H
