#ifndef HUMIDITY_TYPES_H
#define HUMIDITY_TYPES_H

#include <Arduino.h>

// Humidity Autotune states
enum HumAutotuneState {
  H_AT_IDLE,      // Normal operation
  H_AT_BASELINE,  // Measuring baseline stability
  H_AT_STEP_ON,   // Piezo ON (100% DC)
  H_AT_OBSERVE,   // Tracking rise and dead time
  H_AT_CALCULATE, // Calculating Pi parameters
  H_AT_COMMIT,    // Saving results to NVS
  H_AT_ABORT      // Error or user cancel
};

// Data structure for humidity sampling
struct HumDataPoint {
  unsigned long timestamp;
  float humidity;
  bool piezoState;
};

// PI Parameters and Model
// Every field has a default because the struct is published over HTTP and MQTT
// before any autotune has run: an uninitialized Kp reaches the dashboard as
// stack garbage, and an unterminated errorMessage is read as a C string.
struct HumPIModel {
  float deadTime = 0.0f;   // L (seconds)
  float ascentRate = 0.0f; // R (%/s)
  bool valid = false;
};

struct HumAutotuneResults {
  float Kp = 0.0f;
  float Ki = 0.0f;
  HumPIModel model;
  bool success = false;
  char errorMessage[64] = {0};
};

#endif // HUMIDITY_TYPES_H
