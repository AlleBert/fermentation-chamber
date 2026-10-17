# Wokwi ILI9488 Display Simulation — Design

Date: 2026-10-17
Status: Approved (pending spec review)
Scope: Fase 1 (display + sensore, no touch)

## 1. Obiettivo

Simulare il comportamento reale del display TFT 3.5" (ILI9488, 480x320) eseguendo
il **firmware vero** dentro il simulatore Wokwi, con dati live dal sensore SHT40
simulato. La web UI React (`npm run dev`) deve restare **sincronizzata** con il
TFT, perché entrambe sono viste sullo stesso stato del firmware simulato.

Fuori scope (Fase 2): touch XPT2046.

## 2. Contesto verificato

- Display guidato da **TFT_eSPI** (no LVGL): `tft.init()`, `setRotation(1)`,
  `TFT_eSprite`, colori RGB565 — `firmware/src/DisplayManager.cpp`.
- Boot screen in `firmware/src/BootView.cpp`.
- Touch XPT2046 cablato ma non simulato in Fase 1 (`tft.setTouch`/`getTouch`,
  `DisplayManager.cpp:42,160-163,541`).
- Sensore **SHT40** su I2C `0x44` via `Adafruit_SHT4x` (`HardwareManager.cpp:44`).
- Pin reali: SPI `MOSI=23 SCLK=18 CS=5 DC=16 RST=4`, I2C `SDA=21 SCL=22`
  (`firmware/include/User_Setup.h`, `Config.h`).
- Web server su porta 80; WS broadcast ogni `WS_BROADCAST_INTERVAL=1000ms`
  (`Config.h`, `WebSrv.cpp:307`).
- Bridge sync web→broadcast: `api.onSyncRequired` (`firmware/src/main.cpp:95`).
- `WebServerManager::begin()` avvia il server anche se WiFi fallisce
  (`WebSrv.cpp:17-22`).
- Partizione filesystem `spiffs`/littlefs a offset **0x310000**, size 0xE0000
  (verificato da `firmware/.pio/build/esp32dev/partitions.bin`).
- `firmware/include/Config.h` contiene WiFi/MQTT reali hardcoded.
- Env: repo su WSL ext4; **PlatformIO Core assente in WSL**; VS Code presente
  (Windows) ma estensione Wokwi/PlatformIO non nel remote WSL.
- **ILI9488 non è un part ufficiale Wokwi** → serve un custom chip.
- **SHT4x non è un part ufficiale Wokwi** → serve un custom chip.

## 3. Architettura di sincronizzazione

```
npm run dev (Vite :3000)
   │  proxy /api + /ws  →  VITE_API_TARGET (default: http://localhost:8180 in sim)
   ▼
Wokwi IoT Gateway    localhost:8180  →  target:80
   ▼
ESP32 simulato (firmware vero, WiFi Wokwi-GUEST)
   ├─ DisplayManager → chip display ILI9488     (vista TFT)
   └─ WebSrv /api /ws                            (vista web)
        stato condiviso: control / hardware / systemOperational
```

- web → TFT: immediato (il display ridisegna al loop successivo, `main.cpp`).
- TFT → web: entro ~1s (WS broadcast periodico). Il touch non chiama
  `onSyncRequired`, ma il broadcast periodico copre il caso.

## 4. Deliverable (file)

### 4.1 `firmware/chips/ili9488.chip.json` + `firmware/chips/ili9488.chip.c`
Custom chip display con Wokwi **Framebuffer API**. Pin: `VCC GND SDI SCK CS DC RST`.
(`SDI` = MOSI, `SCK` = clock; nomi allineati al `diagram.json`.)
Parsing dello stream SPI di TFT_eSPI:
- DC low = commando, DC high = dato.
- `0x2A` (CASET), `0x2B` (RASET): col/row window.
- `0x2C` (RAMWR): stream pixel nel window.
- `0x36` (MADCTL): rotation.
- `0x3A` (COLMOD): pixel format (atteso 0x66 → 18-bit RGB666).
- `0x11/0x10/0x29/0x28`: sleep/display on/off (no-op o flag).
- Init/gamma/power: accettati e ignorati.
Conversione colore nel formato richiesto dal framebuffer; dimensioni 480x320.
Adattato da riferimento community (progetti Wokwi "esp32 ILI9488",
"framebuffer-chip").

### 4.2 `firmware/chips/sht4x.chip.json` + `firmware/chips/sht4x.chip.c`
Custom chip sensore I2C addr `0x44`. Comandi `0xFD` (high), `0xF6` (med),
`0xE0` (low); risposta 6 byte: `T_MSB T_LSB CRC ; RH_MSB RH_LSB CRC`;
CRC-8 poly `0x31`, init `0xFF`. Conversioni come datasheet
(`t = -45 + 175*raw/65535`, `rh = -6 + 125*raw/65535`).
Controls (chip.json `controls`): slider temperatura (°C) e umidità (%).

