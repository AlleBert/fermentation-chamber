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

### 1. Configura WiFi
```cpp
// firmware/include/Config.h
#define WIFI_SSID "TuoWiFi"
#define WIFI_PASSWORD "TuaPassword"
```

### 2. Build & Deploy
```bash
cd webapp && npm install && npm run build
cd ../tools && node build-and-deploy.js
cd ../firmware && pio run --target uploadfs && pio run --target upload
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
cd firmware && pio run --target upload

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
