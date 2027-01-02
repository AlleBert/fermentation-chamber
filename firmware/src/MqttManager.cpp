#include "MqttManager.h"
#include "BootReporter.h"
#include "APIHandler.h"
#include "DisplayManager.h"
#include "RuntimeConfig.h"
#include "Uptime.h"
#include "FirmwareUpdateManager.h"
#include "FirmwareUpdateManager.h"
#include "MqttCommand.h"
#include "PIDAutotune.h"

extern PIDAutotune autotune;
extern DisplayManager display;

#include "ControlLogic.h"
#include "HardwareManager.h"
#include "HumidityControl.h"
#include <ArduinoJson.h>

// Trust anchors, one bundle for MQTT (EMQX) and the update transport.
//
// Every anchor here is RSA-2048 or smaller, deliberately. The device cannot
// verify an RSA-4096 signature: probed on silicon (env:tlsprobe) with 47 KB of
// contiguous heap free, a chain terminating in GTS Root R1 (RSA-4096) failed
// X509 verification in 120 ms - not an allocation failure, the 4096-bit
// modular exponentiation itself - while the same leaf verified in 3 of 3
// attempts against WR1, the RSA-2048 intermediate that actually signed it.
// That is also why GitHub release assets never worked here: their Let's Encrypt
// "Generation Y" chain terminates in an RSA-4096 root too.
//
// So the bundle anchors on the INTERMEDIATE for the one host that needs it.
// mbedTLS stops walking as soon as it finds a trusted parent, so pinning WR1
// means the root's 4096-bit key is never used. This is a trust-boundary change,
// not a shortcut:
//   - what authenticates firmware is the ECDSA manifest signature, checked
//     before anything is written to a slot; TLS here only moves bytes;
//   - a rotated Google intermediate breaks the update fetch, which is a
//     visible, recoverable failure (re-flash over USB), never a silent one;
//   - WR1 is valid until 2029 and *.vercel.app chains through it today.
//
//   DigiCert Global Root G2 - the EMQX broker (measured chain: leaf <- Encrypt
//       Everywhere DV TLS CA - G2 <- Global Root G2, all RSA-2048).
//   GTS WR1                 - *.vercel.app, the OTA files.
//
// Two SEPARATE bundles, one per peer, and that split is a measured requirement
// rather than tidiness. With a single shared 2-anchor list the update fetch failed
// X509 verification at maxblock 47092 while the broker connected at the same instant
// with the same heap; with WR1 alone the same host verified 3 of 3 (env:tlsprobe).
// Parsing a trust list costs contiguous DRAM per handshake, and on a classic ESP32
// with 320 KB there is no margin to pay it twice when only one anchor is in play.
//
// Every anchor stays RSA-2048 or smaller: an RSA-4096 signature verification never
// completes on this core at all, which is why *.vercel.app anchors on the WR1
// intermediate that signs the leaf instead of GTS Root R1, and why GitHub release
// assets (Let's Encrypt "Generation Y", RSA-4096 root) are unreachable from here.
// tools/check-ca-bundle.js enforces the size rule on both bundles.

// Broker: DigiCert Global Root G2 (the presented chain is leaf <- Encrypt Everywhere
// DV TLS CA - G2 <- Global Root G2, all RSA-2048).
const char *root_ca = R"EOF(
-----BEGIN CERTIFICATE-----
MIIDjjCCAnagAwIBAgIQAzrx5qcRqaC7KGSxHQn65TANBgkqhkiG9w0BAQsFADBh
MQswCQYDVQQGEwJVUzEVMBMGA1UEChMMRGlnaUNlcnQgSW5jMRkwFwYDVQQLExB3
d3cuZGlnaWNlcnQuY29tMSAwHgYDVQQDExdEaWdpQ2VydCBHbG9iYWwgUm9vdCBH
MjAeFw0xMzA4MDExMjAwMDBaFw0zODAxMTUxMjAwMDBaMGExCzAJBgNVBAYTAlVT
MRUwEwYDVQQKEwxEaWdpQ2VydCBJbmMxGTAXBgNVBAsTEHd3dy5kaWdpY2VydC5j
b20xIDAeBgNVBAMTF0RpZ2lDZXJ0IEdsb2JhbCBSb290IEcyMIIBIjANBgkqhkiG
9w0BAQEFAAOCAQ8AMIIBCgKCAQEAuzfNNNx7a8myaJCtSnX/RrohCgiN9RlUyfuI
2/Ou8jqJkTx65qsGGmvPrC3oXgkkRLpimn7Wo6h+4FR1IAWsULecYxpsMNzaHxmx
1x7e/dfgy5SDN67sH0NO3Xss0r0upS/kqbitOtSZpLYl6ZtrAGCSYP9PIUkY92eQ
q2EGnI/yuum06ZIya7XzV+hdG82MHauVBJVJ8zUtluNJbd134/tJS7SsVQepj5Wz
tCO7TG1F8PapspUwtP1MVYwnSlcUfIKdzXOS0xZKBgyMUNGPHgm+F6HmIcr9g+UQ
vIOlCsRnKPZzFBQ9RnbDhxSJITRNrw9FDKZJobq7nMWxM4MphQIDAQABo0IwQDAP
BgNVHRMBAf8EBTADAQH/MA4GA1UdDwEB/wQEAwIBhjAdBgNVHQ4EFgQUTiJUIBiV
5uNu5g/6+rkS7QYXjzkwDQYJKoZIhvcNAQELBQADggEBAGBnKJRvDkhj6zHd6mcY
1Yl9PMWLSn/pvtsrF9+wX3N3KjITOYFnQoQj8kVnNeyIv/iPsGEMNKSuIEyExtv4
NeF22d+mQrvHRAiGfzZ0JFrabA0UWTW98kndth/Jsw1HKj2ZL7tcu7XUIOGZX1NG
Fdtom/DzMNU+MeKNhJ7jitralj41E6Vf8PlwUHBHQRFXGU7Aj64GxJUTFy8bJZ91
8rGOmaFvE7FBcf6IKshPECBV1/MUReXgRPTqh5Uykw7+U0b6LJ3/iyK5S9kJRaTe
pLiaWN0bfVKfjllDiIGknibVb63dDcY3fe0Dkhvld1927jyNxF1WW6LZZm6zNTfl
MrY=
-----END CERTIFICATE-----
)EOF";