### 4.3 `firmware/diagram.json`
- `board-esp32-devkit-c-v4` id `esp` (flashSize default 4MB).
- part `chip-ili9488` id `lcd`; connessioni: `3V3→VCC`, `GND→GND`,
  `esp:23→SDI`, `esp:18→SCK`, `esp:5→CS`, `esp:16→DC`, `esp:4→RST`.
- part `chip-sht4x` id `sht`; connessioni: `3V3→VCC`, `GND→GND`,
  `esp:21→SDA`, `esp:22→SCL`.
- `serialMonitor` abilitato.

### 4.4 `firmware/wokwi.toml`
```toml
[wokwi]
version = 1
firmware = '.pio/build/wokwi/firmware.merged.bin'
elf = '.pio/build/wokwi/firmware.elf'

[[chip]]
name = 'ili9488'
binary = 'chips/ili9488.chip.wasm'

[[chip]]
name = 'sht4x'
binary = 'chips/sht4x.chip.wasm'

[[net.forward]]
from = "localhost:8180"
to = "target:80"
```

### 4.5 `firmware/platformio.ini`
Nuovo env, produzione `[env:esp32dev]` invariata:
```ini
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
MQTT punta a endpoint morto: la simulazione **non** contatta il broker HiveMQ
di produzione.

### 4.6 `firmware/include/Config.h`
Avvolgere in `#ifndef ... #endif` le macro da sovrascrivere via `-D`:
`WIFI_SSID`, `WIFI_PASSWORD`, `WIFI_HOSTNAME`, `MQTT_BROKER_URL`,
`MQTT_BROKER_PORT`, `MQTT_USERNAME`, `MQTT_PASSWORD`. Default invariati
(nessun impatto produzione).

### 4.7 `firmware/merge_firmware.py`
Script post-build Wokwi: merge bootloader + partizioni + app + filesystem in
`.pio/build/wokwi/firmware.merged.bin`. `FS_OFFSET = "0x310000"`. Includere il
filesystem solo se `littlefs.bin` esiste (prodotto da `-t buildfs`).

### 4.8 `webapp/vite.config.ts`
- Proxy `/api` e `/ws` con target `process.env.VITE_API_TARGET || 'http://192.168.1.18'`.
- Script `dev:sim`: `VITE_API_TARGET=http://localhost:8180 vite`.
- Default produzione invariato.

### 4.9 `.gitignore` / artefatti
- Committare: chip `.c`/`.json` e `.wasm` (per funzionare senza toolchain),
  `wokwi.toml`, `diagram.json`, `merge_firmware.py`.
- Non committare: `WOKWI_CLI_TOKEN`, `.pio/` (già ignorato).

## 5. Flusso di build e run

```bash
# 1. build filesystem web UI (per la copia servita dall'ESP32)
pio run -e wokwi -t buildfs
# 2. build firmware + merge automatico
pio run -e wokwi
# 3. VS Code: F1 → "Wokwi: Start Simulator"
# 4. web UI sincronizzata
VITE_API_TARGET=http://localhost:8180 npm run dev   # o: npm run dev:sim
```

## 6. Verifica

1. `wokwi-cli lint` sul `diagram.json` → nessun errore.
2. Spike colore: test minimo `fillScreen` + `setRotation` renderizzato dal
   firmware reale nel chip.
3. Boot screen (`ELLI'S BAKERY`) e dashboard con valori che cambiano muovendo
   gli slider del chip SHT4x.
4. Serial: `LittleFS mounted successfully`, `SHT40 sensor initialized successfully`,
   `Web server started successfully`.
5. Sync web↔TFT: cambiare setpoint/modo da `localhost:3000` → appare sul TFT;
   toggle ON/OFF dal TFT → appare sul web entro ~1s.

## 7. Rischi e mitigazioni

- **Compatibilita TFT_eSPI 2.5.43 ↔ chip ILI9488** (formato colore RGB666,
  init, timing). Spike blocca-progetto in Fase 1. Mitigazione: adattare
  riferimento community verificato; se necessario, patch mirate a TFT_eSPI.
- **Ordine build**: il merge include il filesystem solo se `littlefs.bin`
  esiste → eseguire `-t buildfs` prima del build finale.
- **Sicurezza**: `Config.h` contiene WiFi/MQTT reali committati. Fuori scope,
  ma consigliato spostarli in `Secrets.h` git-ignored (follow-up separato).

## 8. Prerequisiti ambiente

- Installare PlatformIO Core in WSL (assente).
- Installare Wokwi for VS Code nel remote WSL.
- Abilitare il Private IoT Gateway (bundled nell'estensione VS Code).
- `WOKWI_CLI_TOKEN` già presente in env (non committare).

## 9. Fase 2 (follow-up)

- `firmware/chips/xpt2046.chip.{json,c}`: touch → pulsanti ON/OFF e setpoint
  interattivi nel pannello Wokwi.
