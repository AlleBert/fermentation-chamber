# Wokwi ILI9488 Display Simulation Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Simulare il display TFT ILI9488 480x320 col firmware vero dentro Wokwi, con sensore SHT40 simulato e web UI `npm run dev` sincronizzata.

**Architecture:** Il firmware gira su un ESP32 simulato (`board-esp32-devkit-c-v4`). Due custom chip Wokwi — un display ILI9488 (Framebuffer API, parsing SPI) e un sensore SHT4x (I2C 0x44) — sono cablati sui pin reali. Il web server gira nel firmware e viene raggiunto via Wokwi IoT Gateway (`[[net.forward]]`); la Vite dev server proxya `/api` e `/ws` verso il gateway, così TFT e web UI seguono lo stesso stato.

**Tech Stack:** PlatformIO (ESP32/Arduino), TFT_eSPI 2.5.43, Wokwi custom chips (C → wasm), `wokwi-cli`, Vite/React.

**Riferimento:** `docs/superpowers/specs/2026-10-17-wokwi-ili9488-display-sim-design.md`

---

## Note operative

- **TDD non applicabile**: il codice gira su hardware simulato; la verifica è build + simulazione + log serial + screenshot. Ogni task termina con verifica concreta e commit.
- **Pin reali** (`firmware/include/User_Setup.h`, `Config.h`): SPI `MOSI=23 SCLK=18 CS=5 DC=16 RST=4`; I2C `SDA=21 SCL=22`.
- **Offset filesystem**: `spiffs`/littlefs a `0x310000` (verificato).
- **Segreto**: `WOKWI_CLI_TOKEN` è in env. Mai committarlo, mai stamparlo.

---

## File Structure

- `firmware/include/Config.h` — Modifica: guardie `#ifndef` su WiFi/MQTT.
- `firmware/platformio.ini` — Modifica: nuovo `[env:wokwi]`.
- `firmware/merge_firmware.py` — Crea: merge immagini per Wokwi.
- `firmware/wokwi.toml` — Crea: config Wokwi.
- `firmware/diagram.json` — Crea: circuito simulato.
- `firmware/chips/ili9488.chip.json` — Crea: definizione chip display.
- `firmware/chips/ili9488.chip.c` — Crea: implementazione chip display.
- `firmware/chips/sht4x.chip.json` — Crea: definizione chip sensore.
- `firmware/chips/sht4x.chip.c` — Crea: implementazione chip sensore.
- `webapp/vite.config.ts` — Modifica: proxy target configurabile.
- `webapp/package.json` — Modifica: script `dev:sim`.
- `QUICK_START.md` — Modifica: sezione "Wokwi simulation".

---

## Task 1: Prerequisiti ambiente

**Files:** nessuno (setup macchina).

- [ ] **Step 1: Installare PlatformIO Core in WSL**

Run:
```bash
pipx install platformio || python3 -m pip install --user -U platformio
```
Expected: `platformio` installato.

- [ ] **Step 2: Verificare PlatformIO**

Run:
```bash
pio --version
```
Expected: `PlatformIO Core, version 6.x`

- [ ] **Step 3: Verificare build esistente (baseline)**

Run (in `firmware/`):
```bash
pio run -e esp32dev
```
Expected: `SUCCESS`, e `.pio/build/esp32dev/firmware.bin` presente.

- [ ] **Step 4: Verificare wokwi-cli e token**

Run:
```bash
wokwi-cli --version && test -n "$WOKWI_CLI_TOKEN" && echo "token presente"
```
Expected: versione `0.28.1` e `token presente`.

- [ ] **Step 5: Installare estensione (manuale)**

In VS Code (finestra Remote-WSL sul repo): installare `Wokwi for VS Code` (publisher `wokwi.wokwi-vscode`). Abilitare il **Private IoT Gateway** (F1 → "Wokwi: Enable Private IoT Gateway").

- [ ] **Step 6: Commit**