// Update host: GTS WR1 only. Pinned intermediate, same reasoning as above; the
// manifest's ECDSA signature and the image digest are what authenticate firmware,
// TLS only moves bytes.
const char *update_ca = R"EOF(
-----BEGIN CERTIFICATE-----
MIIFCzCCAvOgAwIBAgIQf9niwtIEigR0tieibQhopzANBgkqhkiG9w0BAQsFADBH
MQswCQYDVQQGEwJVUzEiMCAGA1UEChMZR29vZ2xlIFRydXN0IFNlcnZpY2VzIExM
QzEUMBIGA1UEAxMLR1RTIFJvb3QgUjEwHhcNMjMxMjEzMDkwMDAwWhcNMjkwMjIw
MTQwMDAwWjA7MQswCQYDVQQGEwJVUzEeMBwGA1UEChMVR29vZ2xlIFRydXN0IFNl
cnZpY2VzMQwwCgYDVQQDEwNXUjEwggEiMA0GCSqGSIb3DQEBAQUAA4IBDwAwggEK
AoIBAQDPbjYWircr7kaYAx1TcA937qNLoHK+jyMtwkfGj1yN+T3mGo7uMyINyRFI
uLBizvRpDXICfd7VJg/DbpvPfg7XIM/GkDujggbaOp3/bFa/3OlhlEXkabxPD8kT
wK1hRHIggdAPK55oamJqj4oiV3lpK+IkM352YyxdvFFpfiMHsf92gfHuuFi1azUV
76HmSCg5lzHZBx+Vp56uz5i8no2KA+Gwl01Qb5NMSh/4233xkJkVf+OW7e4xgepy
PVId3yVkpQtwqp7oqLlHyKdaECVgb0Lh1z/njwzwwoNGMyDmS3cEdqFop10VGO/Y
KHc1rQ6tRuRibuKq+MzvN34PJrMHAgMBAAGjgf4wgfswDgYDVR0PAQH/BAQDAgGG
MB0GA1UdJQQWMBQGCCsGAQUFBwMBBggrBgEFBQcDAjASBgNVHRMBAf8ECDAGAQH/
AgEAMB0GA1UdDgQWBBRmaUnU3iqckQPPiQ4kuA4wA26ILjAfBgNVHSMEGDAWgBTk
rysmcRorSCeFL1JmLO/wiRNxPjA0BggrBgEFBQcBAQQoMCYwJAYIKwYBBQUHMAKG
GGh0dHA6Ly9pLnBraS5nb29nL3IxLmNydDArBgNVHR8EJDAiMCCgHqAchhpodHRw
Oi8vYy5wa2kuZ29vZy9yL3IxLmNybDATBgNVHSAEDDAKMAgGBmeBDAECATANBgkq
hkiG9w0BAQsFAAOCAgEATuazCBEgkWAn+VGQTQIY7rjBidUihJfm1t/mTjo7KQR+
3iDx4o2L06oeF0Q3wpKYpQgI/TeMqUlYMWQmZbWPE0PX8pfsVAE5E5tVOjh34bNA
JwDPVnsZVJwzN3nw5BGQ7sxRspFzIcM/qbbTpNeXf9II4Wsk2+Tv6FSVFZUL3/0u
HradbruDWjRQ4IZ7mYqKiEqk08dpOZ+TmBzwykEGy1/IXberb6Ap1SSnn2+RI7t6
N/fqPCrwwFjp8kg1G6etRATGBaPYCx+GjJMFPX+k97Alvoj3/98SvqdegLPYEPjv
xUclHpiKLD63NMmVarVQddIL6kOvTe5k0pnxRnR+mndGHIQc77TLbcZFeja56Pyn
lSqmer578c7CBrPqo1BVmPyWUK+v6sGuzs7Mq7QQaxVs4710cI/MpPp1ovxMVt17
ENKxLk34LpEKAKVmqwnzbHHRjhXNeCC984XDOwLEp0K4MzHl8ZOWJQAakCdVlFC+
PyA3GP2JX/QLoqWNHGuN9c9vLObDhHVs/L+65De+OdnnjpFGI9xxtsNyRsyaHdFA
f5z7ulOoXDXkHCCej/Ehs5docReNt16W2xbH/EBuirJrOzFE2rtALxksl1TdEjOf
IKXOJfUqQeVI5+hA7V+n1+A/n7Npg0S+5ODytWh5XW54ccN1drJnMK54ttozh0c=
-----END CERTIFICATE-----
)EOF";

MqttManager::MqttManager(ControlLogic *control, HardwareManager *hardware,
                         APIHandler *api, SafetyManager *safety)
    : _control(control), _hardware(hardware), _api(api), _safety(safety),
      _lastReconnectAttempt(0), _lastStatusPublish(0), _lastKp(0.0f),
      _lastKi(0.0f), _lastKd(0.0f), _lastHKp(0.0f), _lastHKi(0.0f),
      _isFirstPublishPostBoot(true), _lastMetricsPublish(0) {
  _mqttClient.setClient(_wifiClient);
  _mqttClient.setBufferSize(1024);
}

void MqttManager::begin() {
  setupTls();
  _mqttClient.setBufferSize(
      2048); // Ensure buffer is large enough for status JSON
  _mqttClient.setServer(netconf.broker(), netconf.port());
  // Without a socket timeout a half-open TLS link (the ESP32's usual fate when
  // an AP restarts) leaves PubSubClient blocking inside loop() until the task
  // watchdog prints, because loop() is also where the control law runs.
  _mqttClient.setSocketTimeout(2);
  _mqttClient.setCallback(
      [this](char *topic, byte *payload, unsigned int length) {
        this->callback(topic, payload, length);
      });

  // Seed the drift baselines from the parameters that are actually loaded.
  // _lastHKp/_lastHKi were never initialized at all, so the first update()
  // compared the stored gains against indeterminate memory: the device either
  // announced a change that never happened, or missed the first real one
  // because the garbage happened to match. control.begin() has already run, so
  // these are the values restored from NVS, not the Config.h defaults. The
  // -1.0f sentinels went too: they guaranteed one spurious publish per boot on
  // top of the one reconnect() already sends.
  if (_control) {
    _control->getPIDParameters(_lastKp, _lastKi, _lastKd);
    uint64_t unusedVersion = 0;
    _control->getHumidityPIParameters(_lastHKp, _lastHKi, unusedVersion);
  }
}

