# Deployment Guide

Step-by-step guide to build, deploy, and run the Fermentation Chamber Control System.

## Prerequisites

### Software Requirements

- **Node.js**: v18 or higher ([Download](https://nodejs.org/))
- **PlatformIO**: Latest version ([Install Guide](https://platformio.org/install))
- **Git**: For version control (optional)
- **Serial Monitor**: PuTTY, Arduino IDE, or PlatformIO built-in

### Hardware Requirements

- ESP32 board with USB cable
- All components from [HARDWARE.md](HARDWARE.md)
- Computer with USB port

---

## 🚀 Initial Setup

### 1. Install Dependencies

#### Install Node.js Dependencies

```bash
cd fermentation-chamber/webapp
npm install
```

This installs:
- React 18
- Vite
- Recharts
- TypeScript
- All dev dependencies

#### Install PlatformIO Libraries

PlatformIO will automatically install firmware dependencies on first build.

---

### 2. Configure WiFi

Copy `firmware/include/LocalConfig.example.h` to `firmware/include/LocalConfig.h`. Set your Wi-Fi and, if used, MQTT values in the local copy. Git ignores `LocalConfig.h`. Keep builds made with this file private because the values are compiled into the binary.

**Important**: Use 2.4GHz WiFi (ESP32 doesn't support 5GHz)

---

### 3. Adjust Pin Configuration (if needed)

If your wiring differs, edit `firmware/include/Config.h`:

```cpp
#define I2C_SDA 21          // Change if needed
#define I2C_SCL 22
#define PIN_SSR_HEATER 25
#define PIN_MOSFET_HUMIDIFIER 26
#define PIN_FAN 27
```

---

## 🔨 Building the Project

### Build Webapp

```bash
cd webapp
npm run build
```

This creates optimized files in `webapp/dist/`.

**Output:**
```
dist/
├── index.html
├── assets/
│   ├── index-[hash].js
│   └── index-[hash].css
└── ...
```

---

### Build and Deploy to Firmware

Use the automated script:

```bash
cd tools
node build-and-deploy.js
```

This script:
1. ✅ Builds the webapp
2. ✅ Copies files to `firmware/data/`
3. ✅ Shows next steps

**Manual alternative:**

```bash
# Build webapp
cd webapp
npm run build

# Copy to firmware
cp -r dist/* ../firmware/data/
```

---

## 📤 Uploading to ESP32

### 1. Connect ESP32

1. Connect ESP32 to computer via USB
2. Note the COM port (Windows) or /dev/ttyUSB* (Linux/Mac)

**Find COM port:**
- Windows: Device Manager → Ports
- Linux/Mac: `ls /dev/tty*`

### 2. Update platformio.ini

Edit `firmware/platformio.ini`:

```ini
upload_port = COM3  ; Change to your port
```

### 3. Upload Filesystem (Web UI)

```bash
cd firmware
pio run --target uploadfs
```

**This uploads:**
- HTML, CSS, JavaScript files
- All webapp assets
- To ESP32's LittleFS filesystem

**Expected output:**
```
Building FS image...
Uploading...
Success!
```

⏱️ **Time**: ~30-60 seconds

### 4. Upload Firmware

```bash
cd firmware
pio run --target upload
```

**This compiles and uploads:**
- All C++ source files
- Libraries
- Main firmware

⏱️ **Time**: ~2-3 minutes (first time)

---

## 🔍 Verification

### 1. Monitor Serial Output

```bash
cd firmware
pio device monitor
```

**Expected output:**
```
========================================
  Fermentation Chamber Control System
  ESP32 Firmware v1.0
========================================

Step 1/4: Initializing hardware...
SHT40 sensor initialized successfully
Initial reading: 24.5°C, 58.2%

Step 2/4: Initializing control logic...
Setpoints: Temp=26.0°C, Humidity=70.0%

Step 3/4: Initializing safety manager...

Step 4/4: Initializing web server...
Connecting to WiFi...
WiFi connected!
IP Address: 192.168.1.100

========================================
  System Ready!
========================================
Web Interface: http://192.168.1.100
WebSocket: ws://192.168.1.100/ws
========================================
```

### 2. Access Web Interface

1. Note the IP address from serial output
2. Open browser
3. Navigate to `http://<ESP32_IP>`
4. You should see the dashboard

### 3. Test Functionality

**Dashboard:**
- ✅ Temperature and humidity readings update
- ✅ Connection status shows "Connected"
- ✅ Chart displays real-time data

**Controls:**
- ✅ Setpoint sliders work
- ✅ Mode toggle switches between AUTO/MANUAL
- ✅ Manual controls work in MANUAL mode

**Settings:**
- ✅ PID parameters can be adjusted
- ✅ System information displays correctly

---

## 🔄 Development Workflow

### Webapp Development

For rapid UI development:

```bash
cd webapp
npm run dev
```

**Configure proxy** in `vite.config.ts`:

```typescript
server: {
  proxy: {
    '/api': 'http://192.168.1.100',  // Your ESP32 IP
    '/ws': {
      target: 'ws://192.168.1.100',
      ws: true,
    },
  },
}
```

Access dev server at `http://localhost:3000`

**Benefits:**
- ⚡ Hot reload
- 🐛 Better debugging
- 🚀 Faster iteration

### Firmware Development

For firmware changes:

```bash
cd firmware

# Compile only (no upload)
pio run

# Upload firmware only (skip filesystem)
pio run --target upload

# Monitor serial output
pio device monitor
```

**Tip**: Use `pio run -t upload && pio device monitor` to upload and monitor in one command.

---

## 📦 Production Build

For final deployment:

### 1. Optimize Webapp

Edit `webapp/vite.config.ts`:

```typescript
build: {
  minify: 'terser',
  terserOptions: {
    compress: {
      drop_console: true,  // Remove console.log
    },
  },
}
```

### 2. Build and Deploy

```bash
cd tools
node build-and-deploy.js
```

### 3. Upload to ESP32

```bash
cd firmware
pio run --target uploadfs
pio run --target upload
```

### 4. Test in Production

- Verify all features work
- Check for errors in serial monitor
- Test from multiple devices
- Monitor for memory leaks

---

## 🐛 Troubleshooting

### Upload Failed

**Error**: `Failed to connect to ESP32`

**Solutions:**
- Check USB cable (use data cable, not charge-only)
- Try different USB port
- Hold BOOT button during upload
- Install/update USB drivers

### Filesystem Upload Failed

**Error**: `LittleFS upload failed`

**Solutions:**
- Ensure `firmware/data/` exists and contains files
- Try `pio run --target erase` then upload again
- Check partition table in platformio.ini

### WiFi Connection Failed

**Error**: `WiFi connection timeout`

**Solutions:**
- Verify SSID and password
- Check WiFi is 2.4GHz (not 5GHz)
- Move ESP32 closer to router
- Check for special characters in password

### Web Interface Not Loading

**Error**: `404 Not Found` or blank page

**Solutions:**
- Verify filesystem was uploaded (`pio run --target uploadfs`)
- Check serial monitor for errors
- Try accessing `/index.html` directly
- Clear browser cache

### Sensor Not Reading

**Error**: `Sensor read failed` in serial

**Solutions:**
- Check I2C wiring (SDA/SCL)
- Verify sensor power (3.3V)
- Try I2C scanner to detect sensor
- Check for damaged sensor

---

## 🔧 Advanced Configuration

### Change Web Server Port

Edit `firmware/include/Config.h`:

```cpp
#define WEB_SERVER_PORT 8080  // Default is 80
```

### Adjust Control Parameters

```cpp
#define TEMP_SETPOINT_DEFAULT 26.0f
#define HUMIDITY_SETPOINT_DEFAULT 70.0f
#define PID_KP 2.0f
#define PID_KI 0.5f
#define PID_KD 1.0f
```

### Enable Debug Logging

```cpp
#define ENABLE_DEBUG_LOGS true
```

---

## 📊 Performance Optimization

### Reduce Webapp Size

1. Remove unused dependencies
2. Enable tree-shaking
3. Compress assets
4. Use production build

### Optimize Firmware

1. Disable debug logs in production
2. Reduce WebSocket update frequency if needed
3. Optimize sensor read interval

---

## 🔄 Updating

### Update Webapp Only

```bash
cd webapp
npm run build
cd ../tools
node build-and-deploy.js
cd ../firmware
pio run --target uploadfs
```

### Update Firmware Only

```bash
cd firmware
pio run --target upload
```

### Full Update

```bash
cd tools
node build-and-deploy.js
cd ../firmware
pio run --target uploadfs
pio run --target upload
```

---

## 📝 Maintenance

### Regular Tasks

- **Weekly**: Check sensor readings accuracy
- **Monthly**: Clean sensor, check connections
- **Quarterly**: Update firmware if new version available
- **Yearly**: Replace sensor if degraded

### Backup Configuration

Save your customized files:
- `firmware/include/LocalConfig.h` (store in a secure location)
- `firmware/include/Config.h` (hardware and control settings)
- `webapp/vite.config.ts` (if modified)

---

## 🆘 Getting Help

If you encounter issues:

1. Check serial monitor output
2. Review troubleshooting section
3. Check GitHub issues
4. Consult hardware documentation
5. Ask in community forums

---

**Deployment complete! Your fermentation chamber is ready to use! 🍞**