Nessun file di codice; nessun commit in questo task.

---

## Task 2: Rendi sovrascrivibili WiFi/MQTT in Config.h

**Files:**
- Modify: `firmware/include/Config.h:9-33`

- [ ] **Step 1: Avvolgere le macro WiFi in guardie `#ifndef`**

In `firmware/include/Config.h`, sostituire il blocco WiFi:
```cpp
// ============================================
// WiFi Configuration
// ============================================
#define WIFI_SSID "DOMOTICA"      // Change this
#define WIFI_PASSWORD "123456789" // Change this
#define WIFI_HOSTNAME "fermentation-chamber"
#define WIFI_TIMEOUT_MS 15000
```
con:
```cpp
// ============================================
// WiFi Configuration
// ============================================
#ifndef WIFI_SSID
#define WIFI_SSID "DOMOTICA" // Change this
#endif
#ifndef WIFI_PASSWORD
#define WIFI_PASSWORD "123456789" // Change this
#endif
#ifndef WIFI_HOSTNAME
#define WIFI_HOSTNAME "fermentation-chamber"
#endif
#ifndef WIFI_TIMEOUT_MS
#define WIFI_TIMEOUT_MS 15000
#endif
```

- [ ] **Step 2: Avvolgere le macro MQTT in guardie `#ifndef`**

Sostituire il blocco MQTT:
```cpp
#define MQTT_BROKER_URL "1ff99c1e2dad44d6b696efa58e7cec5f.s1.eu.hivemq.cloud"
#define MQTT_BROKER_PORT 8883
#define MQTT_USERNAME "Elena"
#define MQTT_PASSWORD "Elena290703"
#define DEVICE_ID "chamber-001"
#define MQTT_STATUS_INTERVAL 5000 // ms - Synced with SENSOR_READ_INTERVAL
```
con (guardie solo su URL/porta/credenziali):
```cpp
#ifndef MQTT_BROKER_URL
#define MQTT_BROKER_URL "1ff99c1e2dad44d6b696efa58e7cec5f.s1.eu.hivemq.cloud"
#endif
#ifndef MQTT_BROKER_PORT
#define MQTT_BROKER_PORT 8883
#endif
#ifndef MQTT_USERNAME
#define MQTT_USERNAME "Elena"
#endif
#ifndef MQTT_PASSWORD
#define MQTT_PASSWORD "Elena290703"
#endif
#define DEVICE_ID "chamber-001"
#define MQTT_STATUS_INTERVAL 5000 // ms - Synced with SENSOR_READ_INTERVAL
```

- [ ] **Step 3: Verificare che la produzione compili ancora**

Run (in `firmware/`):
```bash
pio run -e esp32dev
```
Expected: `SUCCESS` (default invariati).

- [ ] **Step 4: Commit**

```bash
git add firmware/include/Config.h
git commit -m "config: make WiFi/MQTT macros overridable via -D"
```

---

## Task 3: Env PlatformIO `wokwi`

**Files:**
- Modify: `firmware/platformio.ini` (append in fondo)

- [ ] **Step 1: Aggiungere l'env `[env:wokwi]`**

Appendere in fondo a `firmware/platformio.ini`:
```ini

; -------------------------------
; Wokwi simulation environment
; -------------------------------
[env:wokwi]
extends = env:esp32dev
build_flags =
    ${env:esp32dev.build_flags}
    -DWOKWI_SIM=1
    -DWIFI_SSID=\"Wokwi-GUEST\"
    -DWIFI_PASSWORD=\"\"
    -DMQTT_BROKER_URL=\"127.0.0.1\"
    -DMQTT_BROKER_PORT=1
extra_scripts = post:merge_firmware.py
```

- [ ] **Step 2: Verificare build (senza merge, prima di Task 4)**

Rimuovere temporaneamente la riga `extra_scripts` se `merge_firmware.py` non esiste ancora, oppure crearlo vuoto:
```bash
touch firmware/merge_firmware.py
```
Run (in `firmware/`):
```bash
pio run -e wokwi
```
Expected: `SUCCESS`; il firmware usa `Wokwi-GUEST`.