void MqttManager::setupTls() { _wifiClient.setCACert(root_ca); }

void MqttManager::suspendTls() {
  _tlsSuspended = true;
  if (_mqttClient.connected()) {
    _mqttClient.disconnect();
    DEBUG_PRINTLN("[MQTT] session suspended for update TLS");
  }
}

uint32_t MqttManager::lastTlsAttemptMaxBlock() const { return _lastMqttMaxBlock; }

void MqttManager::resumeTls() { _tlsSuspended = false; }

void MqttManager::update() {
  if (_tlsSuspended)
    return; // buffers belong to the update transport right now
  // Publish the journal whenever it moved (called from loop(), which drives the
  // update machine one line earlier).
  if (_mqttClient.connected() &&
      (updateJournal.state() != _lastPublishedUpdateState ||
       strcmp(updateManager.availableVersion(), _lastPublishedAvailable) != 0))
    publishUpdateStatus();

  if (netconf.broker()[0] == '\0') {
    return;
  }

  if (!_mqttClient.connected()) {
    const unsigned long now = millis();
    // CRITICAL FIX: Only attempt MQTT reconnect if WiFi is actually connected
    if (WiFi.status() == WL_CONNECTED) {
      // Exponential backoff 10 -> 20 -> 40 ... 300 s with up to +/-20 % jitter.
      // A fixed 10 s retry against a broker that is down for an hour is 360
      // TLS handshakes per device: the jitter is what stops a fleet of them
      // reconnecting in lockstep after a power cut.
      if (now - _lastReconnectAttempt > (long)_reconnectBackoffMs) {
        _lastReconnectAttempt = now;
        if (reconnect()) {
          _reconnectBackoffMs = MQTT_RECONNECT_BASE_MS;
        } else {
          unsigned long next = _reconnectBackoffMs * 2;
          if (next > MQTT_RECONNECT_MAX_MS)
            next = MQTT_RECONNECT_MAX_MS;
          long jitter = (long)(next / 5) * (long)(random(-100, 100)) / 100;
          _reconnectBackoffMs = (unsigned long)((long)next + jitter);
          if (_reconnectBackoffMs < MQTT_RECONNECT_BASE_MS)
            _reconnectBackoffMs = MQTT_RECONNECT_BASE_MS;
        }
      }
    } else {
      // If WiFi is not connected, reset the timer so we don't burst connect
      // immediately after WiFi up
      _lastReconnectAttempt = now;
    }
  } else {
    _mqttClient.loop();

    // Automatic PID parameter synchronization
    // If parameters changed (e.g. via REST API), broadcast them to all MQTT
    // clients
    float cKp, cKi, cKd;
    _control->getPIDParameters(cKp, cKi, cKd);
    if (abs(cKp - _lastKp) > 0.001f || abs(cKi - _lastKi) > 0.001f ||
        abs(cKd - _lastKd) > 0.001f) {
      _lastKp = cKp;
      _lastKi = cKi;
      _lastKd = cKd;
      publishPIDParameters();
      DEBUG_PRINTLN("[MQTT] Detected PID parameter change, broadcasting...");
    }

    // Humidity PI sync
    float chKp, chKi;
    uint64_t chVer;
    _control->getHumidityPIParameters(chKp, chKi, chVer);
    if (abs(chKp - _lastHKp) > 0.001f || abs(chKi - _lastHKi) > 0.001f) {
      _lastHKp = chKp;
      _lastHKi = chKi;
      publishPIDParameters();
      DEBUG_PRINTLN("[MQTT] Detected Humidity PI change, broadcasting...");
    }

    // Publish metrics every 5 minutes
    unsigned long now = millis();
    if (now - _lastMetricsPublish > 300000) { // 5 minutes
      _lastMetricsPublish = now;
      publishMetrics();
    }
  }
}

void MqttManager::loop() { update(); }

