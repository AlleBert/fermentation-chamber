# System Architecture

Detailed technical architecture of the Fermentation Chamber Control System.

## Overview

The system is a full-stack IoT application consisting of three main layers:

1. **Hardware Layer**: Physical sensors and actuators
2. **Firmware Layer**: ESP32 embedded software
3. **Presentation Layer**: Web-based user interface

---

## Architecture Diagram

```
┌─────────────────────────────────────────────────────────────────┐
│                         CLIENT LAYER                             │
│                                                                   │
│  ┌──────────────┐  ┌──────────────┐  ┌──────────────┐          │
│  │   Desktop    │  │    Tablet    │  │    Mobile    │          │
│  │   Browser    │  │   Browser    │  │   Browser    │          │
│  └──────┬───────┘  └──────┬───────┘  └──────┬───────┘          │
│         │                  │                  │                   │
│         └──────────────────┴──────────────────┘                   │
│                            │                                      │
│                   HTTP / WebSocket                                │
│                            │                                      │
└────────────────────────────┼──────────────────────────────────────┘
                             │
                             ▼
┌─────────────────────────────────────────────────────────────────┐
│                      APPLICATION LAYER                           │
│                        (ESP32 Firmware)                          │
│                                                                   │
│  ┌────────────────────────────────────────────────────────────┐ │
│  │  Web Server Layer                                           │ │
│  │  ┌──────────────┐  ┌──────────────┐  ┌──────────────┐    │ │
│  │  │ ESPAsync     │  │  WebSocket   │  │   LittleFS   │    │ │
│  │  │ WebServer    │  │   Server     │  │ File Server  │    │ │
│  │  └──────┬───────┘  └──────┬───────┘  └──────┬───────┘    │ │
│  │         │                  │                  │             │ │
│  │         └──────────────────┴──────────────────┘             │ │
│  └────────────────────────────┬──────────────────────────────┘ │
│                                │                                 │
│  ┌────────────────────────────┴──────────────────────────────┐ │
│  │  Business Logic Layer                                      │ │
│  │  ┌──────────────┐  ┌──────────────┐  ┌──────────────┐   │ │
│  │  │   Control    │  │    Safety    │  │   Hardware   │   │ │
│  │  │    Logic     │  │   Manager    │  │   Manager    │   │ │
│  │  │  (PID/ON-OFF)│  │  (Watchdog)  │  │ (Sensors/IO) │   │ │
│  │  └──────┬───────┘  └──────┬───────┘  └──────┬───────┘   │ │
│  │         │                  │                  │            │ │
│  │         └──────────────────┴──────────────────┘            │ │
│  └────────────────────────────┬──────────────────────────────┘ │
│                                │                                 │
└────────────────────────────────┼─────────────────────────────────┘
                                 │
                        GPIO / I2C / PWM
                                 │
                                 ▼
┌─────────────────────────────────────────────────────────────────┐
│                       HARDWARE LAYER                             │
│                                                                   │
│  ┌──────────────┐  ┌──────────────┐  ┌──────────────┐          │
│  │    SHT40     │  │     SSR      │  │   MOSFET     │          │
│  │   Sensor     │  │   (Heater)   │  │(Humidifier)  │          │
│  │  (I2C Bus)   │  │  (GPIO 25)   │  │  (GPIO 26)   │          │
│  └──────────────┘  └──────────────┘  └──────────────┘          │
│                                                                   │
└─────────────────────────────────────────────────────────────────┘
```

---

## Component Details

### 1. Hardware Layer

#### SHT40 Sensor
- **Interface**: I2C (0x44 address)
- **Readings**: Temperature (-40 to 125°C), Humidity (0-100%)
- **Accuracy**: ±0.2°C, ±1.8% RH
- **Update Rate**: 5000ms (`SENSOR_READ_INTERVAL`)

#### SSR (Solid State Relay)
- **Control**: GPIO 25 (3.3V logic)
- **Load**: 230V AC heater (up to 25A)
- **Switching**: Zero-cross detection
- **Protection**: Optical isolation

#### MOSFET (Humidifier Control)
- **Control**: GPIO 26 (PWM capable)
- **Load**: 5V DC humidifier
- **Type**: N-channel (IRF520 or similar)
- **Protection**: Flyback diode