- [ ] **Step 3: Commit**

```bash
git add firmware/platformio.ini
git commit -m "build: add wokwi PlatformIO env"
```

---

## Task 4: Script di merge immagini

**Files:**
- Modify: `firmware/merge_firmware.py`

- [ ] **Step 1: Scrivere lo script di merge**

Contenuto completo di `firmware/merge_firmware.py`:
```python
# PlatformIO extra script: merge bootloader + partition table + app (+ littlefs)
# into a single image Wokwi can load: .pio/build/<env>/firmware.merged.bin
Import("env")
from os.path import join, isfile

# Offset of the spiffs/littlefs partition (firmware/partitions_ota.csv -> 0x310000)
FS_OFFSET = "0x310000"


def merge_firmware(source, target, env):
    board = env.BoardConfig()
    build_dir = env.subst("$BUILD_DIR")
    merged = join(build_dir, "firmware.merged.bin")
    esptool = join(
        env.PioPlatform().get_package_dir("tool-esptoolpy"), "esptool.py"
    )
    images = [
        (offset, env.subst(path)) for offset, path in env.get("FLASH_EXTRA_IMAGES", [])
    ]
    images.append((env.subst("$ESP32_APP_OFFSET"), str(target[0])))

    fs_image = join(build_dir, env.subst("$ESP32_FS_IMAGE_NAME") + ".bin")
    if FS_OFFSET and isfile(fs_image):
        images.append((FS_OFFSET, fs_image))

    cmd = [
        '"$PYTHONEXE"',
        '"%s"' % esptool,
        "--chip", board.get("build.mcu", "esp32"),
        "merge_bin", "-o", '"%s"' % merged,
        "--flash_mode", board.get("build.flash_mode", "dio"),
        "--flash_size", board.get("upload.flash_size", "4MB"),
    ]
    for offset, path in images:
        cmd += [offset if isinstance(offset, str) else hex(offset), '"%s"' % path]

    env.Execute(env.VerboseAction(" ".join(cmd), "Merging firmware images into %s" % merged))


env.AddPostAction("$BUILD_DIR/${PROGNAME}.bin", merge_firmware)
```

- [ ] **Step 2: Build filesystem + firmware merge**

Run (in `firmware/`):
```bash
pio run -e wokwi -t buildfs && pio run -e wokwi
```
Expected: `Merging firmware images into .../firmware.merged.bin` e `SUCCESS`.

- [ ] **Step 3: Verificare la partizione littlefs nell'immagine merged**

Run (in `firmware/`):
```bash
python3 - <<'PY'
import struct
data = open('.pio/build/wokwi/firmware.merged.bin','rb').read()
base = 0x9000  # partition table starts at 0x8000; first entry nvs at 0x9000
pt = data[0x8000:0x8000+32*6]
for i in range(6):
    e = pt[i*32:(i+1)*32]
    if struct.unpack('<H', e[0:2])[0] != 0x50AA:
        break
    off, size = struct.unpack('<II', e[4:12])
    label = e[12:28].split(b'\x00')[0].decode()
    print(f"{label:10s} off={off:#x} size={size:#x}")
PY
```
Expected: include `spiffs off=0x310000 size=0xe0000`.

- [ ] **Step 4: Commit**

```bash
git add firmware/merge_firmware.py
git commit -m "build: add Wokwi firmware merge script (fs offset 0x310000)"
```

---

## Task 5: Boot del firmware in Wokwi (board-only)

**Files:**
- Create: `firmware/wokwi.toml`
- Create: `firmware/diagram.json`

- [ ] **Step 1: Creare `firmware/wokwi.toml`**

Contenuto completo (le sezioni `[[chip]]` saranno aggiunte nelle Task 6/7):
```toml
[wokwi]
version = 1
firmware = '.pio/build/wokwi/firmware.merged.bin'
elf = '.pio/build/wokwi/firmware.elf'
```