boolean MqttManager::reconnect() {
  DEBUG_PRINT("Attempting MQTT connection...");
  DEBUG_PRINTF(" [epoch=%ld]", (long)time(nullptr));

  // SET STATIC CLIENT ID: Using a static ID (device ID) ensures that
  // if the ESP32 reconnects, the broker immediately terminates the
  // old session. This prevents 'ghost' offline messages from the LWT.
  String clientId = String("ESP32-") + netconf.deviceId();

  _mqttClient.setKeepAlive(30); // Higher keepalive

  String availTopic = String("chamber/") + netconf.deviceId() + "/availability";
  const char *willTopic = availTopic.c_str();

  // cleanSession = false: a device that dropped while the broker held QoS 1
  // commands should receive them on reconnect instead of losing them. The
  // static client id is what makes the session addressable.
  if (_mqttClient.connect(clientId.c_str(), netconf.mqttUser(), netconf.mqttPassword(),
                          willTopic, 1, true, "offline", false)) {
    DEBUG_PRINTLN("connected");
    String setTopic = String("chamber/") + netconf.deviceId() + "/set";
    String presetSetTopic = String("chamber/") + netconf.deviceId() + "/preset/set";
    String pidSetTopic = String("chamber/") + netconf.deviceId() + "/pid/set";
    String humPidSetTopic =
        String("chamber/") + netconf.deviceId() + "/pid/humidity/set";
    String autotuneSetTopic = String("chamber/") + netconf.deviceId() + "/autotune/set";
    String updateSetTopic =
        String("chamber/") + netconf.deviceId() + "/update/request";
    // Without this the chamber is unreachable-after-blackout: the new firmware
    // deliberately does not re-energize on its own, and until now the only way to
    // confirm was a finger on the panel or the device-served page (LAN only).
    String rearmSetTopic =
        String("chamber/") + netconf.deviceId() + "/rearm/request";
    _mqttClient.subscribe(setTopic.c_str(), 1);
    _mqttClient.subscribe(presetSetTopic.c_str(), 1);
    _mqttClient.subscribe(pidSetTopic.c_str(), 1);
    _mqttClient.subscribe(humPidSetTopic.c_str(), 1);
    _mqttClient.subscribe(autotuneSetTopic.c_str(), 1);
    _mqttClient.subscribe(updateSetTopic.c_str(), 1);
    _mqttClient.subscribe(rearmSetTopic.c_str(), 1);
    // The dashboard needs the journal even when it is not looking at a live
    // telemetry stream, so the state is retained on its own topic.
    publishUpdateStatus();

    // The broker now owns a TLS session, and with it the contiguous heap this
    // board needs for its next handshake. From here on the update machine must
    // not attempt HTTPS; see FirmwareUpdateManager::notifyTlsSessionStarted.
    _tlsStarveReboots = 0; // a live session proves the heap is workable again
    updateManager.notifyTlsSessionStarted();
    publishLog("success", "MQTT", "Connesso al Broker");
    // Availability reflects the broker connection, not the sensor: the device
    // is reachable before the first valid measurement, and waiting for one
    // would leave the retained LWT "offline" in place while it is in fact up.
    _mqttClient.publish(availTopic.c_str(), "online", true);
    publishPresets();
    publishPIDParameters();
    return true;
  } else {
    // heap AND maxblock, on every failure, permanently. A TLS failure on this board
    // has three possible causes that look identical from the broker - chain too large
    // to verify, no contiguous block for the handshake, and a wrong anchor - and each
    // one has cost hours here: -9984 with maxblock 55 KB was a chain question, the same
    // code at 38 KB was an allocator question. Without this line the difference can only
    // be guessed at from a field device.
    _lastMqttMaxBlock = ESP.getMaxAllocHeap();
    const uint32_t block = _lastMqttMaxBlock;
    DEBUG_PRINTF(" failed, rc=%d heap=%u maxblock=%u (will retry after WiFi is stable)\n",
                 _mqttClient.state(), (unsigned)ESP.getFreeHeap(), (unsigned)block);
    // Reboot-to-recover, and why it is legitimate here rather than a shotgun:
    // arduino core 2.x leaves DRAM fragmented after a failed mbedTLS handshake, and
    // the DigiCert chain this broker serves needs ~47 KB of contiguous block. Observed
    // on the chamber: 53236 at boot (connects), then 49140, then 45044 - and at 45 KB
    // every attempt fails X509 forever, because each failed attempt steals a little
    // more. Retrying cannot fix that; only a fresh heap can, and the update chunks
    // already depend on reboots.
    //
    // Bounded, because a permanently wrong anchor would otherwise cycle the device:
    // at most two recovery reboots, and the count is forgotten as soon as a
    // connection succeeds.
    if (block < MQTT_REBOOT_MIN_MAXBLOCK) {
      if (_tlsStarveReboots < 2) {
        _tlsStarveReboots++;
        DEBUG_PRINTF("[MQTT] maxblock %u below the TLS verify floor - rebooting to "
                     "recover the heap (try %u)\n",
                     (unsigned)block, (unsigned)_tlsStarveReboots);
        delay(200);
        ESP.restart();
      }
      DEBUG_PRINTLN("[MQTT] heap floor not recoverable this boot - staying offline");
    }
    return false;
  }
}

namespace {

// Largest MQTT payload accepted on any subscribed topic. Anything larger is
// dropped before a buffer is allocated (R4); no variable-length stack array.
constexpr unsigned int kMaxMqttPayload = 2048;

// Read the optional PID version counter. Absent means "no versioning" (0).
// Present but not a non-negative integer is an error: the whole update is
// dropped rather than applied with version 0, which would defeat the
// last-write-wins check and let a stale update overwrite a newer one.
bool readPidVersion(JsonObjectConst doc, uint64_t &version) {
  version = 0;
  if (!doc.containsKey("ver"))
    return true;
  return readVersion(doc["ver"], version);
}

} // namespace

