// Main Firmware Entry Point
// Fermentation Chamber Control System - ESP32

#include "APIHandler.h"
#include "Config.h"
#include "ControlLogic.h"
#include "DisplayManager.h"
#include "HardwareManager.h"
#include "MqttManager.h"
#include "NetworkManager.h"
#include "SafetyManager.h"
#include "WebSrv.h"
#include <Arduino.h>

// Global component instances
HardwareManager hardware;
ControlLogic control;
SafetyManager safety;
NetworkManager network;
APIHandler api(&hardware, &control, &safety);
WebServerManager webServer(&network, &api);
MqttManager mqtt(&control, &hardware);
DisplayManager display;

// System state
float currentTemperature = 0.0f;
float currentHumidity = 0.0f;
bool heaterOutput = false;
bool humidifierOutput = false;
bool systemOperational = false;

void setup() {
  // Initialize serial communication
  Serial.begin(SERIAL_BAUD_RATE);
  delay(1000);

  DEBUG_PRINTLN("\n\n========================================");
  DEBUG_PRINTLN("  Fermentation Chamber Control System");
  DEBUG_PRINTLN("  ESP32 Firmware v1.0");
  DEBUG_PRINTLN("========================================\n");

  // Initialize hardware
  DEBUG_PRINTLN("Step 1/5: Initializing hardware...");
  if (!hardware.begin()) {
    DEBUG_PRINTLN(
        "WARNING: Hardware initialization failed! (Continuing anyway)");
    // DEBUG_PRINTLN("Check sensor connections and restart.");
    // while (1) {
    //   delay(1000);
    // }
  }

  // Initialize control logic
  DEBUG_PRINTLN("Step 2/5: Initializing control logic...");
  control.begin();

  // Initialize safety manager
  DEBUG_PRINTLN("Step 3/5: Initializing safety manager...");
  safety.begin();

  // Initialize web server
  DEBUG_PRINTLN("Step 4/5: Initializing web server...");
  if (!webServer.begin()) {
    DEBUG_PRINTLN("WARNING: Web server initialization failed!");
    DEBUG_PRINTLN("System will continue without web interface.");
  }

  // Initialize MQTT
  DEBUG_PRINTLN("Step 5/5: Initializing MQTT...");
  mqtt.begin();

  // Initialize Display
  display.begin();

  DEBUG_PRINTLN("\n========================================");
  DEBUG_PRINTLN("  System Ready (Waiting for first sensor read)...");
  DEBUG_PRINTLN("========================================\n");

  // Initial read is done in Step 1/5, but we wait for loop to confirm stability
  // Feed watchdog
  safety.feedWatchdog();
}

void loop() {

  // Feed watchdog to show system is alive
  safety.feedWatchdog();

  // 1. Update Hardware Manager (LED blink, etc)
  hardware.update();

  // 2. Read sensor directly (has internal rate limiting)
  bool newReading = hardware.readSensor(currentTemperature, currentHumidity);

  // 3. Process safety and control logic
  // We run this every loop (ControlLogic has internal 2s rate limiting)
  // but only if the sensor is healthy and the system is operational.
  if (systemOperational && hardware.isSensorHealthy()) {
    // Check safety conditions (manager will trigger emergency if needed)
    bool safetyOk =
        safety.checkSafety(currentTemperature, currentHumidity, true);

    // Only process control logic and apply hardware outputs if safety is OK
    if (safetyOk && !safety.isEmergencyShutdown()) {
      // Update control logic (internally rate-limited to 2s)
      control.update(currentTemperature, currentHumidity, heaterOutput,
                     humidifierOutput);

      // Apply control outputs
      hardware.setHeater(heaterOutput);
      hardware.setHumidifier(humidifierOutput);
      safety.updateHeaterRuntime(heaterOutput);
    } else {
      // Safety violation or emergency state - force all hardware OFF
      hardware.setHeater(false);
      hardware.setHumidifier(false);
      safety.updateHeaterRuntime(false);

      static unsigned long lastInhibitLog = 0;
      if (millis() - lastInhibitLog > 10000) {
        DEBUG_PRINTLN("SAFETY INHIBIT: All hardware outputs forced OFF");
        lastInhibitLog = millis();
      }
    }

    // Log status periodically (every 10 seconds)
    static unsigned long lastLog = 0;
    if (millis() - lastLog > 10000) {
      DEBUG_PRINTLN("\n--- Status Update ---");
      DEBUG_PRINTF("Temp: %.1f°C (Target: %.1f) | Hum: %.1f%% (Target: %.1f)\n",
                   currentTemperature, control.getTemperatureSetpoint(),
                   currentHumidity, control.getHumiditySetpoint());
      DEBUG_PRINTF("Heater: %s | Humidifier: %s\n", heaterOutput ? "ON" : "OFF",
                   humidifierOutput ? "ON" : "OFF");
      DEBUG_PRINTF("Mode: %s | Uptime: %lu s\n",
                   control.getMode() == MODE_AUTO ? "AUTO" : "MANUAL",
                   millis() / 1000);
      DEBUG_PRINTLN("--------------------\n");
      lastLog = millis();
    }
  } else if (systemOperational && !hardware.isSensorHealthy()) {
    // Sensor hardware communication failure - safely force outputs OFF
    hardware.setHeater(false);
    hardware.setHumidifier(false);
    safety.updateHeaterRuntime(false);

    static unsigned long lastErrorLog = 0;
    if (millis() - lastErrorLog > 10000) {
      DEBUG_PRINTLN(
          "ERROR: Sensor hardware communication failed or timed out.");
      mqtt.publishLog("error", "SHT40", "Errore di comunicazione hardware");
      lastErrorLog = millis();
    }
  } else if (!systemOperational && newReading) {
    // First successful reading after setup - enable operational mode
    systemOperational = true;
    hardware.refreshHealthCheck();
    DEBUG_PRINTLN("System Transition: Operational mode enabled.");
  }

  // 4. Update Web Server, MQTT & Display
  webServer.update(currentTemperature, currentHumidity);

  // Feed real-time data to display
  display.setData(currentTemperature, currentHumidity,
                  control.getTemperatureSetpoint(),
                  control.getHumiditySetpoint(), heaterOutput, humidifierOutput,
                  systemOperational, network.isConnected(),
                  control.getMode() == MODE_AUTO ? "auto" : "manual");

  // Update Display & Touch
  display.update();

  // Update MQTT
  mqtt.update();
  mqtt.publishStatus(currentTemperature, currentHumidity, heaterOutput,
                     humidifierOutput,
                     control.getMode() == MODE_AUTO ? "auto" : "manual");

  // Small delay to prevent watchdog issues
  delay(10);
}

// Global testing mode state
