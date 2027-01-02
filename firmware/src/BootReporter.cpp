// BootReporter - why did we boot, how many times
// See BootReporter.h for the observability gap this closes.

#include "BootReporter.h"
#include <Preferences.h>
#include <esp_system.h>

BootReporter bootReporter;

void BootReporter::begin() {
  // Latch FIRST: the reason belongs to the reset that ended the last session,
  // and nothing here must be able to overwrite it with itself.
  switch (esp_reset_reason()) {
  case ESP_RST_POWERON:
    _reason = "poweron";
    break;
  case ESP_RST_SW:
    _reason = "sw_cpu"; // ESP.restart(): reboots this firmware chose (OTA, TLS recovery)
    break;
  case ESP_RST_PANIC:
    _reason = "panic";
    break;
  case ESP_RST_INT_WDT:
    _reason = "hw_wdt";
    break;
  case ESP_RST_TASK_WDT:
    _reason = "task_wdt";
    break;
  case ESP_RST_WDT:
    _reason = "wdt";
    break;
  case ESP_RST_BROWNOUT:
    _reason = "brownout"; // the one to fear at a wall outlet
    break;
  case ESP_RST_DEEPSLEEP:
    _reason = "deepsleep";
    break;
  default:
    _reason = "unknown";
    break;
  }

  Preferences prefs;
  // Small dedicated namespace: the journal's "upd" must stay free of unrelated
  // writes, and a corrupt page here must not endanger update recovery state.
  if (prefs.begin("sys", false)) {
    _count = prefs.getUInt("rc", 0) + 1;
    prefs.putUInt("rc", _count);
    prefs.end();
  } else {
    // NVS unreadable is itself the observation worth surfacing: count 0 tells
    // the operator this number is not history, without inventing one.
    _count = 0;
  }
}
