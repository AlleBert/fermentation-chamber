# Hardware Setup Guide

Complete hardware setup and wiring guide for the Fermentation Chamber Control System.

## 📦 Components List

### Required Components

| Component | Specification | Quantity | Notes |
|-----------|--------------|----------|-------|
| ESP32 | Any variant with WiFi | 1 | ESP32-DevKit recommended |
| SHT40 | Temperature/Humidity sensor | 1 | I2C interface |
| SSR | Solid State Relay 25A+ | 1 | For 230V heater control |
| MOSFET | IRF520 or similar | 1 | For 5V humidifier |
| Heating Element | 230V, 100-500W | 1 | Depends on chamber size |
| Humidifier | 5V ultrasonic | 1 | USB-powered type |
| Power Supply | 5V 2A | 1 | For ESP32 and humidifier |
| Enclosure | IP54 rated | 1 | For electronics protection |

### Optional Components

- **Fan**: 12V DC fan for air circulation
- **Display**: OLED/LCD for local status display
- **Emergency Stop**: Physical button for safety
- **Temperature Probe**: Additional DS18B20 for redundancy

---

## 🔌 Wiring Diagram

### ESP32 Pin Connections

```
ESP32 Pin Assignments:
├── GPIO 21 (SDA) ────────► SHT40 SDA
├── GPIO 22 (SCL) ────────► SHT40 SCL
├── GPIO 26 ──────────────► SSR Control (Heater)
├── GPIO 25 ──────────────► MOSFET Gate (Humidifier)
├── GPIO 27 ──────────────► Fan Control (Optional)
├── GPIO 2  ──────────────► Status LED
├── 3.3V ─────────────────► SHT40 VCC
└── GND ──────────────────► Common Ground
```

### Detailed Connections

#### SHT40 Sensor (I2C)
```
SHT40          ESP32
─────          ─────
VCC ────────── 3.3V
GND ────────── GND
SDA ────────── GPIO 21
SCL ────────── GPIO 22
```

#### SSR (Heater Control)
```
SSR            ESP32          Heater
───            ─────          ──────
+ ──────────── GPIO 26
- ──────────── GND
Load+ ───────────────────── 230V Live
Load- ───────────────────── Heater
```

⚠️ **WARNING**: 230V is dangerous! Ensure proper insulation and use qualified electrician if unsure.

#### MOSFET (Humidifier Control)
```
MOSFET         ESP32          Humidifier
──────         ─────          ──────────
Gate ───────── GPIO 25
Source ─────── GND ────────── Humidifier -
Drain ──────────────────────── Humidifier +
                5V ────────── Humidifier +
```

#### Optional Fan
```
Fan            ESP32
───            ─────
+ ──────────── 12V Supply
- ──────────── MOSFET Drain
               GPIO 27 ──► MOSFET Gate
```

---

## 🔧 Assembly Instructions

### Step 1: Prepare Enclosure

1. Drill holes for:
   - Power cable entry
   - Sensor cable (to chamber)
   - Heater cable (230V)
   - Humidifier cable
2. Install cable glands for waterproofing
3. Mount DIN rail or standoffs for ESP32

### Step 2: Mount Components

1. **ESP32**: Secure to standoffs or DIN rail mount
2. **SSR**: Mount on DIN rail with heatsink
3. **MOSFET**: Use small heatsink, secure to board
4. **Terminal blocks**: For easy wire connections

### Step 3: Wire Low Voltage (5V/3.3V)

1. Connect ESP32 to power supply (5V)
2. Wire SHT40 sensor (I2C)
3. Connect MOSFET gate to GPIO 25
4. Connect status LED to GPIO 2 (with 220Ω resistor)
5. **Double-check polarity!**

### Step 4: Wire High Voltage (230V)

⚠️ **DANGER**: Disconnect from mains before wiring!

1. Connect SSR input to GPIO 26 and GND
2. Wire SSR output to heater
3. Use proper gauge wire (1.5mm² minimum)
4. Ensure all connections are insulated
5. Use strain relief on all cables

### Step 5: Test Low Voltage First

1. Power on ESP32 only (no 230V connected)
2. Check serial output for sensor readings
3. Verify GPIO outputs with multimeter
4. Test web interface connectivity

### Step 6: Final Assembly

1. Close enclosure securely
2. Label all cables clearly
3. Install in safe location away from moisture
4. Connect to mains (with RCD/GFCI protection)

---

## 📏 Chamber Installation

### Sensor Placement

- **Location**: Center of chamber, away from direct airflow
- **Height**: Mid-level of chamber
- **Protection**: Use perforated shield to prevent direct contact with food

### Heater Placement

- **Location**: Bottom of chamber
- **Clearance**: Minimum 10cm from chamber walls
- **Mounting**: Secure firmly, ensure good airflow

### Humidifier Placement

- **Location**: Away from heater and sensor
- **Water reservoir**: Easy to refill
- **Drainage**: Prevent water accumulation

