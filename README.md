# Fermentation Chamber Control System

A complete full-stack ESP32-based fermentation chamber control system with real-time monitoring, PID temperature/humidity control, and a modern web interface.

## 🌟 Features

- **Real-time Monitoring**: live updates over the device WebSocket (UI served by the controller) or MQTT (cloud UI), 1 second interval
- **Precise Control**: PID temperature control and ON/OFF humidity control
- **Safety Features**: ESP32 task watchdog, thermal runaway protection, actuator runtime limits, sensor health detection, token-protected commands
- **Modern Web UI**: Responsive React-based interface with live charts
- **Auto/Manual Modes**: Automatic control or manual device operation
- **Remote Access**: open the device UI from any device on your network (REST + WebSocket), or from the cloud UI over MQTT; commands require the API token (LAN) or broker credentials (cloud)

## 🏗️ System Architecture

```
┌─────────────┐
│   Browser   │ ← Web UI (React + Vite)
└──────┬──────┘
       │ HTTP/WebSocket
       ▼
┌─────────────┐
│   ESP32     │ ← Web Server + Control Logic
└──────┬──────┘
       │ GPIO/I2C
       ▼
┌─────────────┐
│  Hardware   │ ← SHT40, SSR, MOSFET, Fan
└─────────────┘
```

## 📁 Project Structure

```
fermentation-chamber/
├── firmware/          # ESP32 firmware (PlatformIO)
├── webapp/            # Web UI (Vite + React)
├── shared/            # Shared types and API contract
├── tools/             # Build and deployment scripts
└── docs/              # Documentation
```

## 🚀 Quick Start

### Prerequisites

- **Hardware**: ESP32, SHT40 sensor, SSR, MOSFET
- **Software**: Node.js, PlatformIO, Git

### 1. Clone and Setup

```bash
cd fermentation-chamber
```

### 2. Configure credentials and secrets

Credentials are not stored in git. They live in `.env` (git-ignored) and are
turned into the firmware header by a generator:

```bash
cp .env.example .env        # then fill in WiFi, broker and API token
cd webapp && npm run secrets
```

That writes `firmware/include/secrets.h`. `API_TOKEN` is generated for you when
left empty; it protects the command endpoints. `npm run deploy`
runs the same step automatically. Details, rotation steps and the CORS/transport
model: [docs/DEPLOYMENT.md](docs/DEPLOYMENT.md).

### 3. Build and Deploy

```bash
# Install webapp dependencies
cd webapp
npm install

# Build and deploy
npm run deploy

# Upload to ESP32
cd ../firmware
pio run -e esp32dev -t uploadfs  # Upload filesystem
pio run -e esp32dev -t upload    # Upload firmware
```

### 4. Access Web Interface

Open browser and navigate to the ESP32's IP address (shown in serial monitor).

## 📖 Documentation

- [Architecture](docs/ARCHITECTURE.md) - System design and components
- [API Reference](docs/API.md) - REST API and WebSocket documentation
- [Hardware Setup](docs/HARDWARE.md) - Wiring and component guide
- [Deployment Guide](docs/DEPLOYMENT.md) - Step-by-step deployment

## 🛠️ Development

### Webapp Development

```bash
cd webapp
npm run dev  # Start dev server with hot reload
```

Configure proxy in `vite.config.ts` to point to your ESP32 IP.

### Firmware Development

```bash
cd firmware
pio run        # Compile
pio run -e esp32dev -t upload  # Upload
pio device monitor  # Serial monitor
```

## 🔧 Hardware Requirements

- **ESP32** (any variant with WiFi)
- **SHT40** Temperature/Humidity sensor (I2C)
- **SSR** Solid State Relay for 230V heater
- **MOSFET** for 5V humidifier control
- **Optional**: Fan, display, emergency stop button

## 📊 API Endpoints

- `GET /api/status` - Get system status
- `POST /api/setpoints` - Update setpoints
- `POST /api/heater` - Control heater (manual mode)
- `POST /api/humidifier` - Control humidifier (manual mode)
- `POST /api/mode` - Switch auto/manual mode
- `WS /ws` - WebSocket for real-time updates

## 🔐 Safety Features

- Thermal runaway protection (max 45°C)
- Watchdog timer (30 second timeout)
- Sensor error detection
- Maximum heater runtime limit (1 hour)
- Emergency shutdown system

## 📝 License

MIT License - See LICENSE file for details

## 🤝 Contributing

Contributions welcome! Please read CONTRIBUTING.md first.

## 📧 Support

For issues and questions, please open a GitHub issue.

---

**Made with ❤️ for fermentation enthusiasts**