void MqttManager::callback(char *topic, byte *payload, unsigned int length) {
  // R4: reject oversized payloads BEFORE building any buffer.
  if (length > kMaxMqttPayload) {
    DEBUG_PRINTF("[MQTT] Dropped oversized payload on %s (length=%u, max=%u)\n",
                 topic, length, kMaxMqttPayload);
    return; // never log payload contents
  }

  // Fixed-size stack buffer; length is provably <= kMaxMqttPayload here.
  char jsonBuffer[kMaxMqttPayload + 1];
  memcpy(jsonBuffer, payload, length);
  jsonBuffer[length] = '\0';

  // Keep the existing deserializeJson error path.
  //
  // The cast is load-bearing, not style: ArduinoJson parses a NON-const char*
  // IN PLACE and rewrites the buffer while doing it. The top parse here used to
  // corrupt jsonBuffer (a probe showed it reduced to "confirm"), so every later
  // re-parse of the same buffer - /rearm/request, /update/request, parseCommand
  // - failed with InvalidInput and the chamber ignored valid commands. Parse
  // through a const pointer (strings are copied into the document instead) and
  // keep the buffer pristine for whoever reads it next. The doubled arena pays
  // for the copies; payloads are capped at kMaxMqttPayload anyway.
  // Arena sized to the payload, not to the cap: copy mode needs roughly
  // length+overhead, and a fixed 4 KB allocation failed with NoMemory on this
  // board (the display sprites leave a tight heap). The cap still bounds the
  // input above.
  DynamicJsonDocument doc(length + 1024);
  DeserializationError error = deserializeJson(doc, static_cast<const char *>(jsonBuffer));

  if (error) {
    // With heap in the line: NoMemory vs InvalidInput are different failures
    // and only one of them means the message itself is wrong.
    DEBUG_PRINTF("[MQTT] JSON Parse Error: %s (len=%u heap=%u)\n", error.c_str(),
                 length, ESP.getFreeHeap());
    return;
  }

  String sTopic = String(topic);
  DEBUG_PRINTF("[MQTT] Received on Topic: %s (Length: %d)\n", sTopic.c_str(),
               length);

  // --- ROBUST ROUTING ---
  String base = String("chamber/") + netconf.deviceId();
  // The device segment must equal netconf.deviceId(); anything else falls through to
  // the unmatched-topic drop below.
  bool isControlSet = (sTopic == base + "/set");
  bool isPresetSet = (sTopic == base + "/preset/set");
  bool isPidSet = (sTopic == base + "/pid/set");
  bool isHumPidSet = (sTopic == base + "/pid/humidity/set");
  bool isAutotuneSet = (sTopic == base + "/autotune/set");
  bool isUpdateSet = (sTopic == base + "/update/request");
  bool isRearmSet = (sTopic == base + "/rearm/request");

  // Diagnostics (visible in webapp)
  if (isControlSet)
    publishLog("info", "MQTT-Route", "Target: Control/Active");
  if (isPresetSet)
    publishLog("info", "MQTT-Route", "Target: Presets");
  if (isPidSet)
    publishLog("info", "MQTT-Route", "Target: Thermal PID");
  if (isHumPidSet)
    publishLog("info", "MQTT-Route", "Target: Humidity PID");
  if (isAutotuneSet)
    publishLog("info", "MQTT-Route", "Target: Autotune");

  // 1. CONTROL COMMANDS
  if (isControlSet) {
    // One hardened parser; no string read without a type check, no nullptr
    // strcmp, no bool/string-to-number coercion. Unknown keys are ignored;
    // malformed commands are dropped with kind == NONE.
    // One kind per message: an `action` wins over `mode`/setpoints, and a
    // payload carrying both is not a combined command. Anything the parser
    // does not recognise leaves `cmd` untouched and yields NONE.
    Command cmd;
    CommandKind kind = parseCommand(jsonBuffer, length, cmd);

    if (kind == CommandKind::START_PROGRAM) {
      const bool started =
          _control->startProgram(String(cmd.programName), cmd.temperature,
                                 cmd.humidity, cmd.durationMinutes);
      if (!started) {
        publishLog("warn", "Control",
                   "Avvio programma rifiutato: autotune attivo o durata "
                   "non valida");
      }
      publishAck(cmd.msgId, "start_program", started,
                 started ? "" : "autotune attivo o durata non valida");
      DEBUG_PRINTF("[MQTT] Start program '%s' temp=%.1f hum=%.1f dur=%lu min\n",
                   cmd.programName, cmd.temperature, cmd.humidity,
                   (unsigned long)cmd.durationMinutes);
    } else if (kind == CommandKind::STOP_PROGRAM) {
      _control->stopProgram();
      publishAck(cmd.msgId, "stop_program", true, "");
    } else if (kind != CommandKind::NONE) {
      // Manual setpoints (applied only when numeric; 0.0 counts). A rejection
      // is reported on /log: the dashboard has no return value to read.
      bool applied = true;
      const char *reason = "";
      if (cmd.hasTemperature &&
          !_control->setTemperatureSetpoint(cmd.temperature)) {
        applied = false;
        reason = "autotune in corso";
        publishLog("warn", "Control", "Setpoint temperatura rifiutato");
      }
      DEBUG_PRINTF("[MQTT] Setpoint Temp -> %.1f\n", cmd.temperature);
      if (cmd.hasHumidity && !_control->setHumiditySetpoint(cmd.humidity)) {
        applied = false;
        reason = "autotune in corso";
        publishLog("warn", "Control", "Setpoint umidita' rifiutato");
      }
      DEBUG_PRINTF("[MQTT] Setpoint Hum -> %.1f\n", cmd.humidity);
      // Mode
      if (kind == CommandKind::SET_MODE) {
        const bool toManual = cmd.mode == CommandMode::MANUAL;
        if (!_control->setMode(toManual ? MODE_MANUAL : MODE_AUTO)) {
          applied = false;
          reason = "autotune in corso";
          publishLog("warn", "Control", "Cambio modalita' rifiutato");
        }
      }
      publishAck(cmd.msgId, kind == CommandKind::SET_MODE ? "mode" : "setpoints",
                 applied, reason);
    }
  }

  // 2. PRESET MANAGEMENT
  else if (isPresetSet) {
    String action = doc["action"].as<String>();
    String msg;

    if (action == "create_preset") {
      if (_api->handleCreatePreset(payload, length, msg)) {
        publishLog("success", "Presets", "Programma creato");
        publishPresets();
      } else {
        publishLog("error", "Presets", msg.c_str());
      }
    } else if (action == "update_preset") {
      String id = doc["id"] | "";
      if (id != "" && _api->handleUpdatePreset(id, payload, length, msg)) {
        publishLog("success", "Presets", "Programma aggiornato");
        publishPresets();
      } else
        publishLog("error", "Presets", "Update fallito");
    } else if (action == "delete_preset") {
      String id = doc["id"] | "";
      if (id != "" && _api->handleDeletePreset(id, msg)) {
        publishLog("success", "Presets", "Programma eliminato");
        publishPresets();
      } else
        publishLog("error", "Presets", "Eliminazione fallita");
    } else if (action == "request_presets") {
      publishPresets();
    }
  }

  // 3. PID PARAMETERS
  else if (isPidSet) {
    uint64_t version = 0;
    if (!readPidVersion(doc.as<JsonObjectConst>(), version)) {
      DEBUG_PRINTLN("[MQTT] PID update dropped: 'ver' is not a valid integer");
      return;
    }

    if (doc.containsKey("reset") && doc["reset"] == true) {
      if (!_control->setPIDParameters(PID_KP, PID_KI, PID_KD, version)) {
        publishLog("warn", "Control", "Reset PID rifiutato (versione obsoleta)");
      } else {
        publishLog("success", "Control",
                   "Parametri PID ripristinati ai valori di default");
      }
    } else if (doc.containsKey("kp") && doc.containsKey("ki") &&
               doc.containsKey("kd")) {
      // Shared numeric reader; a non-numeric kp/ki/kd skips the update.
      float kp = 0.0f, ki = 0.0f, kd = 0.0f;
      if (readNumber(doc["kp"], kp) && readNumber(doc["ki"], ki) &&
          readNumber(doc["kd"], kd)) {
        if (_control->setPIDParameters(kp, ki, kd, version)) {
          publishLog("success", "Control", "Parametri PID aggiornati via MQTT");
        } else {
          publishLog("warn", "Control",
                     "PID rifiutato: guadagno fuori range 0-100 o versione "
                     "obsoleta");
        }
      } else {
        DEBUG_PRINTLN("[MQTT] PID update skipped: kp/ki/kd not numeric");
      }
    }
    publishPIDStatus(version, "ram");
  }

  // 4. HUMIDITY PI PARAMETERS
  else if (isHumPidSet) {
    uint64_t version = 0;
    if (!readPidVersion(doc.as<JsonObjectConst>(), version)) {
      DEBUG_PRINTLN("[MQTT] PI update dropped: 'ver' is not a valid integer");
      return;
    }
    if (doc.containsKey("reset") && doc["reset"] == true) {
      if (_control->setHumidityPIParameters(HUM_PI_KP, HUM_PI_KI, version)) {
        _lastHKp = HUM_PI_KP;
        _lastHKi = HUM_PI_KI;
        publishLog("success", "Control", "Parametri PI Umidità ripristinati");
      } else {
        publishLog("warn", "Control",
                   "Reset PI rifiutato (versione obsoleta)");
      }
    } else if (doc.containsKey("kp") && doc.containsKey("ki")) {
      // Shared numeric reader; a non-numeric kp/ki skips the update.
      float kp = 0.0f, ki = 0.0f;
      if (readNumber(doc["kp"], kp) && readNumber(doc["ki"], ki)) {
        if (_control->setHumidityPIParameters(kp, ki, version)) {
          _lastHKp = kp;
          _lastHKi = ki;
          publishLog("success", "Control", "Parametri PI Umidità aggiornati");
        } else {
          publishLog("warn", "Control",
                     "PI umidita' rifiutato: fuori range o versione obsoleta");
        }
      } else {
        DEBUG_PRINTLN("[MQTT] Humidity PI update skipped: kp/ki not numeric");
      }
    }
    publishPIDStatus(version, "status");
  }

  // 5. AUTOTUNE CONTROL
  // 4a. REMOTE RE-ARM. `confirm:true` is mandatory: a stray, empty or replayed
  // message must never close 230 V. The broker credential is the authority here,
  // and the action is logged and acked so there is a record of who did it.
  else if (isRearmSet) {
    StaticJsonDocument<192> rdoc;
    DeserializationError rerr = deserializeJson(rdoc, jsonBuffer, length);
    if (rerr != DeserializationError::Ok) {
      DEBUG_PRINTF("[REARM] parse err=%s len=%u cap=192\n", rerr.c_str(), length);
      publishLog("warn", "Rearm", "payload non valido");
      return;
    }
    const char *rid = rdoc["requestId"] | "";
    if (rdoc["confirm"].is<bool>() && rdoc["confirm"].as<bool>()) {
      _rearmPending = true;
      strncpy(_rearmId, rid, sizeof(_rearmId) - 1);
      _rearmId[sizeof(_rearmId) - 1] = '\0';
      DEBUG_PRINTLN("[MQTT] Riarmo remoto richiesto");
    } else {
      publishLog("warn", "Rearm", "richiesta senza confirm:true - ignorata");
      publishRearmAck(rid, false, "confirm:true mancante");
    }
  }

  else if (isUpdateSet) {
    // Device-pull only: this topic can ask the chamber to fetch and install a
    // signed manifest. It cannot carry firmware, and nothing is installed that
    // the compiled public key does not verify.
    StaticJsonDocument<256> req;
    if (deserializeJson(req, jsonBuffer, length) != DeserializationError::Ok) {
      publishLog("warn", "Update", "payload di richiesta non valido");
      return;
    }
    const char *requestId = req["requestId"] | "";
    const char *releaseId = req["releaseId"] | "";
    if (requestId[0] == '\0' || releaseId[0] == '\0') {
      publishLog("warn", "Update", "richiesta senza requestId o releaseId");
      return;
    }
    const uint32_t nowEpoch = (uint32_t)time(nullptr);
    // Say it out loud before touching the journal: a device whose SNTP reply has
    // not landed yet reports seconds since boot, and a lease timed against that
    // number is a request that will cancel itself after the reboot this flow
    // causes. The operator gets a refusal they can retry in two seconds, not an
    // ack that lies.
    const bool clockOk = UpdateJournal::clockIsValid(nowEpoch);
    const bool accepted =
        clockOk && updateManager.request(requestId, releaseId, nowEpoch,
                                        UPDATE_LEASE_SECONDS);
    if (!accepted)
      DEBUG_PRINTF("[UPD] refused: now=%lu lease_exp=%lu holder=[%s] state=%d\n",
                   (unsigned long)nowEpoch,
                   (unsigned long)updateJournal.leaseExpiresAt(),
                   updateJournal.requestId(), (int)updateJournal.state());

    StaticJsonDocument<256> ack;
    ack["requestId"] = requestId;
    ack["releaseId"] = releaseId;
    ack["accepted"] = accepted;
    ack["reason"] =
        accepted
            ? "lease granted"
            : (clockOk ? "lease vivo di un'altra richiesta"
                       : "clock not synced yet - retry in a few seconds");
    String ackBuffer;
    serializeJson(ack, ackBuffer);
    String ackTopic = String("chamber/") + netconf.deviceId() + "/update/ack";
    _mqttClient.publish(ackTopic.c_str(), ackBuffer.c_str(), false);

    publishLog(accepted ? "success" : "warn", "Update",
               accepted
                   ? "Aggiornamento richiesto"
                   : (clockOk ? "Richiesta aggiornamento rifiutata: lease attivo"
                              : "Richiesta aggiornamento rifiutata: orologio non sincronizzato"));
  }

  else if (isAutotuneSet) {
    String action = doc["action"] | "";
    String type = doc["type"] | "thermal";
    String msg;

    if (action == "start") {
      if (type == "thermal" || type == "temp") {
        if (_api->handleAutotuneStart(msg)) {
          publishLog("success", "Autotune",
                     "Calibrazione Termica avviata correttamente");
        } else {
          publishLog("error", "Autotune", msg.c_str());
        }
      } else if (type == "humidity" || type == "hum") {
        if (_api->handleHumidityAutotuneStart(msg)) {
          publishLog("success", "Autotune",
                     "Calibrazione Umidità avviata correttamente");
        } else {
          publishLog("error", "Autotune", msg.c_str());
        }
      }
    } else if (action == "abort") {
      if (type == "thermal" || type == "temp") {
        _api->handleAutotuneAbort(msg);
        publishLog("info", "Autotune", "Calibrazione Termica interrotta");
      } else if (type == "humidity" || type == "hum") {
        _api->handleHumidityAutotuneAbort(msg);
        publishLog("info", "Autotune", "Calibrazione Umidità interrotta");
      }
    }
  }

  // 6. UNMATCHED TOPIC: drop and log once. Never log payloads (may carry a
  // token) and never log credentials.
  else {
    DEBUG_PRINTF("[MQTT] Dropped message on unmatched topic: %s\n",
                 sTopic.c_str());
  }
}