- [ ] **Step 2: Creare `firmware/diagram.json` (solo board + serial)**

Contenuto completo:
```json
{
  "version": 1,
  "author": "fermentation-chamber",
  "editor": "wokwi",
  "parts": [
    { "type": "board-esp32-devkit-c-v4", "id": "esp", "top": 0, "left": 0, "attrs": {} }
  ],
  "connections": [
    [ "esp:TX", "$serialMonitor:RX", "", [] ],
    [ "esp:RX", "$serialMonitor:TX", "", [] ]
  ],
  "dependencies": {}
}
```

- [ ] **Step 3: Lint del diagram**

Run (in `firmware/`):
```bash
wokwi-cli lint
```
Expected: nessun errore (warnings sui pin GND sono accettabili).

- [ ] **Step 4: Avvio headless e verifica boot**

Run (in `firmware/`):
```bash
wokwi-cli . --timeout 30000 --expect-text "System Ready" --serial-log-file /tmp/wokwi-boot.log
echo "exit=$?"
```
Expected: `exit=0`; in `/tmp/wokwi-boot.log` compaiono `LittleFS mounted successfully` e `System Ready`.

- [ ] **Step 5: Commit**

```bash
git add firmware/wokwi.toml firmware/diagram.json
git commit -m "wokwi: minimal project config + board diagram"
```

---

## Task 6: SPIKE — custom chip display ILI9488

**Files:**
- Create: `firmware/chips/ili9488.chip.json`
- Create: `firmware/chips/ili9488.chip.c`
- Modify: `firmware/wokwi.toml`
- Modify: `firmware/diagram.json`

- [ ] **Step 1: Creare `firmware/chips/ili9488.chip.json`**

```json
{
  "name": "ILI9488 480x320",
  "author": "fermentation-chamber",
  "pins": ["VCC", "GND", "SDI", "SCK", "CS", "DC", "RST"],
  "display": { "width": 480, "height": 320 }
}
```

- [ ] **Step 2: Creare `firmware/chips/ili9488.chip.c`**

```c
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
    chip->addr_buf[chip->param_index++] = b;
    if (chip->param_index == 4) {
      chip->cas_x0 = ((uint16_t)chip->addr_buf[0] << 8) | chip->addr_buf[1];
      chip->cas_x1 = ((uint16_t)chip->addr_buf[2] << 8) | chip->addr_buf[3];
    }
    break;
  case 0x2B: // row address set: YS[15:8] YS[7:0] YE[15:8] YE[7:0]
    chip->addr_buf[chip->param_index++] = b;
    if (chip->param_index == 4) {
      chip->ras_y0 = ((uint16_t)chip->addr_buf[0] << 8) | chip->addr_buf[1];
      chip->ras_y1 = ((uint16_t)chip->addr_buf[2] << 8) | chip->addr_buf[3];
    }
    break;
  case 0x2C: // memory write: 3 bytes/pixel (RGB666) for ILI9488 SPI
    chip->px[chip->px_len++] = b;
    if (chip->px_len == 3) {
      uint8_t r = chip->px[0] << 2;
      uint8_t g = chip->px[1] << 2;
      uint8_t bl = chip->px[2] << 2;
      set_pixel(chip, chip->cur_x, chip->cur_y, r, g, bl);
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
  chip->dc_level = value;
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
```

- [ ] **Step 3: Compilare il chip a wasm**

Run (in `firmware/`):
```bash
wokwi-cli chip compile chips/ili9488.chip.c
ls -la chips/
```
Expected: viene prodotto un `.wasm`. Se il nome non è `ili9488.chip.wasm`, rinominare:
```bash
# es. se prodotto dist/ili9488.chip.wasm -> già corretto
ls chips/*.wasm
```
Il file DEVE chiamarsi `firmware/chips/ili9488.chip.wasm` (stesso basename di `ili9488.chip.json`).

