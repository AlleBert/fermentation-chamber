// Configuration file for Fermentation Chamber ESP32 Firmware
// Pin definitions, WiFi credentials, and system parameters

#ifndef CONFIG_H
#define CONFIG_H

#include <Arduino.h>

// ============================================
// Secrets (git-ignored)
// ============================================
// Real WiFi/MQTT credentials and the API token live in include/secrets.h,
// which is git-ignored and generated from .env by tools/gen-secrets.js
// (cp .env.example .env && npm run secrets). The placeholders below only keep
// the build working when neither secrets.h nor .env exists.
#if __has_include("secrets.h")
#include "secrets.h"
#else
#warning "firmware/include/secrets.h not found - using placeholder credentials (run: npm run secrets)"
#endif

// ============================================
// WiFi Configuration
// ============================================
#ifndef WIFI_SSID
#define WIFI_SSID "REPLACE_ME"
#endif
#ifndef WIFI_PASSWORD
#define WIFI_PASSWORD "REPLACE_ME"
#endif
#ifndef WIFI_HOSTNAME
#define WIFI_HOSTNAME "fermentation-chamber"
#endif
#ifndef WIFI_TIMEOUT_MS
#define WIFI_TIMEOUT_MS 15000
#endif

// ============================================
// Time/NTP Configuration
// ============================================
#define NTP_SERVER "pool.ntp.org"
#define TZ_INFO "CET-1CEST,M3.5.0,M10.5.0/3" // Italy Timezone

#define FIRMWARE_VERSION "1.0.4"

// ============================================
// MQTT Configuration (HiveMQ Cloud)
// ============================================
#ifndef MQTT_BROKER_URL
#define MQTT_BROKER_URL "REPLACE_ME.s1.eu.hivemq.cloud"
#endif
#ifndef MQTT_BROKER_PORT
#define MQTT_BROKER_PORT 8883
#endif
#ifndef MQTT_USERNAME
#define MQTT_USERNAME "REPLACE_ME"
#endif
#ifndef MQTT_PASSWORD
#define MQTT_PASSWORD "REPLACE_ME"
#endif
#define DEVICE_ID "chamber-001"
#define MQTT_STATUS_INTERVAL 5000 // ms - Synced with SENSOR_READ_INTERVAL

// ============================================
// Hardware Pin Definitions
// ============================================
// I2C pins for SHT40 sensor
#define I2C_SDA 21
#define I2C_SCL 22

// Actuator control pins
#define PIN_SSR_HEATER 26           // SSR for 230V heating element
#define PIN_MOSFET_HUMIDIFIER 25    // MOSFET for 5V humidifier
#define HUMIDIFIER_ACTIVE_LOW false // Set to true if module is Active Low

// Status LED (optional)
#define PIN_STATUS_LED 2 // Moved from GPIO2 (used by display DC)

// Display dimensions
#define DISP_WIDTH 480
#define DISP_HEIGHT 320

// ============================================
// Control Parameters
// ============================================
// Temperature control
#define TEMP_SETPOINT_DEFAULT 0.0f // °C
#define TEMP_MIN 15.0f
#define TEMP_MAX 40.0f
#define TEMP_HYSTERESIS 0.5f // °C for ON/OFF control

// Energy Calculation
#define HEATER_METERS 8.0f       // Metri totali serpentina
#define HEATER_W_PER_METER 17.0f // Potenza Watt per metro
#define HEATER_TOTAL_POWER (HEATER_METERS * HEATER_W_PER_METER)
#define ENERGY_COST_KWH 0.25f // Costo medio Euro al kWh

// Humidity control
#define HUMIDITY_SETPOINT_DEFAULT 0.0f // %
#define HUMIDITY_MIN 40.0f
#define HUMIDITY_MAX 90.0f
#define HUMIDITY_HYSTERESIS 3.0f // % for ON/OFF control
#define HUM_PI_KP 5.0f
#define HUM_PI_KI 0.1f

