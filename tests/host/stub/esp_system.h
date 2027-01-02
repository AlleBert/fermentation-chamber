// Host stub for esp_system.h: only what BootReporter.cpp needs.
// Tests steer g_stubResetReason to fake each boot cause.
#ifndef STUB_ESP_SYSTEM_H
#define STUB_ESP_SYSTEM_H

typedef enum {
  ESP_OK = 0,
  ESP_RST_UNKNOWN = 0,
  ESP_RST_POWERON = 1,
  ESP_RST_SW = 4,
  ESP_RST_PANIC = 6,
  ESP_RST_INT_WDT = 7,
  ESP_RST_TASK_WDT = 8,
  ESP_RST_WDT = 12,
  ESP_RST_BROWNOUT = 9,
  ESP_RST_DEEPSLEEP = 5
} esp_reset_reason_t;

// Defined in stubs.cpp; default POWERON like a fresh board.
extern esp_reset_reason_t g_stubResetReason;
esp_reset_reason_t esp_reset_reason();

#endif