- [ ] **Step 4: Registrare il chip in `firmware/wokwi.toml`**

Contenuto completo aggiornato:
```toml
[wokwi]
version = 1
firmware = '.pio/build/wokwi/firmware.merged.bin'
elf = '.pio/build/wokwi/firmware.elf'

[[chip]]
name = 'ili9488'
binary = 'chips/ili9488.chip.wasm'
```

- [ ] **Step 5: Aggiungere il display al diagram**

Sostituire `firmware/diagram.json` con:
```json
{
  "version": 1,
  "author": "fermentation-chamber",
  "editor": "wokwi",
  "parts": [
    { "type": "board-esp32-devkit-c-v4", "id": "esp", "top": 0, "left": 0, "attrs": {} },
    { "type": "chip-ili9488", "id": "lcd", "top": -150, "left": 260, "attrs": {} }
  ],
  "connections": [
    [ "esp:TX", "$serialMonitor:RX", "", [] ],
    [ "esp:RX", "$serialMonitor:TX", "", [] ],
    [ "lcd:VCC", "esp:3V3", "red", [ "v0" ] ],
    [ "lcd:GND", "esp:GND.1", "black", [ "v0" ] ],
    [ "lcd:SDI", "esp:23", "green", [ "v0" ] ],
    [ "lcd:SCK", "esp:18", "green", [ "v0" ] ],
    [ "lcd:CS", "esp:5", "green", [ "v0" ] ],
    [ "lcd:DC", "esp:16", "green", [ "v0" ] ],
    [ "lcd:RST", "esp:4", "green", [ "v0" ] ]
  ],
  "dependencies": {}
}
```

- [ ] **Step 6: Lint**

Run (in `firmware/`):
```bash
wokwi-cli lint
```
Expected: nessun errore. Se `esp:GND.1` è segnalato, usare il nome GND suggerito dal lint.

- [ ] **Step 7: Verifica render (screenshot headless)**

Run (in `firmware/`):
```bash
wokwi-cli . --timeout 12000 \
  --screenshot-part lcd --screenshot-time 8000 --screenshot-file /tmp/wokwi-lcd.png \
  --serial-log-file /tmp/wokwi-lcd.log
echo "exit=$?"
```
Expected: `exit=0`; `/tmp/wokwi-lcd.png` mostra la boot screen `ELLI'S BAKERY` o la dashboard. In `/tmp/wokwi-lcd.log`: `Display, Touch e Sprite inizializzati.`

- [ ] **Step 8: Correzione colore (se serve)**

Se lo screenshot mostra colori sbagliati (es. tutto blu), il formato non è RGB666. In `chips/ili9488.chip.c` sostituire l'espansione in `handle_data` case `0x2C` con quella corretta, ricompilare (Step 3) e ripetere lo Step 7:
- Se il display usa 16-bit (2 byte/pixel) — cambiare `if (chip->px_len == 3)` in `== 2` e fare: `uint16_t c = (px[0]<<8)|px[1]; r=((c>>11)&0x1F)<<3; g=((c>>5)&0x3F)<<2; b=(c&0x1F)<<3;`
- Se i canali sono in ordine BGR: scambiare `chip->px[0]`/`chip->px[2]`.

Documentare l'esito (e l'eventuale patch a TFT_eSPI) nel commit.

- [ ] **Step 9: Commit**

```bash
git add firmware/chips/ili9488.chip.json firmware/chips/ili9488.chip.c firmware/chips/ili9488.chip.wasm firmware/wokwi.toml firmware/diagram.json
git commit -m "wokwi: ILI9488 custom display chip rendering TFT_eSPI stream"
```

---

## Task 7: Custom chip sensore SHT4x

**Files:**
- Create: `firmware/chips/sht4x.chip.json`
- Create: `firmware/chips/sht4x.chip.c`
- Modify: `firmware/wokwi.toml`
- Modify: `firmware/diagram.json`

