// Wokwi custom chip: ILI9488 480x320 SPI TFT controller (display-only).
// Parses the TFT_eSPI command/data stream and renders into a Wokwi framebuffer.
#include "wokwi-api.h"
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

#define WIDTH 480
#define HEIGHT 320
#define RX_SIZE 1024

typedef struct {
  buffer_t fb;
  spi_dev_t spi;
  pin_t cs;
  pin_t dc;

  volatile uint32_t dc_level; // HIGH = data, LOW = command

  uint8_t cmd;
  uint32_t param_index;
  uint8_t addr_buf[4];

  uint16_t cas_x0, cas_x1;
  uint16_t ras_y0, ras_y1;
  uint16_t cur_x, cur_y;

  uint8_t px[3];
  uint32_t px_len;

  uint8_t rx[RX_SIZE];
} chip_state_t;

static void set_pixel(chip_state_t *chip, uint16_t x, uint16_t y, uint8_t r,
                      uint8_t g, uint8_t b) {
  if (x >= WIDTH || y >= HEIGHT)
    return;
  uint8_t rgba[4] = {r, g, b, 0xFF};
  buffer_write(chip->fb, (uint32_t)(y * WIDTH + x) * 4, rgba, 4);
}

static void begin_command(chip_state_t *chip, uint8_t cmd) {
  chip->cmd = cmd;
  chip->param_index = 0;
  if (cmd == 0x2C) { // memory write
    chip->cur_x = chip->cas_x0;
    chip->cur_y = chip->ras_y0;
    chip->px_len = 0;
  }
}

static void handle_data(chip_state_t *chip, uint8_t b) {
  switch (chip->cmd) {
  case 0x2A: // column address set: XS[15:8] XS[7:0] XE[15:8] XE[7:0]
    if (chip->param_index < 4) {
      chip->addr_buf[chip->param_index] = b;
    }
    chip->param_index++;
    if (chip->param_index == 4) {
      chip->cas_x0 = ((uint16_t)chip->addr_buf[0] << 8) | chip->addr_buf[1];
      chip->cas_x1 = ((uint16_t)chip->addr_buf[2] << 8) | chip->addr_buf[3];
    }
    break;
  case 0x2B: // row address set: YS[15:8] YS[7:0] YE[15:8] YE[7:0]
    if (chip->param_index < 4) {
      chip->addr_buf[chip->param_index] = b;
    }
    chip->param_index++;
    if (chip->param_index == 4) {
      chip->ras_y0 = ((uint16_t)chip->addr_buf[0] << 8) | chip->addr_buf[1];
      chip->ras_y1 = ((uint16_t)chip->addr_buf[2] << 8) | chip->addr_buf[3];
    }
    break;
  case 0x2C: // memory write: 3 bytes/pixel (18-bit RGB) for ILI9488 SPI.
    // TFT_eSPI sends MSB-aligned 8-bit channels, so pass bytes through as-is.
    chip->px[chip->px_len++] = b;
    if (chip->px_len == 3) {
      set_pixel(chip, chip->cur_x, chip->cur_y, chip->px[0], chip->px[1],
                chip->px[2]);
      chip->cur_x++;
      if (chip->cur_x > chip->cas_x1) {
        chip->cur_x = chip->cas_x0;
        chip->cur_y++;
      }
      if (chip->cur_y > chip->ras_y1) {
        chip->cur_x = chip->cas_x0;
        chip->cur_y = chip->ras_y0;
      }
      chip->px_len = 0;
    }
    break;
  default:
    // other commands carry parameters; ignored for rendering
    break;
  }
}

static void spi_done(void *user_data, uint8_t *buffer, uint32_t count) {
  chip_state_t *chip = user_data;
  if (count == 0) {
    return; // flush from spi_stop with no pending data
  }
  bool is_data = (chip->dc_level == HIGH);
  for (uint32_t i = 0; i < count; i++) {
    if (is_data) {
      handle_data(chip, buffer[i]);
    } else {
      begin_command(chip, buffer[i]);
    }
  }
  if (pin_read(chip->cs) == LOW) {
    spi_start(chip->spi, chip->rx, sizeof(chip->rx));
  }
}

static void on_cs_change(void *user_data, pin_t pin, uint32_t value) {
  chip_state_t *chip = user_data;
  if (value == LOW) {
    spi_start(chip->spi, chip->rx, sizeof(chip->rx));
  } else {
    spi_stop(chip->spi);
  }
}

static void on_dc_change(void *user_data, pin_t pin, uint32_t value) {
  chip_state_t *chip = user_data;
  if (chip->dc_level != value) {
    // Flush the bytes clocked under the previous DC level before switching, so
    // spi_done can classify them as command or data correctly.
    spi_stop(chip->spi);
    chip->dc_level = value;
    if (pin_read(chip->cs) == LOW) {
      spi_start(chip->spi, chip->rx, sizeof(chip->rx));
    }
  }
}

void chip_init(void) {
  chip_state_t *chip = calloc(1, sizeof(chip_state_t));
  chip->cas_x0 = 0;
  chip->cas_x1 = WIDTH - 1;
  chip->ras_y0 = 0;
  chip->ras_y1 = HEIGHT - 1;
  chip->dc_level = LOW;

  uint32_t w = WIDTH, h = HEIGHT;
  chip->fb = framebuffer_init(&w, &h);

  chip->cs = pin_init("CS", INPUT);
  chip->dc = pin_init("DC", INPUT);

  const pin_watch_config_t cs_watch = {
      .edge = BOTH, .pin_change = on_cs_change, .user_data = chip};
  pin_watch(chip->cs, &cs_watch);

  const pin_watch_config_t dc_watch = {
      .edge = BOTH, .pin_change = on_dc_change, .user_data = chip};
  pin_watch(chip->dc, &dc_watch);

  const spi_config_t spi_config = {
      .sck = pin_init("SCK", INPUT),
      .mosi = pin_init("SDI", INPUT),
      .miso = NO_PIN,
      .mode = 0,
      .done = spi_done,
      .user_data = chip,
  };
  chip->spi = spi_init(&spi_config);
}