void MqttManager::publishPresets() {
  if (!_mqttClient.connected())
    return;

  String json = _api->getPresetsJson();
  String topic = String("chamber/") + netconf.deviceId() + "/preset/list";

  // Publish with retain so clients get the list immediately on connect
  _mqttClient.publish(topic.c_str(), json.c_str(), true);

  DEBUG_PRINTLN("--- DEBUG: MQTT presets published ---");
}

void MqttManager::publishPIDParameters() {
  // Echo the version the device actually applied. This path runs when the
  // controller changed by itself (REST, panel, autotune commit); with ver = 0 the
  // browser compared it against a Date.now() watermark and rejected every such
  // message, so a tuning change made at the device never reached an open tab.
  publishPIDStatus(_control ? _control->getLastAppliedVersion() : 0, "status");
}

void MqttManager::publishPIDStatus(uint64_t clientVer, const char *status) {
  if (!_mqttClient.connected())
    return;

  float kp, ki, kd;
  _control->getPIDParameters(kp, ki, kd);

  StaticJsonDocument<512> doc;
  doc["kp"] = round(kp * 100) / 100.0;
  doc["ki"] = round(ki * 100) / 100.0;
  doc["kd"] = round(kd * 100) / 100.0;
  doc["ver"] = clientVer;
  doc["fw_seq"] = _control->getFwSeq();
  doc["status"] = status;

  // Add Humidity PI
  float h_kp, h_ki;
  uint64_t h_ver;
  _control->getHumidityPIParameters(h_kp, h_ki, h_ver);
  JsonObject h_pid = doc.createNestedObject("humidity_pid");
  h_pid["kp"] = round(h_kp * 100) / 100.0;
  h_pid["ki"] = round(h_ki * 100) / 100.0;

  // Boot flag: notify clients of firmware restart
  if (_isFirstPublishPostBoot) {
    doc["boot"] = true;
    _isFirstPublishPostBoot = false;
    DEBUG_PRINTLN("[PID] Boot flag set - first publish after restart");
  }

  String buffer;
  serializeJson(doc, buffer);
  String topic = String("chamber/") + netconf.deviceId() + "/pid/status";
  _mqttClient.publish(topic.c_str(), buffer.c_str(), true); // Retained

  DEBUG_PRINTF("[PID] Published status: ver=%llu, fw_seq=%u, status=%s\n",
               clientVer, _control->getFwSeq(), status);
}