---

### 2. Firmware Layer

#### Main Components

**HardwareManager**
```cpp
class HardwareManager {
  - Sensor reading (SHT40 via I2C)
  - Actuator control (SSR, MOSFET, Fan)
  - Error detection and reporting
  - Hardware abstraction
}
```

**ControlLogic**
```cpp
class ControlLogic {
  - PID temperature control
  - ON/OFF humidity control
  - Setpoint management
  - Auto/Manual mode switching
}
```

**SafetyManager**
```cpp
class SafetyManager {
  - Thermal runaway protection
  - Watchdog timer (30s timeout)
  - Sensor health monitoring
  - Emergency shutdown
}
```

**WebServerManager**
```cpp
class WebServerManager {
  - REST API endpoints
  - WebSocket server
  - Static file serving
  - JSON serialization
}
```

#### Control Flow

```
┌─────────────┐
│   setup()   │
└──────┬──────┘
       │
       ├─► Initialize Hardware
       ├─► Initialize Control Logic
       ├─► Initialize Safety Manager
       ├─► Initialize Web Server
       │
       ▼
┌─────────────┐
│   loop()    │◄─────┐
└──────┬──────┘      │
       │             │
       ├─► Feed Watchdog
       ├─► Read Sensor
       ├─► Check Safety
       ├─► Update Control
       ├─► Apply Outputs
       ├─► Update WebSocket
       │             │
       └─────────────┘
```

---

### 3. Presentation Layer

#### Technology Stack

- **Framework**: React 18
- **Build Tool**: Vite 5
- **Language**: TypeScript
- **Charts**: Recharts
- **Styling**: Vanilla CSS (dark theme)

#### Component Hierarchy

```
App
├── Dashboard
│   ├── ConnectionStatus
│   ├── ReadingsGrid
│   │   ├── TemperatureCard
│   │   ├── HumidityCard
│   │   ├── HeaterStatus
│   │   └── HumidifierStatus
│   └── SystemInfo
├── LiveChart
│   └── Recharts LineChart
├── Controls
│   ├── ModeToggle
│   ├── SetpointSliders
│   └── ManualControls
└── Settings
    ├── PIDTuning
    └── SystemInformation
```

#### State Management

```typescript
// Global State (in App.tsx)
{
  status: SystemStatus,        // From REST API
  chartData: DataPoint[],      // Historical data
  wsData: WebSocketUpdate,     // Real-time updates
  connected: boolean           // WebSocket status
}
```

---

## Data Flow

### 1. Real-Time Updates (WebSocket)

```
ESP32 Sensor Read (5000ms)
       │
       ▼
Control Loop (1000ms)
       │
       ▼
WebSocket Broadcast (1000ms)
       │
       ▼
Browser Receives Update
       │
       ▼
React State Update
       │
       ▼
UI Re-render
```

### 2. User Commands (REST API)

```
User Interaction (Button/Slider)
       │
       ▼
API Client (fetch)
       │
       ▼
ESP32 REST Handler
       │
       ▼
Update Control Logic
       │
       ▼
Apply to Hardware
       │
       ▼
Send Response
       │
       ▼
UI Feedback
```

---

## Communication Protocols

### REST API

**Endpoints:**
- `GET /api/status` - System status
- `POST /api/setpoints` - Update setpoints
- `POST /api/heater` - Control heater
- `POST /api/humidifier` - Control humidifier
- `POST /api/mode` - Change mode
- `POST /api/pid` - Update PID

**Format:** JSON
**Authentication:** None (local network only)

### WebSocket

**Endpoint:** `/ws`
**Protocol:** WebSocket (RFC 6455)
**Update Rate:** 1 second
**Message Format:** JSON

```json
{
  "type": "update",
  "data": {
    "temperature": 25.5,
    "humidity": 65.0,
    "heater": true,
    "humidifier": false,
    "fan": true,
    "timestamp": 1702394400
  }
}
```

---

## Control Algorithms

### Temperature Control (PID)

```
Error = Setpoint - Current
P = Kp × Error
I = Ki × ∫Error dt
D = Kd × dError/dt
Output = P + I + D

If Output > 50: Heater ON
If Output < 50: Heater OFF
```

