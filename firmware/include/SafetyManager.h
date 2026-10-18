// Safety Manager - Watchdog and thermal protection
// Monitors system health and prevents dangerous conditions

#ifndef SAFETY_MANAGER_H
#define SAFETY_MANAGER_H

#include "Config.h"
#include <Arduino.h>

class SafetyManager {
public:
  SafetyManager();

  // Initialization
  void begin();

  // Safety checks (call regularly)
  bool checkSafety(float temperature, float humidity, bool sensorHealthy);

  // Emergency shutdown
  void emergencyShutdown();
  bool isEmergencyShutdown();
  void resetEmergency();

  // Heater runtime tracking
  void updateHeaterRuntime(bool heaterState);
  bool isHeaterRuntimeExceeded();
  bool isHumidifierRuntimeExceeded();
  unsigned long getHeaterOnTime() { return heaterOnTime; }
  unsigned long getHumidifierOnTime() { return humidifierOnTime; }
  void resetHeaterRuntime() {
    heaterOnTime = 0;
    heaterStartTime = millis();
  }
  void updateHumidifierRuntime(bool humidifierState);
  void resetHumidifierRuntime() {
    humidifierOnTime = 0;
    humidifierStartTime = millis();
  }

  // Watchdog is handled by the ESP32 task watchdog in main.cpp. The previous
  // software watchdog was fed unconditionally every loop and could never fire.

  // Error reporting
  String getLastError();
  uint8_t getErrorCount();

private:
  // Emergency state
  bool emergencyState;
  String lastError;
  uint8_t errorCount;

  // Heater runtime tracking
  unsigned long heaterOnTime;
  unsigned long heaterStartTime;
  bool lastHeaterState;

  // Humidifier runtime tracking
  unsigned long humidifierOnTime;
  unsigned long humidifierStartTime;
  bool lastHumidifierState;

  // Helper methods
  bool checkTemperatureSafety(float temp);
  bool checkSensorHealth(bool healthy);
};

#endif // SAFETY_MANAGER_H
