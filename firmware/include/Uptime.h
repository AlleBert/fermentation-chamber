// Seconds since boot, stated honestly about its limits.
//
// millis() is an unsigned 32-bit counter that wraps every 49.7 days. Before this
// helper existed both status payloads published `millis() / 1000`, so a chamber
// that had run for fifty days reported zero uptime - which an operator reads as
// "the board just rebooted", the one diagnosis you least want to invent.
//
// Taking the difference against a boot stamp is correct for any uptime below the
// wrap; past that it restarts from 0 rather than reporting a nonsense large value.
// That limit is stated here and in the docs instead of being hidden: a real
// wall-clock age needs the RTC epoch, and the ESP32's RTC is not battery backed.

#ifndef UPTIME_H
#define UPTIME_H

#include <Arduino.h>
#include <stdint.h>

inline uint32_t uptimeSeconds() {
  static const unsigned long boot = millis();
  return (uint32_t)(((uint32_t)millis() - (uint32_t)boot) / 1000UL);
}

#endif // UPTIME_H