**Default Parameters:**
- Kp = 2.0
- Ki = 0.5
- Kd = 1.0

### Humidity Control (ON/OFF)

```
Error = Setpoint - Current

If Error > Hysteresis: Humidifier ON
If Error < -Hysteresis: Humidifier OFF

Hysteresis = 3%
```

---

## Safety Features

### 1. Thermal Runaway Protection

```cpp
if (temperature > TEMP_SAFETY_MAX) {
  emergencyShutdown();
  // Turn off all heaters
  // Send alert
}
```

### 2. Watchdog Timer

```cpp
// Must be fed every 30 seconds
if (millis() - lastWatchdogFeed > 30000) {
  emergencyShutdown();
  // System not responding
}
```

### 3. Sensor Health Monitoring

```cpp
if (consecutiveErrors > THRESHOLD) {
  // Sensor malfunction
  // Disable automatic control
  // Alert user
}
```

### 4. Heater Runtime Limit

```cpp
if (heaterOnTime > MAX_RUNTIME) {
  // Possible malfunction
  // Force heater off
  // Require manual reset
}
```

---

## Memory Usage

### ESP32 (Typical)

- **Flash**: ~800KB (firmware + filesystem)
- **RAM**: ~50KB (runtime)
- **Filesystem**: ~1MB (web UI)

### Webapp (Production Build)

- **Total Size**: ~200KB (gzipped)
- **index.html**: ~2KB
- **JavaScript**: ~150KB
- **CSS**: ~20KB
- **Assets**: ~30KB

---

## Performance Characteristics

### Latency

- **Sensor Reading**: <10ms
- **Control Update**: <5ms
- **WebSocket Broadcast**: <20ms
- **REST API Response**: <50ms
- **UI Update**: <16ms (60 FPS)

### Update Rates

- **Sensor**: 5000ms (0.2 Hz)
- **Control**: 1000ms (1 Hz)
- **WebSocket**: 1000ms (1 Hz)
- **Status LED**: 500ms (blink)

---

## Scalability

### Current Limits

- **WebSocket Clients**: 4 concurrent
- **Chart History**: 60 data points (1 minute)
- **API Rate**: Unlimited (local network)

### Potential Improvements

- Add data logging to SD card
- Implement MQTT for IoT integration
- Add multiple chamber support
- Cloud connectivity option

---

## Security Considerations

### Current Implementation

- **Network**: Local WiFi only
- **Authentication**: None
- **Encryption**: None (HTTP/WS)

### Recommendations for Production

- Implement WiFi password protection
- Add basic authentication
- Use HTTPS/WSS with self-signed cert
- Implement rate limiting
- Add CORS restrictions

---

## Future Enhancements

### Planned Features

1. **Data Logging**: SD card storage
2. **Scheduling**: Timed fermentation profiles
3. **Notifications**: Email/SMS alerts
4. **Multi-Zone**: Control multiple chambers
5. **Cloud Sync**: Remote monitoring
6. **Mobile App**: Native iOS/Android

### Hardware Upgrades

1. **Display**: Local OLED/LCD screen
2. **Buttons**: Physical controls
3. **Backup Sensor**: Redundancy
4. **Battery**: UPS for power failure

---

## Troubleshooting Architecture

### Debug Points

1. **Serial Monitor**: Firmware logs
2. **Browser Console**: JavaScript errors
3. **Network Tab**: API calls
4. **WebSocket Inspector**: Real-time data

### Common Issues

| Issue | Layer | Solution |
|-------|-------|----------|
| No sensor data | Hardware | Check I2C wiring |
| WiFi disconnect | Firmware | Check signal strength |
| UI not updating | WebSocket | Check connection |
| Heater not working | Hardware | Check SSR wiring |

---

## Development Guidelines

### Code Style

- **C++**: Google C++ Style Guide
- **TypeScript**: Airbnb JavaScript Style
- **Comments**: Explain "why", not "what"

### Testing Strategy

- **Unit Tests**: Control algorithms
- **Integration Tests**: API endpoints
- **Hardware Tests**: Sensor/actuator
- **UI Tests**: Component rendering

---

This architecture provides a solid foundation for a reliable, maintainable, and extensible fermentation chamber control system.
