// Main Firmware Entry Point
// Fermentation Chamber Control System - ESP32

#include "Config.h"
#include "ControlLogic.h"
#include "HardwareManager.h"
#include "MqttManager.h"
#include "SafetyManager.h"
#include "WebServer.h"
#include <Arduino.h>

// Global component instances
HardwareManager hardware;
ControlLogic control;
SafetyManager safety;
WebServerManager webServer(&hardware, &control, &safety);
MqttManager mqtt(&control, &hardware);

// System state
float currentTemperature = 0.0f;
float currentHumidity = 0.0f;
bool heaterOutput = false;
bool humidifierOutput = false;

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

  DEBUG_PRINTLN("\n========================================");
  DEBUG_PRINTLN("  System Ready!");
  DEBUG_PRINTLN("========================================");
  DEBUG_PRINTLN("Web Interface: http://" + webServer.getIPAddress());
  DEBUG_PRINTLN("WebSocket: ws://" + webServer.getIPAddress() + "/ws");
  DEBUG_PRINTLN("MQTT Broker: " + String(MQTT_BROKER_URL));
  DEBUG_PRINTLN("========================================\n");

  // Feed watchdog
  safety.feedWatchdog();
}

void loop() {
  // Feed watchdog to show system is alive
  safety.feedWatchdog();

  // Read sensor
  if (hardware.readSensor(currentTemperature, currentHumidity)) {
    // Sensor read successful

    // Check safety conditions
    if (!safety.checkSafety(currentTemperature, currentHumidity,
                            hardware.isSensorHealthy())) {
      // Safety violation - emergency shutdown
      DEBUG_PRINTLN("SAFETY VIOLATION - All outputs disabled");
      hardware.setHeater(false);
      hardware.setHumidifier(false);
      hardware.setFan(false);

      // Wait for manual reset (could implement auto-recovery logic here)
      delay(5000);
      return;
    }

    // Update control logic
    control.update(currentTemperature, currentHumidity, heaterOutput,
                   humidifierOutput);

    // Apply control outputs (only if not in emergency)
    if (!safety.isEmergencyShutdown()) {
      hardware.setHeater(heaterOutput);
      hardware.setHumidifier(humidifierOutput);

      // Fan control: turn on when heater or humidifier is active
      bool fanOutput = heaterOutput || humidifierOutput;
      hardware.setFan(fanOutput);

      // Update heater runtime tracking
      safety.updateHeaterRuntime(heaterOutput);
    }

    // Log status periodically (every 10 seconds)
    static unsigned long lastLog = 0;
    if (millis() - lastLog > 10000) {
      DEBUG_PRINTLN("\n--- Status Update ---");
      DEBUG_PRINTF("Temperature: %.1f°C (setpoint: %.1f°C)\n",
                   currentTemperature, control.getTemperatureSetpoint());
      DEBUG_PRINTF("Humidity: %.1f%% (setpoint: %.1f%%)\n", currentHumidity,
                   control.getHumiditySetpoint());
      DEBUG_PRINTF("Heater: %s | Humidifier: %s | Fan: %s\n",
                   heaterOutput ? "ON" : "OFF", humidifierOutput ? "ON" : "OFF",
                   hardware.getFanState() ? "ON" : "OFF");
      DEBUG_PRINTF("Mode: %s\n",
                   control.getMode() == MODE_AUTO ? "AUTO" : "MANUAL");
      DEBUG_PRINTF("Uptime: %lu seconds\n", millis() / 1000);
      DEBUG_PRINTLN("--------------------\n");
      lastLog = millis();
    }
  } else {
    // Sensor read failed - rate limit the error log to avoid spamming
    static unsigned long lastErrorLog = 0;
    if (millis() - lastErrorLog >
        10000) { // Changed to 10s for better visibility during test
      DEBUG_PRINTLN("WARNING: Sensor read failed");
      mqtt.publishLog("error", "SHT40", "Sensor Read Failed");
      lastErrorLog = millis();
    }
  }

  // Update hardware manager (for status LED, etc.)
  hardware.update();

  // Update web server (WebSocket broadcasts)
  webServer.update(currentTemperature, currentHumidity);

  // Update MQTT
  mqtt.update();
  mqtt.publishStatus(currentTemperature, currentHumidity, heaterOutput,
                     humidifierOutput, hardware.getFanState(),
                     control.getMode() == MODE_AUTO ? "auto" : "manual");

  // Small delay to prevent watchdog issues
  delay(10);
}
