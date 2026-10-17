// Wokwi custom chip: Sensirion SHT4x temperature/humidity sensor (I2C 0x44).
#include "wokwi-api.h"
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

#define CMD_MEASURE_HIGH 0xFD
#define CMD_MEASURE_MED 0xF6
#define CMD_MEASURE_LOW 0xE0
#define CMD_READ_SERIAL 0x89
#define CMD_SOFT_RESET 0x94

typedef struct {
  i2c_dev_t i2c;
  uint32_t temperature;
  uint32_t relative_humidity;

  uint8_t command;
  uint8_t read_index;
  uint8_t write_index;
  uint8_t response[6];
} chip_state_t;

static uint8_t crc8(const uint8_t *data, int len) {
  uint8_t crc = 0xFF;
  for (int i = 0; i < len; i++) {
    crc ^= data[i];
    for (int b = 0; b < 8; b++) {
      crc = (crc & 0x80) ? (uint8_t)((crc << 1) ^ 0x31) : (uint8_t)(crc << 1);
    }
  }
  return crc;
}

static void build_response(chip_state_t *chip) {
  if (chip->command == CMD_READ_SERIAL) {
    chip->response[0] = 0x01;
    chip->response[1] = 0x23;
    chip->response[2] = crc8(chip->response, 2);
    chip->response[3] = 0x45;
    chip->response[4] = 0x67;
    chip->response[5] = crc8(chip->response + 3, 2);
    return;
  }

  float t = attr_read_float(chip->temperature);
  float rh = attr_read_float(chip->relative_humidity);
  if (t < -45.0f) t = -45.0f;
  if (t > 130.0f) t = 130.0f;
  if (rh < 0.0f) rh = 0.0f;
  if (rh > 100.0f) rh = 100.0f;

  uint32_t t_ticks = (uint32_t)((t + 45.0f) * 65535.0f / 175.0f) & 0xFFFF;
  uint32_t rh_ticks = (uint32_t)((rh + 6.0f) * 65535.0f / 125.0f) & 0xFFFF;

  chip->response[0] = (uint8_t)(t_ticks >> 8);
  chip->response[1] = (uint8_t)(t_ticks & 0xFF);
  chip->response[2] = crc8(chip->response, 2);
  chip->response[3] = (uint8_t)(rh_ticks >> 8);
  chip->response[4] = (uint8_t)(rh_ticks & 0xFF);
  chip->response[5] = crc8(chip->response + 3, 2);
}

static bool on_i2c_connect(void *user_data, uint32_t address, bool read) {
  chip_state_t *chip = user_data;
  chip->read_index = 0;
  chip->write_index = 0;
  if (read) {
    build_response(chip);
  }
  return true;
}

static bool on_i2c_write(void *user_data, uint8_t data) {
  chip_state_t *chip = user_data;
  if (chip->write_index++ == 0) {
    chip->command = data;
  }
  return true;
}

static uint8_t on_i2c_read(void *user_data) {
  chip_state_t *chip = user_data;
  if (chip->read_index < 6) {
    return chip->response[chip->read_index++];
  }
  return 0xFF;
}

void chip_init(void) {
  chip_state_t *chip = calloc(1, sizeof(chip_state_t));
  chip->command = CMD_MEASURE_HIGH;
  chip->temperature = attr_init_float("temperature", 25.0f);
  chip->relative_humidity = attr_init_float("relativeHumidity", 50.0f);

  const i2c_config_t i2c_config = {
      .address = 0x44,
      .scl = pin_init("SCL", INPUT_PULLUP),
      .sda = pin_init("SDA", INPUT_PULLUP),
      .connect = on_i2c_connect,
      .read = on_i2c_read,
      .write = on_i2c_write,
      .user_data = chip,
  };
  chip->i2c = i2c_init(&i2c_config);
}