- [ ] **Step 1: Creare `firmware/chips/sht4x.chip.json`**

```json
{
  "name": "SHT40 (SHT4x)",
  "author": "fermentation-chamber",
  "pins": ["VCC", "GND", "SDA", "SCL"],
  "controls": [
    { "id": "temperature", "label": "Temperature (C)", "type": "range", "min": -40, "max": 125, "step": 0.1 },
    { "id": "relativeHumidity", "label": "Relative Humidity (%)", "type": "range", "min": 0, "max": 100, "step": 1 }
  ]
}
```

- [ ] **Step 2: Creare `firmware/chips/sht4x.chip.c`**

```c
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
  if (read) {
    build_response(chip);
  }
  return true;
}

static bool on_i2c_write(void *user_data, uint8_t data) {
  chip_state_t *chip = user_data;
  chip->command = data;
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
```

- [ ] **Step 3: Compilare il chip a wasm**

Run (in `firmware/`):
```bash
wokwi-cli chip compile chips/sht4x.chip.c
ls -la chips/sht4x.chip.wasm
```
Expected: `chips/sht4x.chip.wasm` presente.

- [ ] **Step 4: Registrare il chip in `firmware/wokwi.toml`**

Aggiungere in fondo:
```toml

[[chip]]
name = 'sht4x'
binary = 'chips/sht4x.chip.wasm'
```

- [ ] **Step 5: Aggiungere il sensore al diagram**

In `firmware/diagram.json`, aggiungere in `parts`:
```json
    { "type": "chip-sht4x", "id": "sht", "top": 170, "left": 260, "attrs": {} }
```
e in `connections`:
```json
    [ "sht:VCC", "esp:3V3", "red", [ "v0" ] ],
    [ "sht:GND", "esp:GND.2", "black", [ "v0" ] ],
    [ "sht:SDA", "esp:21", "#8f4814", [ "v0" ] ],
    [ "sht:SCL", "esp:22", "red", [ "v0" ] ]
```

- [ ] **Step 5b: Lint**

Run (in `firmware/`):
```bash
wokwi-cli lint
```
Expected: nessun errore.

- [ ] **Step 6: Verifica sensore sano + valori live**

Run (in `firmware/`):
```bash
wokwi-cli . --timeout 20000 --serial-log-file /tmp/wokwi-sensor.log
grep -E "SHT40 sensor initialized|I2C device found at address 0x44|Initial reading" /tmp/wokwi-sensor.log
```
Expected: `I2C device found at address 0x44`, `SHT40 sensor initialized successfully`, `Initial reading: ...`.

- [ ] **Step 7: Commit**

```bash
git add firmware/chips/sht4x.chip.json firmware/chips/sht4x.chip.c firmware/chips/sht4x.chip.wasm firmware/wokwi.toml firmware/diagram.json
git commit -m "wokwi: SHT4x I2C sensor custom chip with interactive controls"
```

---

## Task 8: Sync TFT ↔ web UI

**Files:**
- Modify: `firmware/wokwi.toml`
- Modify: `webapp/vite.config.ts`
- Modify: `webapp/package.json`

- [ ] **Step 1: Abilitare il port-forward in `firmware/wokwi.toml`**

Aggiungere in fondo:
```toml

[[net.forward]]
from = "localhost:8180"
to = "target:80"
```

- [ ] **Step 2: Rendere configurabile il target del proxy**

In `webapp/vite.config.ts`, sostituire il blocco `server`:
```ts
    server: {
        port: 3000,
        proxy: {
            '/api': {
                target: 'http://192.168.1.18',
                changeOrigin: true,
            },
            '/ws': {
                target: 'http://192.168.1.18',
                ws: true,
            },
        },
    },
```
con:
```ts
    server: {
        port: 3000,
        proxy: {
            '/api': {
                target: process.env.VITE_API_TARGET || 'http://192.168.1.18',
                changeOrigin: true,
            },
            '/ws': {
                target: process.env.VITE_API_TARGET || 'http://192.168.1.18',
                ws: true,
            },
        },
    },
```