// PID parameters (for temperature control)
#define PID_KP 2.0f
#define PID_KI 0.5f
#define PID_KD 1.0f
#define PID_OUTPUT_MIN 0.0f
#define PID_OUTPUT_MAX 100.0f
#define PID_SAMPLE_TIME 1000 // ms

// ============================================
// PID Autotune Configuration
// ============================================
#define AUTOTUNE_SAMPLE_INTERVAL 5000     // ms - sample every 5 seconds
#define AUTOTUNE_STABILITY_TIME 120000    // ms - 2 minutes stability check
#define AUTOTUNE_STABILITY_THRESHOLD 0.1f // °C - max variation for stability
#define AUTOTUNE_STEP_DELTA 10.0f         // °C - target temperature rise
#define AUTOTUNE_VALIDATION_TIME 900000   // ms - 15 minutes validation
#define AUTOTUNE_MAX_OVERSHOOT 0.5f       // °C - max acceptable overshoot
#define AUTOTUNE_SAFETY_FACTOR 0.7f       // Safety factor for Kp calculation
#define AUTOTUNE_MAX_DURATION 2700000     // ms - 45 minutes max total time
#define AUTOTUNE_LOG_FILE "/autotune_log.csv"

// ============================================
// Safety Parameters
// ============================================
// These are *safety* bounds, not user setpoint bounds (those are TEMP_MIN/MAX
// and HUMIDITY_MIN/MAX above). Exceeding TEMP_SAFETY_MAX latches an emergency
// shutdown; going below TEMP_SAFETY_MIN only logs a warning, because a cold
// chamber must still be able to heat up. Sensor faults are caught separately
// by HardwareManager::isSensorHealthy().
#define TEMP_SAFETY_MAX 45.0f       // Emergency shutdown temperature
#define TEMP_SAFETY_MIN 10.0f       // Warning-only low-temperature threshold
#define SENSOR_ERROR_THRESHOLD 5    // Number of consecutive errors before alarm
#define SENSOR_HEALTH_TIMEOUT 10000 // ms - wait 10s before health alarm
#define WATCHDOG_TIMEOUT_MS 30000   // Software watchdog timeout (legacy, unused)
#define WATCHDOG_TIMEOUT_S 30        // Hardware task watchdog timeout (seconds)
// Emergency escape hatch: set to 0 to skip arming the task watchdog entirely.
// Use it if a blocking library ever trips the watchdog on real hardware; the
// timeout is deliberately generous (30 s) so only a real hang should trip it.
#define ENABLE_TASK_WATCHDOG 1
#define MAX_HEATER_ON_TIME 3600000  // Max continuous heater time (1 hour)

// ============================================
// API authentication
// ============================================
// Shared secret required by every write endpoint (X-Api-Token header) and by
// OTA. Empty string disables the check (development/simulation only).
#ifndef API_TOKEN
#define API_TOKEN ""
#endif

// ============================================
// Timing Parameters
// ============================================
#define SENSOR_READ_INTERVAL 5000     // ms - how often to read sensor
#define CONTROL_UPDATE_INTERVAL 1000  // ms - how often to update control
#define WS_BROADCAST_INTERVAL 1000    // ms - WebSocket update frequency
#define STATUS_LED_BLINK_INTERVAL 500 // ms

// ============================================
// Web Server Configuration
// ============================================
#define WEB_SERVER_PORT 80
#define WS_MAX_CLIENTS 4
#define API_RESPONSE_TIMEOUT 5000 // ms

// ============================================
// System Configuration
// ============================================
#define SERIAL_BAUD_RATE 115200
#define ENABLE_DEBUG_LOGS true // Set to false for production

// Debug logging macro
#if ENABLE_DEBUG_LOGS
#define DEBUG_PRINT(x) Serial.print(x)
#define DEBUG_PRINTLN(x) Serial.println(x)
#define DEBUG_PRINTF(...) Serial.printf(__VA_ARGS__)
#else
#define DEBUG_PRINT(x)
#define DEBUG_PRINTLN(x)
#define DEBUG_PRINTF(fmt, ...)
#endif

#endif // CONFIG_H
