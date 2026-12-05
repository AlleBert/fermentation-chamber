// One control law, two configurations.
//
// The thermal loop and the humidity loop had grown apart: the thermal side
// compared `output > 0` with no deadband (so the SSR chattered on either side of
// the setpoint) and integrated unconditionally up to a clamp (windup), while the
// humidity side was bang-bang with a hysteresis band and its own separate
// temporal PWM. Both behaviours were pinned by characterization tests; this
// class is what replaces them, so a difference between the two loops has to be a
// field in LoopConfig, not a difference in code.
//
// Config.h is a human-merge-gate file; only the macros this needs were added,
// all #ifndef-guarded.

#ifndef LOOP_CONFIG_H
#define LOOP_CONFIG_H

#include "Config.h"

struct LoopConfig {
  float kp = 0.0f;
  float ki = 0.0f;
  float kd = 0.0f;

  // |error| <= deadband coasts: no integration, no change of the delivered
  // duty. 0 disables the band.
  float deadband = 0.0f;

  float outMin = 0.0f;
  float outMax = 100.0f;

  // Actuator stage.
  unsigned long windowMs = 10000;
  unsigned long minOnMs = 500;
  unsigned long minOffMs = 500;

  // Median taps for the input filter. 1 = pass through.
  unsigned char medianTaps = 1;

  // Input firewall, applied BEFORE the median filter: a sample outside
  // [inputMin, inputMax] or non-finite is rejected and must not enter the
  // ring, the integral or the derivative history.
  float inputMin = -1e30f;
  float inputMax = 1e30f;

  // Stop integrating while the output is saturated in the direction that would
  // make it worse (conditional integration / anti-windup).
  bool gateIntegralAtSaturation = true;

  bool useDerivative = false;

  // Integral clamp, in error-seconds.
  float integralLimit = 50.0f;

  // Minimum seconds between derivative/integral updates. Below this the loop
  // keeps its previous state, which is what the old `dt < 0.1f` branch meant.
  float minStepSeconds = 0.1f;
};

#endif // LOOP_CONFIG_H
