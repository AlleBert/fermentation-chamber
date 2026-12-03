// Hardware Manager Implementation
// Manages SHT40 sensor and actuator control

#include "HardwareManager.h"

HardwareManager::HardwareManager()
    : heaterState(false), humidifierState(false), sensorErrorCount(0),
      lastSuccessfulRead(0), lastSensorRead(0), lastTemperature(0.0f),
      lastHumidity(0.0f)
#ifdef SIMULATOR_AVAILABLE
      ,
      usingSimulator(false)
#endif
{
}

bool HardwareManager::begin() {
  DEBUG_PRINTLN("Initializing Hardware Manager...");

  // Initialize I2C
  Wire.begin(I2C_SDA, I2C_SCL);

  // I2C Scanner (debug only)
  DEBUG_PRINTLN("Scanning I2C bus...");
  byte devicesFound = 0;
  for (byte address = 1; address < 127; address++) {
    Wire.beginTransmission(address);
    byte error = Wire.endTransmission();
    if (error == 0) {
      DEBUG_PRINTF("I2C device found at address 0x%02X\n", address);
      devicesFound++;
    }
  }
  if (devicesFound == 0) {
    DEBUG_PRINTLN("No I2C devices found!");
  } else {
    DEBUG_PRINTF("Found %d I2C device(s)\n", devicesFound);
  }
  DEBUG_PRINTLN("Expected: SHT40 at 0x44\n");

  // Initialize pins
  initPins();

  // Try to initialize SHT40 sensor
  if (!sht4.begin()) {
    DEBUG_PRINTLN("ERROR: Could not find SHT40 sensor!");

#ifdef SIMULATOR_AVAILABLE
    // Fall back to simulator
    DEBUG_PRINTLN("Attempting to use hardware simulator...");
    if (simulator.begin()) {
      usingSimulator = true;
      DEBUG_PRINTLN("✓ Hardware simulator initialized successfully");
      return true;
    }
#endif

    DEBUG_PRINTLN("FATAL: No hardware available (real or simulated)");
    return false;
  }

  // Configure SHT40
  sht4.setPrecision(SHT4X_HIGH_PRECISION);
  sht4.setHeater(SHT4X_NO_HEATER);

  DEBUG_PRINTLN("SHT40 sensor initialized successfully");

#ifdef SIMULATOR_AVAILABLE
  usingSimulator = false;
#endif

  // Test read
  float temp, hum;
  if (readSensor(temp, hum)) {
    DEBUG_PRINTF("Initial reading: %.1f°C, %.1f%%\n", temp, hum);
    return true;
  }

  DEBUG_PRINTLN("WARNING: Initial sensor read failed");
  return false;
}

void HardwareManager::initPins() {
  // Configure actuator pins as outputs
  pinMode(PIN_SSR_HEATER, OUTPUT);
  pinMode(PIN_MOSFET_HUMIDIFIER, OUTPUT);
  pinMode(PIN_STATUS_LED, OUTPUT);

  // Ensure all actuators start OFF
  digitalWrite(PIN_SSR_HEATER, LOW);

#if HUMIDIFIER_ACTIVE_LOW
  digitalWrite(PIN_MOSFET_HUMIDIFIER, HIGH); // OFF for Active Low
#else
  digitalWrite(PIN_MOSFET_HUMIDIFIER, LOW); // OFF for Active High
#endif

  digitalWrite(PIN_STATUS_LED, LOW);

  DEBUG_PRINTLN("Hardware pins initialized");
}

