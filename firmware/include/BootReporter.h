#ifndef BOOT_REPORTER_H
#define BOOT_REPORTER_H

#include <Arduino.h>

// Every reboot of this device has been, until now, invisible from the broker.
// The chamber at -76 dBm with a flaky NTP and a wall-powered supply reboots for
// reasons the operator cannot see after the fact: was it OTA (sw_cpu), a brownout
// on a heater beat, a watchdog, or someone pulling the plug? The re-arm prompt was
// the only tell, and it says "a boot happened", not "why" or "how often".
//
// BootReporter answers both, once per boot, cheaply:
//   - reset_reason: esp_reset_reason() mapped to a short wire string
//   - reboot_count: a persistent counter (NVS "sys"), incremented once in setup()
//
// The counter is monotonic and wraps nowhere useful; it exists to spot drift
// ("12 boots since I last looked"), not to be exact across an NVS wipe - a fresh
// namespace restarts at 1, which is honest: unknown history.
class BootReporter {
public:
  // Reads the previous count, increments, writes back, latches the reset reason.
  // Call ONCE, early in setup(), before anything can reboot.
  void begin();

  uint32_t count() const { return _count; }
  // Stable short tokens: "poweron", "sw_cpu", "hw_wdt", "brownout", "wdt",
  // "swdt", "reset_pin", "deepsleep", "unknown".
  const char *reason() const { return _reason; }

private:
  uint32_t _count = 0;
  const char *_reason = "unknown";
};

extern BootReporter bootReporter;

#endif
