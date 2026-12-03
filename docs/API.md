# API Reference

Complete API documentation for the Fermentation Chamber Control System.

## Base URL

All API endpoints are relative to the ESP32's IP address:
```
http://<ESP32_IP>/api/
```

## Authentication

Every write endpoint (`POST`, `PUT`, `DELETE`) requires the shared token
configured in `firmware/include/secrets.h` (`API_TOKEN`), sent as:

```
X-Api-Token: <API_TOKEN>
```

Requests without it are answered with `401` and
`{"success":false,"message":"Token API mancante o non valido"}`. Read endpoints
(`GET`) do not require a token. When `API_TOKEN` is empty the check is disabled
(development/simulation only) and the firmware prints a warning at boot.

No CORS headers are sent: the API is only usable from a page served by the
device itself.

## REST API Endpoints

### GET /api/status

Get current system status, readings, and configuration.

**Response:**
```json
{
  "temperature": 25.5,
  "humidity": 65.0,
  "setpoints": {
    "temperature": 26.0,
    "humidity": 70.0
  },
  "heater": true,
  "humidifier": false,
  "fan": true,
  "mode": "auto",
  "errors": [],
  "uptime": 3600
}
```

**Fields:**
- `temperature` (number): Current temperature in °C
- `humidity` (number): Current humidity in %
- `setpoints` (object): Target values
- `heater` (boolean): Heater state
- `humidifier` (boolean): Humidifier state
- `fan` (boolean): Fan state
- `mode` (string): "auto" or "manual"
- `errors` (array): List of error messages
- `uptime` (number): System uptime in seconds

---

### POST /api/setpoints

Update temperature and humidity setpoints.

**Request:**
```json
{
  "temperature": 26.0,
  "humidity": 70.0
}
```

**Constraints:**
- Temperature: 15-40°C
- Humidity: 40-90%

**Response:**
```json
{
  "success": true,
  "message": "Setpoints updated"
}
```

---

### POST /api/heater

Control heater (manual mode only).

**Request:**
```json
{
  "state": true
}
```

**Response:**
```json
{
  "success": true,
  "message": "Heater turned on"
}
```

**Error (if in auto mode):**
```json
{
  "success": false,
  "message": "Not in manual mode"
}
```

---

### POST /api/humidifier

Control humidifier (manual mode only).

**Request:**
```json
{
  "state": false
}
```

**Response:**
```json
{
  "success": true,
  "message": "Humidifier turned off"
}
```

---

### POST /api/mode

Switch between auto and manual control modes.

**Request:**
```json
{
  "mode": "auto"
}
```

**Values:** `"auto"` or `"manual"`

**Response:**
```json
{
  "success": true,
  "message": "Switched to auto mode"
}
```

---

### POST /api/pid

Update PID parameters (advanced).

**Request:**
```json
{
  "kp": 2.0,
  "ki": 0.5,
  "kd": 1.0
}
```

**Response:**
```json
{
  "success": true,
  "message": "PID parameters updated"
}
```

---

### POST /api/safety/reset

Clears a latched emergency shutdown without rebooting the device.

**Request**
```json
{}
```

**Response**
```json
{
  "success": true,
  "message": "Emergenza azzerata"
}
```

Returns `success: true` with `"Nessuna emergenza attiva"` when no emergency is
latched. Requires the `X-Api-Token` header.

---

## WebSocket API

### Connection

Connect to WebSocket at:
```
ws://<ESP32_IP>/ws
```

### Server → Client Messages

The server sends updates every 1 second. `data` is the **full status object**,
identical to the body of `GET /api/status`:

```json
{
  "type": "update",
  "data": {
    "temperature": 25.5,
    "humidity": 65.0,
    "setpoints": { "temperature": 28.0, "humidity": 70.0 },
    "heater": true,
    "humidifier": false,
    "mode": "auto",
    "pid": { "kp": 2.0, "ki": 0.5, "kd": 1.0 },
    "active_program": { "active": false, "name": "", "remaining": 0 }
  }
}
```

Clients written against an older subset (`temperature`, `humidity`, `heater`,
`humidifier`, `fan`, `timestamp`) keep working; extra fields are additive.

### Client → Server Messages

Send ping to keep connection alive:

```json
{
  "type": "ping"
}
```

Server responds with:
```json
{
  "type": "pong"
}
```

---

## Error Codes

| Code | Description |
|------|-------------|
| 200  | Success |
| 400  | Bad Request - Invalid parameters |
| 403  | Forbidden - Action not allowed in current mode |
| 500  | Internal Server Error |
| 503  | Service Unavailable - Sensor error |

---

## Usage Examples

### JavaScript/TypeScript

```typescript
// Fetch status
const response = await fetch('http://192.168.1.100/api/status');
const status = await response.json();

// Update setpoints
await fetch('http://192.168.1.100/api/setpoints', {
  method: 'POST',
  headers: { 'Content-Type': 'application/json' },
  body: JSON.stringify({ temperature: 26, humidity: 70 })
});

// WebSocket connection
const ws = new WebSocket('ws://192.168.1.100/ws');
ws.onmessage = (event) => {
  const data = JSON.parse(event.data);
  console.log('Temperature:', data.data.temperature);
};
```

### Python

```python
import requests
import json

# Get status
response = requests.get('http://192.168.1.100/api/status')
status = response.json()
print(f"Temperature: {status['temperature']}°C")

# Update setpoints
requests.post('http://192.168.1.100/api/setpoints',
  json={'temperature': 26, 'humidity': 70})
```

### cURL

```bash
# Get status
curl http://192.168.1.100/api/status

# Update setpoints
curl -X POST http://192.168.1.100/api/setpoints \
  -H "Content-Type: application/json" \
  -d '{"temperature": 26, "humidity": 70}'
```

## Scrittura accettata ≠ applicata

I `POST`/`PUT`/`DELETE` validano il payload sul task di rete e mettono la
mutazione in coda (`firmware/include/ApiQueue.h`); è il `loop()` a scriverla in
`ControlLogic`/NVS/LittleFS. Un `200` dice quindi "accettato, applicato al
prossimo ciclo": lo stato definitivo si legge da `GET /api/status`, e un rifiuto
dipendente dallo stato (autotune attivo, versione obsoleta, manual mode
richiesto) arriva su `chamber/<id>/log` con livello `warn`. Gli errori di range e
di forma restano `400` sincroni. Coda piena = `400` "Code API piena, riprovare".

## Valore 0 e fuori range

Sia REST sia MQTT usano la stessa regola: `0` (o <0.1) **disattiva** il loop,
qualunque altro valore deve essere già dentro l'intervallo — temperatura
15‑40 °C, umidità 40‑90 %RH. Nessun clamp silenzioso: `5` è un `400`
(`"Temperature must be 0 (off) or between 15 and 40 C"`), non un `200` che
impone 15. Il client importa gli stessi quattro numeri da
`webapp/src/lib/ranges.ts`; `shared/api-contract.json` è la fonte confrontata dal
contract check.