bool HardwareManager::readSensor(float &temperature, float &humidity) {
  // Rate limiting (bypass on first read)
  if (lastSensorRead != 0 && millis() - lastSensorRead < SENSOR_READ_INTERVAL) {
    return false;
  }
  lastSensorRead = millis();

  float newTemperature = 0.0f;
  float newHumidity = 0.0f;

#ifdef SIMULATOR_AVAILABLE
  // Use simulator if active
  if (usingSimulator) {
    if (!simulator.readSensor(newTemperature, newHumidity)) {
      return false;
    }
  } else {
#endif
    // Read real sensor. The library returns false on a bus or CRC error and
    // leaves both events untouched, so reading them regardless validated
    // whatever happened to be on the stack. Zero them and honour the result:
    // a failed transfer is a failed read, never an in-range 0/0 reading.
    sensors_event_t humidityEvent = {}, tempEvent = {};
    if (!sht4.getEvent(&humidityEvent, &tempEvent)) {
      sensorErrorCount++;
      DEBUG_PRINTLN("SHT40 read failed (I2C or CRC error)");
      return false;
    }

    newTemperature = tempEvent.temperature;
    newHumidity = humidityEvent.relative_humidity;
#ifdef SIMULATOR_AVAILABLE
  }
#endif

  // Validate before touching the cached values or the caller's variables: a
  // failed read must never overwrite the last good measurement.
  if (!validateReading(newTemperature, newHumidity)) {
    sensorErrorCount++;
    DEBUG_PRINTF("Invalid sensor reading: %.1f°C, %.1f%% (errors: %d)\n",
                 newTemperature, newHumidity, sensorErrorCount);
    return false;
  }

  // Successful read
  sensorErrorCount = 0;
  lastSuccessfulRead = millis();
  lastTemperature = newTemperature;
  lastHumidity = newHumidity;
  temperature = newTemperature;
  humidity = newHumidity;

  return true;
}

bool HardwareManager::validateReading(float temp, float humidity) {
  // Check for NaN or unrealistic values
  if (isnan(temp) || isnan(humidity)) {
    return false;
  }

  // Temperature range check (-40 to 125°C for SHT40)
  if (temp < -40.0f || temp > 125.0f) {
    return false;
  }

  // Humidity range check (0-100%)
  if (humidity < 0.0f || humidity > 100.0f) {
    return false;
  }

  return true;
}

bool HardwareManager::isSensorHealthy() {
  // No successful read yet: there is no measurement to act on. Without this the
  // control loop reads the 0.0 °C placeholder and refuses to heat.
  if (lastSuccessfulRead == 0) {
    return false;
  }

  // Check if we've had too many consecutive errors
  if (sensorErrorCount >= SENSOR_ERROR_THRESHOLD) {
    return false;
  }

  // Check if we've had a successful read recently
  if (millis() - lastSuccessfulRead > SENSOR_HEALTH_TIMEOUT) {
    return false;
  }

  return true;
}

void HardwareManager::refreshHealthCheck() {
  // Called after a long blocking operation (such as the WiFi connection) so
  // the next read is not refused by the rate limiter. It must NOT touch
  // lastSuccessfulRead: that would report a healthy sensor with no measurement
  // behind it, which is exactly what isSensorHealthy() exists to prevent. If
  // the next read succeeds, health follows from the read itself.
  lastSensorRead = 0;
  DEBUG_PRINTLN("Sensor read timer refreshed; health still requires a read");
}

void HardwareManager::setHeater(bool state) {
  if (heaterState != state) {
    heaterState = state;
    digitalWrite(PIN_SSR_HEATER, state ? HIGH : LOW);
    DEBUG_PRINTF("Heater: %s\n", state ? "ON" : "OFF");
  }
}

void HardwareManager::setHumidifier(bool state) {
  if (humidifierState != state) {
    humidifierState = state;
#if HUMIDIFIER_ACTIVE_LOW
    digitalWrite(PIN_MOSFET_HUMIDIFIER, state ? LOW : HIGH);
#else
    digitalWrite(PIN_MOSFET_HUMIDIFIER, state ? HIGH : LOW);
#endif
    DEBUG_PRINTF("Humidifier: %s\n", state ? "ON" : "OFF");
  }
}

bool HardwareManager::getHeaterState() { return heaterState; }

bool HardwareManager::getHumidifierState() { return humidifierState; }

float HardwareManager::getLastTemperature() const { return lastTemperature; }

float HardwareManager::getLastHumidity() const { return lastHumidity; }

uint8_t HardwareManager::getErrorCount() { return sensorErrorCount; }

void HardwareManager::resetErrorCount() { sensorErrorCount = 0; }

void HardwareManager::update() {
  // Blink status LED to show system is alive
  static unsigned long lastBlink = 0;
  if (millis() - lastBlink > STATUS_LED_BLINK_INTERVAL) {
    digitalWrite(PIN_STATUS_LED, !digitalRead(PIN_STATUS_LED));
    lastBlink = millis();
  }

#ifdef SIMULATOR_AVAILABLE
  // Update simulator with current actuator states
  if (usingSimulator) {
    simulator.update(heaterState, humidifierState);
  }
#endif
}