- [ ] **Step 3: Aggiungere lo script `dev:sim`**

In `webapp/package.json`, dentro `scripts`, aggiungere:
```json
    "dev:sim": "VITE_API_TARGET=http://localhost:8180 vite",
```

- [ ] **Step 4: Avviare simulazione + dev server**

Terminale A (in `firmware/`):
```bash
wokwi-cli . --timeout 0
```
(in alternativa VS Code: F1 → "Wokwi: Start Simulator")

Terminale B:
```bash
cd webapp && npm run dev:sim
```
Expected: Vite su `http://localhost:3000`, proxy `/api` → `localhost:8180`.

- [ ] **Step 5: Verifica sync web → TFT**

Aprire `http://localhost:3000`, cambiare un setpoint. Expected: il valore cambia anche nella dashboard renderizzata nel chip `lcd` in Wokwi.

- [ ] **Step 6: Verifica sync TFT → web**

Nel pannello Wokwi del chip `sht`, muovere lo slider "Temperature". Expected: la temperatura mostrata sul TFT e nella web UI si aggiorna.

- [ ] **Step 7: Commit**

```bash
git add firmware/wokwi.toml webapp/vite.config.ts webapp/package.json
git commit -m "wokwi: enable IoT gateway port-forward + configurable Vite proxy"
```

---

## Task 9: Documentazione

**Files:**
- Modify: `QUICK_START.md`

- [ ] **Step 1: Aggiungere la sezione Wokwi**

Appendere in fondo a `QUICK_START.md`:
```markdown
## Simulazione Wokwi (display 3.5")

Prerequisiti: PlatformIO Core in WSL, estensione "Wokwi for VS Code" (Remote-WSL), Private IoT Gateway abilitato, `WOKWI_CLI_TOKEN` in env.

```bash
cd firmware
pio run -e wokwi -t buildfs && pio run -e wokwi   # build + merge
wokwi-cli . --timeout 0                            # oppure F1 → Wokwi: Start Simulator
```

Web UI sincronizzata col TFT:
```bash
cd webapp && npm run dev:sim
# apri http://localhost:3000
```

Custom chip: `firmware/chips/ili9488.chip.*` (display), `firmware/chips/sht4x.chip.*` (sensore).
Ricompila un chip dopo modifiche: `wokwi-cli chip compile chips/<nome>.chip.c`.
```

- [ ] **Step 2: Commit**

```bash
git add QUICK_START.md
git commit -m "docs: Wokwi display simulation quick start"
```

---

## Self-Review

**Spec coverage:**
- Chip display ILI9488 → Task 6. Chip SHT4x → Task 7. diagram.json → Task 5/6/7. wokwi.toml (+net.forward) → Task 5/6/7/8. platformio env → Task 3. Config.h guards → Task 2. merge_firmware.py → Task 4. Vite proxy → Task 8. Prerequisiti → Task 1. Sync web↔TFT → Task 8.
- Fase 2 (touch XPT2046) → esplicitamente fuori scope, non in questo piano.

**Placeholder scan:** nessun TBD/TODO; ogni step ha codice o comando con output atteso.

**Type/name consistency:** nomi pin chip (`SDI/SCK/CS/DC/RST`, `SDA/SCL`) allineati tra `.chip.json`, `.chip.c` e `diagram.json`; `wokwi.toml` `[[chip]] name` = `ili9488`/`sht4x` → parti `chip-ili9488`/`chip-sht4x`; attributi `temperature`/`relativeHumidity` allineati tra controls e `attr_init_float`; env `wokwi` usato coerentemente in path build e script.

**Nota residua:** l'esattezza del formato colore ILI9488 (RGB666 vs RGB565) è il rischio principale; Task 6 Step 8 lo isola con criteri espliciti di correzione.
