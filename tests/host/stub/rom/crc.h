// Host stub of ESP32's rom/crc.h. crc32_le uses the standard reflected
// polynomial 0xEDB88320, same as the ROM implementation, so CRC values computed
// here match the ones stored on the device: a NVS blob written by the firmware
// can be validated by the tests and vice versa.
#ifndef TEST_HOST_ROM_CRC_H
#define TEST_HOST_ROM_CRC_H

#include <cstddef>
#include <cstdint>

inline uint32_t crc32_le(uint32_t crc, const uint8_t *buf, size_t len) {
  crc = ~crc;
  for (size_t i = 0; i < len; i++) {
    crc ^= buf[i];
    for (int k = 0; k < 8; k++)
      crc = (crc & 1) ? (crc >> 1) ^ 0xEDB88320u : crc >> 1;
  }
  return ~crc;
}

#endif // TEST_HOST_ROM_CRC_H