### Fan Placement (Optional)

- **Location**: Top of chamber
- **Direction**: Gentle circulation, not direct on food
- **Speed**: Low to medium

---

## 🔒 Safety Considerations

### Electrical Safety

✅ **DO:**
- Use RCD/GFCI protection on mains
- Properly ground all metal parts
- Use IP-rated enclosure for electronics
- Install thermal fuse on heater
- Use proper gauge wiring

❌ **DON'T:**
- Work on live circuits
- Use damaged components
- Bypass safety features
- Expose electronics to moisture
- Exceed component ratings

### Fire Safety

- Install smoke detector in chamber
- Use thermal cutoff on heater (>60°C)
- Keep flammable materials away
- Never leave unattended for extended periods
- Have fire extinguisher nearby

### Food Safety

- Use food-grade materials only
- Clean chamber regularly
- Monitor for mold growth
- Maintain proper temperature ranges
- Follow food safety guidelines

---

## 🧪 Testing Procedure

### 1. Power-On Test
```
□ ESP32 boots successfully
□ Serial output shows initialization
□ WiFi connects
□ Web interface accessible
```

### 2. Sensor Test
```
□ Temperature reading is reasonable (15-30°C)
□ Humidity reading is reasonable (30-80%)
□ Readings update every second
□ No sensor errors in logs
```

### 3. Actuator Test (Manual Mode)
```
□ Heater turns on/off via web interface
□ Humidifier turns on/off via web interface
□ Fan operates correctly
□ Status LED indicates activity
```

### 4. Control Test (Auto Mode)
```
□ Set temperature setpoint
□ Heater activates when below setpoint
□ Heater deactivates when at setpoint
□ Humidity control works similarly
```

### 5. Safety Test
```
□ Emergency shutdown works
□ Thermal protection activates at 45°C
□ Sensor error detection works
□ Watchdog timer functions
```

---

## 🛠️ Troubleshooting

### Sensor Not Detected
- Check I2C wiring (SDA/SCL)
- Verify 3.3V power supply
- Try I2C scanner sketch
- Check for damaged sensor

### Heater Not Working
- Verify SSR connections
- Check GPIO 26 output (should be 3.3V when ON)
- Test SSR with multimeter
- Check 230V supply

### WiFi Connection Issues
- Verify SSID/password in Config.h
- Check WiFi signal strength
- Try different WiFi channel
- Reset ESP32

### Web Interface Not Loading
- Verify filesystem uploaded correctly
- Check serial output for errors
- Try accessing via IP directly
- Clear browser cache

---

## 📐 Recommended Specifications

### For Small Chamber (20-50L)
- Heater: 100-200W
- Humidifier: 5V USB type
- Fan: 12V 80mm
- Power Supply: 5V 2A

### For Medium Chamber (50-100L)
- Heater: 200-300W
- Humidifier: 5V USB type (x2)
- Fan: 12V 120mm
- Power Supply: 5V 3A

### For Large Chamber (100L+)
- Heater: 300-500W
- Humidifier: 12V ultrasonic
- Fan: 12V 140mm
- Power Supply: 12V 5A + 5V 2A

---

## 📞 Support

For hardware issues, consult:
- ESP32 datasheet
- Component datasheets
- Electrical safety standards
- Local electrical codes

---

## Setpoint limits vs safety limits

Two different sets of numbers are involved, and they are easy to confuse:

| Range | Constants | Meaning |
|---|---|---|
| **User setpoints** | `TEMP_MIN` 15 °C, `TEMP_MAX` 40 °C, `HUMIDITY_MIN` 40 %, `HUMIDITY_MAX` 90 % | What the UI and the API accept as a target |
| **Safety bounds** | `TEMP_SAFETY_MAX` 45 °C, `TEMP_SAFETY_MIN` 10 °C | What the firmware reacts to on its own |

Behaviour at the safety bounds (see `SafetyManager::checkTemperatureSafety`):

- **Above `TEMP_SAFETY_MAX`**: emergency shutdown is latched. The heater and
  humidifier are forced off and stay off until `POST /api/safety/reset` (or a
  reboot).
- **Below `TEMP_SAFETY_MIN`**: a **warning is logged** (throttled to once per
  minute) and heating remains possible. A cold chamber must still be able to
  heat up; refusing to heat below the floor would make the device unable to
  recover from a cold start.
- A **sensor fault** (I2C failure, implausible reading, or no successful read
  yet) is handled separately by `HardwareManager::isSensorHealthy()`, which
  blocks actuation entirely. A disconnected probe therefore never looks like a
  cold chamber.

`WATCHDOG_TIMEOUT_S` (30 s) drives the ESP32 task watchdog in `main.cpp`. If the
main loop stops feeding it, the board panics and reboots. `WATCHDOG_TIMEOUT_MS`
is a leftover from the previous software watchdog and is no longer used.