bool MqttManager::consumeRearmRequest(char *idOut, size_t cap) {
  if (!_rearmPending)
    return false;
  _rearmPending = false;
  if (idOut && cap) {
    strncpy(idOut, _rearmId, cap - 1);
    idOut[cap - 1] = '\0';
  }
  _rearmId[0] = '\0';
  return true;
}

void MqttManager::publishRearmAck(const char *requestId, bool applied,
                                  const char *reason) {
  if (!_mqttClient.connected())
    return;
  StaticJsonDocument<192> doc;
  doc["requestId"] = requestId ? requestId : "";
  doc["applied"] = applied;
  doc["reason"] = reason ? reason : "";
  doc["pending_rearm"] = _control ? _control->isAwaitingRearm() : false;
  String buffer;
  serializeJson(doc, buffer);
  String topic = String("chamber/") + netconf.deviceId() + "/rearm/ack";
  _mqttClient.publish(topic.c_str(), buffer.c_str(), false);
}

void MqttManager::publishUpdateStatus() {
  if (!_mqttClient.connected())
    return;
  const UpdateState s = updateJournal.state();
  // Retained, so it is written on every change. The journal only moves on
  // operator action or during an update, so this is a handful of writes.
  _lastPublishedUpdateState = s;
  strncpy(_lastPublishedAvailable, updateManager.availableVersion(),
          sizeof(_lastPublishedAvailable) - 1);

  // Same retained-payload rule as publishStatus, and here the cause is a size
  // that was simply too small: all eleven fields plus the id/reason strings need
  // ~340 bytes, so serializeJson overflowed and update/status carried "{}" from
  // then on - the one topic an operator watches during an update. Measured
  // length on the board: ~300; 640 leaves room for the reason strings to grow.
  StaticJsonDocument<768> doc;
  doc["state"] = updateStateText(s);
  doc["release_id"] = updateJournal.releaseId();
  doc["request_id"] = updateJournal.requestId();
  doc["reason"] = updateJournal.reason();
  doc["boot_attempts"] = updateJournal.bootAttempts();
  doc["lease_expires_at"] = updateJournal.leaseExpiresAt();
  doc["device_id"] = netconf.deviceId();
  // What the device's own availability poll found. Read-only for the dashboard:
  // a release is not offered by the UI, it is reported by the device.
  doc["available_release"] = updateManager.availableRelease();
  doc["available_version"] = updateManager.availableVersion();
  doc["availability_reason"] = updateManager.availabilityReason();
  doc["installed_version"] = FIRMWARE_VERSION;
  doc["firmware_version"] = FIRMWARE_VERSION;
  // Where the chunked download actually is. A retained journal that says
  // "resuming image" without the offset left the operator staring at a spinner:
  // on 2027-01-02 the download had completed and nobody watching the dashboard
  // could tell progress from stall. image_size is 0 on a boot that never loaded
  // a manifest (skipped window): the UI must not divide by it.
  doc["image_offset"] = updateJournal.imageOffset();
  doc["image_size"] = updateManager.manifestSize();
  doc["stall_count"] = updateJournal.resumeStalls();

  String buffer;
  serializeJson(doc, buffer);
  String topic = String("chamber/") + netconf.deviceId() + "/update/status";
  _mqttClient.publish(topic.c_str(), buffer.c_str(), true);
}

