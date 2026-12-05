# 🍞 Fermentation Chamber - Quick Reference

## 📂 Struttura Progetto

```
fermentation-chamber/
├── firmware/          → ESP32 C++ (PlatformIO)
├── webapp/            → React + Vite (TypeScript)
├── shared/            → API contract e types
├── tools/             → Build scripts
└── docs/              → Documentazione completa
```

## 🚀 Quick Start

### 1. Configura WiFi e broker
I valori non vanno nel repository. Riempi `.env` e genera l'header del firmware:

```bash
cp .env.example .env        # Wi-Fi, broker MQTT, token di scrittura
cd webapp && npm run secrets
```

Senza `.env` compilato le credenziali restano stringhe vuote e il dispositivo
non tenta alcuna connessione: `pio run -e esp32dev -t upload` funziona comunque, ma
resta offline. Mantieni privati `.env`, `firmware/include/secrets.h` e ogni
binario compilato con quei valori.

### 2. Build & Deploy
```bash
cd webapp && npm install && npm run build
cd ../tools && node build-and-deploy.js
cd ../firmware && pio run -e esp32dev -t uploadfs && pio run -e esp32dev -t upload
```

### 3. Accedi
Apri browser → `http://<IP_ESP32>` (vedi serial monitor)

## 📡 API Endpoints

| Endpoint | Method | Descrizione |
|----------|--------|-------------|
| `/api/status` | GET | Stato sistema |
| `/api/setpoints` | POST | Aggiorna setpoint |
| `/api/heater` | POST | Controllo serpentina |
| `/api/humidifier` | POST | Controllo atomizzatore |
| `/api/mode` | POST | AUTO/MANUAL |
| `/ws` | WebSocket | Real-time updates |

## 🔌 Hardware

| Componente | Pin ESP32 | Note |
|------------|-----------|------|
| SHT40 SDA | GPIO 21 | I2C |
| SHT40 SCL | GPIO 22 | I2C |
| SSR (Heater) | GPIO 25 | 230V ⚠️ |
| MOSFET (Humidifier) | GPIO 26 | 5V |
| Fan | GPIO 27 | Opzionale |
| Status LED | GPIO 2 | Built-in |

## 📚 Documentazione

- **[README.md](README.md)** - Overview completo
- **[docs/ARCHITECTURE.md](docs/ARCHITECTURE.md)** - Architettura sistema
- **[docs/API.md](docs/API.md)** - API reference
- **[docs/HARDWARE.md](docs/HARDWARE.md)** - Setup hardware
- **[docs/DEPLOYMENT.md](docs/DEPLOYMENT.md)** - Guida deployment

## 🎯 Features

✅ Controllo PID temperatura  
✅ Controllo ON/OFF umidità  
✅ WebSocket real-time (1s)  
✅ Dashboard moderna React  
✅ Modalità AUTO/MANUAL  
✅ Protezioni sicurezza  
✅ Responsive design  

## 🔧 Comandi Utili

```bash
# Webapp development
cd webapp && npm run dev

# Firmware compile
cd firmware && pio run

# Upload firmware
cd firmware && pio run -e esp32dev -t upload

# Serial monitor
cd firmware && pio device monitor

# Full rebuild
cd tools && node build-and-deploy.js
```

## ⚠️ Sicurezza

- ⚡ **230V**: Usa SSR con isolamento ottico
- 🔥 **Thermal protection**: Max 45°C
- ⏱️ **Watchdog**: 30 secondi timeout
- 🛡️ **Runtime limit**: Serpentina max 1 ora continua

## 🆘 Troubleshooting

| Problema | Soluzione |
|----------|-----------|
| WiFi non connette | Verifica SSID/password, usa 2.4GHz |
| Sensore non rilevato | Controlla cavi I2C (SDA/SCL) |
| Web UI non carica | Verifica upload filesystem |
| Serpentina non funziona | Controlla SSR e GPIO 25 |

## 📞 Support

Consulta la documentazione completa in `docs/` per dettagli.

---

**Made with ❤️ for perfect fermentation** 🍞

## Simulazione Wokwi (display 3.5")

Prerequisiti:
- PlatformIO Core in WSL (`pipx install platformio`)
- `wokwi-cli` (testato v0.28.1) con `WOKWI_CLI_TOKEN` presente nell'ambiente
- Per la sync della web UI: estensione "Wokwi for VS Code" in Remote-WSL con **Private IoT Gateway** abilitato (F1 → "Wokwi: Enable Private IoT Gateway")

Build e avvio (da `firmware/`):
```bash
pio run -e wokwi -t buildfs && pio run -e wokwi   # build firmware + littlefs + merge
wokwi-cli . --timeout 0                            # headless (CLI); oppure F1 → "Wokwi: Start Simulator"
```

Il simulatore carica `.pio/build/wokwi/firmware.merged.bin` (prodotta da `merge_firmware.py`). La cartella `.pio/` non è versionata: al primo avvio la build è obbligatoria.

Web UI sincronizzata col TFT (richiede il gateway VS Code attivo):
```bash
cd webapp && npm ci && npm run dev:sim
# apri http://localhost:3000
```
`dev:sim` imposta `VITE_API_TARGET=http://localhost:8180` (port-forward `[[net.forward]]` verso il web server nella sim, porta 80). Il flusso normale `npm run dev` resta puntato a `http://192.168.1.18`.

Custom chip:
- `firmware/chips/ili9488.chip.*` — display ILI9488 480x320
- `firmware/chips/sht4x.chip.*` — sensore SHT4x (controlli temperature/umidità interattivi nel pannello Wokwi)
- Ricompila dopo modifiche: `wokwi-cli chip compile chips/<nome>.chip.c -o chips/<nome>.chip.wasm` (il basename del `.wasm` deve combaciare col `.chip.json`; `wokwi-api.h` è auto-scaricato e gitignored).

Note:
- `wokwi-cli lint` segnala `[unsupported-part]` per `board-esp32-devkit-c-v4`: è un info noto, non un errore.
- Lo screenshot del framebuffer dei custom chip non è disponibile via CLI (`--screenshot-part`); il display si vede nell'editor VS Code.
- Su Linux eseguire `npm ci` in `webapp/` (i binari opzionali di Rollup dipendono dalla piattaforma).
