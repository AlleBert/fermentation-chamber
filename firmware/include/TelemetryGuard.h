// Whether the current telemetry may be published at all.
//
// The `/status` MQTT topic is RETAINED: one publish of a placeholder value is
// delivered to every future subscriber until something overwrites it. Before
// the first successful sensor read the cached temperature is 0.0, and a
// transient NaN must never reach a subscriber either, so both call sites ask
// this one question instead of each inventing its own guard.
//
// Header-only and dependency-free so tests/host can pin it.

#ifndef TELEMETRY_GUARD_H
#define TELEMETRY_GUARD_H

#include <cmath>

inline bool telemetryIsPublishable(bool sensorHealthy, float temperature,
                                   float humidity) {
  if (!sensorHealthy)
    return false; // no successful read yet: the cache holds placeholders
  if (!std::isfinite(temperature) || !std::isfinite(humidity))
    return false; // NaN or +/-Inf
  return true;
}

#endif // TELEMETRY_GUARD_H