void MqttManager::publishAck(const char *msgId, const char *kind, bool applied,
                             const char *reason) {
  if (!_mqttClient.connected())
    return;
  StaticJsonDocument<256> doc;
  doc["msgId"] = msgId ? msgId : "";
  doc["kind"] = kind ? kind : "unknown";
  doc["applied"] = applied;
  if (reason && reason[0])
    doc["reason"] = reason;
  doc["device_id"] = netconf.deviceId();
  String buffer;
  serializeJson(doc, buffer);
  String topic = String("chamber/") + netconf.deviceId() + "/set/ack";
  // Not retained: an ack is about one command, not the current world state.
  _mqttClient.publish(topic.c_str(), buffer.c_str(), false);
}

void MqttManager::publishStatus(float temp, float hum, bool heater,
                                bool humidifier, const char *mode) {
  if (!_mqttClient.connected())
    return;

  if (millis() - _lastStatusPublish > MQTT_STATUS_INTERVAL) {
    _lastStatusPublish = millis();
    DynamicJsonDocument doc(2048);
    doc["temperature"] = temp;
    doc["humidity"] = hum;
    doc["heater"] = heater;
    doc["humidifier"] = humidifier;
    doc["mode"] = mode;
    doc["device_id"] = netconf.deviceId();
    // A remote operator must see the same truth the panel shows: after a reboot
    // the targets are back and the outputs are not.
    doc["pending_rearm"] = _control->isAwaitingRearm();
    doc["ip"] = WiFi.localIP().toString();
    doc["uptime"] = uptimeSeconds();
    doc["version"] = FIRMWARE_VERSION;
    // Boot observability: WHY the device last restarted and how often it has.
    doc["reset_reason"] = bootReporter.reason();
    doc["reboot_count"] = bootReporter.count();
    doc["sensor"] = "SHT40";
    doc["rssi"] = WiFi.RSSI();
    doc["heater_power"] = HEATER_TOTAL_POWER;

    // Calculate energy (Wh) = P(W) * t(h)
    // heaterOnTime is in ms, so t(h) = heaterOnTime / 3600000
    unsigned long heaterMs = _safety->getHeaterOnTime();
    float cycleWh = (HEATER_TOTAL_POWER * heaterMs) / 3600000.0f;
    doc["cycle_energy"] = cycleWh;
    doc["cycle_cost"] = (cycleWh / 1000.0f) * ENERGY_COST_KWH;

    // PID Debugging
    float p, i, d, out;
    _control->getPIDDebug(p, i, d, out);
    JsonObject pidDebug = doc.createNestedObject("pid_debug");
    pidDebug["p"] = p;
    pidDebug["i"] = i;
    pidDebug["d"] = d;
    pidDebug["output"] = out;

    // Humidity Debug
    float h_dc, h_int;
    _control->getHumidityDebug(h_dc, h_int);
    JsonObject humDebug = doc.createNestedObject("humidity_debug");
    humDebug["dc"] = round(h_dc * 10) / 10.0;
    humDebug["int"] = round(h_int * 10) / 10.0;

    JsonObject setpoints = doc.createNestedObject("setpoints");
    setpoints["temperature"] = _control->getTemperatureSetpoint();
    setpoints["humidity"] = _control->getHumiditySetpoint();

    JsonObject limits = doc.createNestedObject("limits");
    limits["tempMax"] = TEMP_SAFETY_MAX;
    limits["tempMin"] = TEMP_SAFETY_MIN;
    limits["heaterTimeout"] = MAX_HEATER_ON_TIME / 60000;

    JsonObject activeProg = doc.createNestedObject("active_program");
    bool isActive = _control->isProgramActive();
    activeProg["active"] = isActive;
    if (isActive) {
      activeProg["name"] = _control->getProgramName();
      activeProg["remaining"] = _control->getProgramRemainingSeconds();
    }

    DEBUG_PRINTF(
        "--- DEBUG: MQTT status publishing. programActive: %d, name: %s ---\n",
        isActive, isActive ? _control->getProgramName().c_str() : "N/A");

    // Autotune Status Integration
    JsonObject atStatus = doc.createNestedObject("autotune");
    bool thermalRunning = autotune.isRunning();

    // Only the thermal side exists; the humidity branch reported a fake 50%.
    atStatus["running"] = thermalRunning;
    atStatus["type"] = thermalRunning ? "thermal" : "none";

    if (thermalRunning) {
      atStatus["state"] = autotune.getStateString();
      atStatus["progress"] = autotune.getProgress();
    } else {
      atStatus["state"] = "Idle";
      atStatus["progress"] = 0;
    }

    String buffer;
    serializeJson(doc, buffer);
    // /status is RETAINED. A DynamicJsonDocument that failed to allocate
    // serializes to "{}", and a truncated one to whatever fit - either way that
    // payload is then handed to every future subscriber, including a dashboard
    // that will render "no data" forever if the heap stays tight. Publish only
    // something that can actually describe the device.
    if (buffer.length() < 128) {
      DEBUG_PRINTLN("[MQTT] payload status incompleto, non pubblico (retained)");
      return;
    }
    String topic = String("chamber/") + netconf.deviceId() + "/status";
    _mqttClient.publish(topic.c_str(), buffer.c_str(), true);
  }
}

void MqttManager::publishLog(const char *level, const char *component,
                             const char *message) {
  if (!_mqttClient.connected())
    return;
  StaticJsonDocument<256> doc;
  doc["level"] = level;
  doc["component"] = component;
  doc["message"] = message;
  char buffer[256];
  serializeJson(doc, buffer);
  String topic = String("chamber/") + netconf.deviceId() + "/log";
  _mqttClient.publish(topic.c_str(), buffer, false);
}

void MqttManager::publishMetrics() {
  if (!_mqttClient.connected())
    return;

  StaticJsonDocument<256> doc;
  doc["pid_writes"] = _control->metrics.totalWrites;
  doc["pid_errors"] = _control->metrics.failedWrites;
  doc["nvs_crc_errors"] = _control->metrics.crcErrors;
  doc["fw_seq"] = _control->getFwSeq();

  String buffer;
  serializeJson(doc, buffer);
  String topic = String("chamber/") + netconf.deviceId() + "/metrics";
  _mqttClient.publish(topic.c_str(), buffer.c_str(), false);

  DEBUG_PRINTF("[Metrics] Published: writes=%u, errors=%u, crc_errors=%u\n",
               _control->metrics.totalWrites, _control->metrics.failedWrites,
               _control->metrics.crcErrors);
}
