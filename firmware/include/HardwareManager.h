// Hardware Manager - Interface for sensors and actuators
// Handles SHT40 sensor, SSR, MOSFET, and fan control

#ifndef HARDWARE_MANAGER_H
#define HARDWARE_MANAGER_H

#include "Config.h"
#include <Adafruit_SHT4x.h>
#include <Arduino.h>
#include <Wire.h>

// Check if hardware simulator is available (will be deleted in production)
#if __has_include("HardwareSimulator.h")
#define SIMULATOR_AVAILABLE
#include "HardwareSimulator.h"
#endif

class HardwareManager {
public:
  HardwareManager();

  // Initialization
  bool begin();

  // Sensor reading
  bool readSensor(float &temperature, float &humidity);
  bool isSensorHealthy();
  // Clears the read rate-limiter after a long blocking operation so the next
  // read is not refused. It never marks the sensor healthy: only a successful
  // read does that.
  void refreshHealthCheck();

  // Actuator control
  void setHeater(bool state);
  void setHumidifier(bool state);

  // Status queries
  bool getHeaterState();
  bool getHumidifierState();

  // Last successful sensor reading (cached, rate-limit safe for status/API)
  float getLastTemperature() const;
  float getLastHumidity() const;

  // Error handling
  uint8_t getErrorCount();
  void resetErrorCount();

  // Update method (call in loop)
  void update();

private:
  Adafruit_SHT4x sht4;

#ifdef SIMULATOR_AVAILABLE
  HardwareSimulator simulator;
  bool usingSimulator;
#endif

  // Actuator states
  bool heaterState;
  bool humidifierState;

  // Error tracking
  uint8_t sensorErrorCount;
  unsigned long lastSuccessfulRead;

  // Timing
  unsigned long lastSensorRead;

  // Last successful reading cache
  float lastTemperature;
  float lastHumidity;

  // Helper methods
  void initPins();
  bool validateReading(float temp, float humidity);
};

#endif // HARDWARE_MANAGER_H
