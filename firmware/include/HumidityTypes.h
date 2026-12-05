#ifndef HUMIDITY_TYPES_H
#define HUMIDITY_TYPES_H

#include <Arduino.h>

// There is no humidity autotune. The states and the sampling point that used to
// live here belonged to a stub FSM that ran the timings, never collected a
// sample, and reported success while saving the gains it started with. What
// remains is the result shape, which /api/autotune/humidity/results still
// returns - always empty, always success:false.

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
