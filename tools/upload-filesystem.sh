#!/bin/bash
# Upload Filesystem Script
# Uploads the LittleFS filesystem to ESP32

echo "🚀 Uploading filesystem to ESP32..."
echo ""

cd "$(dirname "$0")/../firmware"

# Upload filesystem using PlatformIO
pio run -e esp32dev -t uploadfs

if [ $? -eq 0 ]; then
  echo ""
  echo "✅ Filesystem uploaded successfully!"
  echo ""
  echo "Next step: Upload firmware"
  echo "  pio run -e esp32dev -t upload"
else
  echo ""
  echo "❌ Filesystem upload failed!"
  exit 1
fi
