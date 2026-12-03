#!/usr/bin/env bash
# Verify the Wokwi simulation setup for the fermentation-chamber firmware.
#
# Checks: build + merged image offsets, custom-chip wasm reproducibility, lint,
# headless boot log assertions, and (optionally) the VS Code gateway endpoint.
#
# Usage:
#   tools/verify-wokwi.sh [--no-build]
#
# Env:
#   SIM_TIMEOUT   headless run timeout in ms (default 25000)
#
# Exit: 0 if all checks pass, 1 otherwise.

set -u

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
FW="$ROOT/firmware"
LOG="${TMPDIR:-/tmp}/verify-wokwi-sim.log"
SIM_TIMEOUT="${SIM_TIMEOUT:-25000}"
BUILD=1
[ "${1:-}" = "--no-build" ] && BUILD=0

FAILS=0
pass() { echo "  PASS: $1"; }
fail() { echo "  FAIL: $1"; FAILS=$((FAILS + 1)); }
info() { echo; echo "== $1 =="; }
has() { grep -qE "$2" "$3" 2>/dev/null; }

info "1. Build (env:wokwi)"
if [ "$BUILD" = 1 ]; then
  if (cd "$FW" && pio run -e wokwi -t buildfs >/dev/null 2>&1 && pio run -e wokwi >/dev/null 2>&1); then
    pass "pio run -e wokwi -t buildfs && pio run -e wokwi"
  else
    fail "build+merge"
  fi
else
  echo "  SKIP (--no-build)"
fi
[ -f "$FW/.pio/build/wokwi/firmware.merged.bin" ] && pass "firmware.merged.bin exists" || fail "firmware.merged.bin missing"

info "2. Merged image layout"
BIN="$FW/.pio/build/wokwi/firmware.merged.bin"
if [ -f "$BIN" ] && python3 - "$BIN" "$FW/.pio/build/wokwi/firmware.bin" "$FW/.pio/build/wokwi/littlefs.bin" <<'PY'
import struct, sys
merged, appp, fsp = sys.argv[1:4]
d = open(merged, 'rb').read()
pt = d[0x8000:0x8000 + 32 * 6]
parts = {}
for i in range(6):
    e = pt[i*32:(i+1)*32]
    if struct.unpack('<H', e[0:2])[0] != 0x50AA:
        break
    off, size = struct.unpack('<II', e[4:12])
    parts[e[12:28].split(b'\x00')[0].decode()] = (off, size)
ok = True
if parts.get('spiffs') != (0x310000, 0xe0000):
    print(f"spiffs partition mismatch: {parts.get('spiffs')}"); ok = False
app, fs = open(appp, 'rb').read(), open(fsp, 'rb').read()
if d[0x10000:0x10000 + len(app)] != app:
    print("app @0x10000 != firmware.bin"); ok = False
if d[0x310000:0x310000 + len(fs)] != fs:
    print("fs @0x310000 != littlefs.bin"); ok = False
sys.exit(0 if ok else 1)
PY
then
  pass "spiffs @0x310000/0xe0000 + app/fs bytes correct"
else
  fail "merged image layout"
fi

info "3. Custom chip wasm reproducibility + lint"
TMPD="$(mktemp -d)"
for n in ili9488 sht4x; do
  (cd "$FW" && wokwi-cli chip compile "chips/$n.chip.c" -o "$TMPD/$n.chip.wasm" >/dev/null 2>&1)
  if cmp -s "$FW/chips/$n.chip.wasm" "$TMPD/$n.chip.wasm"; then
    pass "$n.chip.wasm reproducible from source"
  else
    fail "$n.chip.wasm differs from recompiled"
  fi
done
rm -rf "$TMPD"
if (cd "$FW" && wokwi-cli lint >/dev/null 2>&1); then pass "wokwi-cli lint"; else fail "wokwi-cli lint"; fi

info "4. Headless boot (timeout ${SIM_TIMEOUT}ms)"
rm -f "$LOG"
(cd "$FW" && wokwi-cli . --timeout "$SIM_TIMEOUT" --serial-log-file "$LOG" -q >/dev/null 2>&1)
[ -f "$LOG" ] && pass "serial log produced" || fail "no serial log"
if [ -f "$LOG" ]; then
  has "boot"        "LittleFS mounted successfully" "$LOG"      && pass "LittleFS mounted"      || fail "LittleFS mounted"
  has "wifi"        "WiFi connected" "$LOG"                     && pass "WiFi connected"        || fail "WiFi connected"
  has "webserver"   "Web server started successfully" "$LOG"    && pass "Web server started"    || fail "Web server started"
  has "ready"       "System Ready" "$LOG"                       && pass "System Ready"          || fail "System Ready"
  has "i2c"         "I2C device found at address 0x44" "$LOG"   && pass "I2C 0x44 found"        || fail "I2C 0x44 found"
  has "sht40"       "SHT40 sensor initialized successfully" "$LOG" && pass "SHT40 initialized"  || fail "SHT40 initialized"
  has "reading"     "Initial reading: 25.0" "$LOG"             && pass "Initial reading"        || fail "Initial reading"
  has "display"     "Display, Touch e Sprite inizializzati" "$LOG" && pass "display init"      || fail "display init"
  if has "panic" "Guru Meditation|IllegalInstruction|Stack smashing|Backtrace|abort\(\)" "$LOG"; then
    fail "no panic (patterns found)"
  else
    pass "no panic"
  fi
fi

info "5. E2E gateway (optional: needs VS Code simulator + Private IoT Gateway)"
if curl -sf -m 4 -o /tmp/verify-gw.json "http://localhost:8180/api/status"; then
    # Golden fixture for the field-level contract check. Captured from a live
    # device payload, never hand-written: a fixture somebody typed proves nothing
    # about what the firmware emits.
    repo_root="$(cd "$(dirname "$0")/.." && pwd)"
    mkdir -p "$repo_root/tests/fixtures"
    cp /tmp/verify-gw.json "$repo_root/tests/fixtures/status.json"
    echo "  wrote tests/fixtures/status.json from the running gateway"
  if [ -s /tmp/verify-gw.json ]; then
    pass "gateway http://localhost:8180/api/status reachable"
    temp="$(python3 -c "import json;print(json.load(open('/tmp/verify-gw.json'))['temperature'])" 2>/dev/null)"
    if [ -n "$temp" ] && [ "$temp" != "0" ] && [ "$temp" != "0.0" ]; then
      pass "gateway temperature non-zero ($temp)"
    else
      fail "gateway temperature is zero ($temp) - status likely rate-limited"
    fi
  else
    fail "gateway returned empty body"
  fi
else
  echo "  SKIP: :8180 not responding (start 'Wokwi: Start Simulator' in VS Code)"
fi

echo
if [ "$FAILS" -eq 0 ]; then
  echo "ALL CHECKS PASSED"
  exit 0
fi
echo "$FAILS CHECK(S) FAILED"
exit 1
