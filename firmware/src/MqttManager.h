#ifndef MQTT_MANAGER_H
#define MQTT_MANAGER_H

#include "Config.h"
#include "UpdateJournal.h"
#include <Arduino.h>
#include <PubSubClient.h>
#include <WiFiClientSecure.h>

class ControlLogic;
class HardwareManager;
class APIHandler;
class SafetyManager;

class MqttManager {
public:
  MqttManager(ControlLogic *control, HardwareManager *hardware, APIHandler *api,
              SafetyManager *safety);
  void begin();
  void update();

  // This board has 320 KB of DRAM and no PSRAM, and mbedTLS wants two 16 KB
  // record buffers per live TLS session: an MQTT session plus a GitHub update
  // fetch cannot coexist (the update handshake died with
  // "SSL - Memory allocation failed" at 59 KB free heap). The update transport
  // therefore borrows the memory: suspendTls() drops the broker session for
  // the duration of one fetch/install pass, resumeTls() lets the normal
  // reconnect logic bring it back. The retained availability LWT blips
  // offline/online once per update - cheaper than an update that never works.
  void suspendTls();
  void resumeTls();
  void loop();

  bool isConnected();
  // Largest contiguous block around the most recent FAILED broker TLS attempt (0 if
  // none this boot). The update transport consults this before spending its own
  // handshake: arduino's teardown frees asynchronously, so sampling the heap from the
  // fetch path still reports the healthy pre-handshake number while the block that
  // TLS verification actually needs is already gone.
  uint32_t lastTlsAttemptMaxBlock() const;
  void publishUpdateStatus();

  // True once when a re-arm was requested over MQTT. The id of the request is
  // copied out so the ack can name it.
  bool consumeRearmRequest(char *idOut, size_t cap);
  void publishRearmAck(const char *requestId, bool applied, const char *reason);
  void publishAck(const char *msgId, const char *kind, bool applied,
                  const char *reason);
  void publishStatus(float temp, float hum, bool heater, bool humidifier,
                     const char *mode);
  void publishLog(const char *level, const char *component,
                  const char *message);
  void publishPIDParameters();
  void publishPIDStatus(uint64_t clientVer, const char *status);
  void publishPresets();
  void publishMetrics();

private:
  ControlLogic *_control;
  HardwareManager *_hardware;
  APIHandler *_api;
  SafetyManager *_safety;

  WiFiClientSecure _wifiClient;
  PubSubClient _mqttClient;

  // Connection timing

  unsigned long _lastReconnectAttempt;
  unsigned long _reconnectBackoffMs = MQTT_RECONNECT_BASE_MS;
  unsigned long _lastStatusPublish;

  // internal methods
  boolean reconnect();
  void callback(char *topic, byte *payload, unsigned int length);
  void setupTls();

  // PID sync tracking
  float _lastKp, _lastKi, _lastKd;
  float _lastHKp, _lastHKi;

  // Boot flag for firmware restart detection
  bool _isFirstPublishPostBoot;
  UpdateState _lastPublishedUpdateState = UpdateState::IDLE;
  char _lastPublishedAvailable[24] = {0};
  bool _tlsSuspended = false;
  // Recovery reboots spent because a failed handshake left no contiguous block for
  // the next one. Cleared on the first successful connection.
  unsigned char _tlsStarveReboots = 0;
  // Largest contiguous block left by the most recent FAILED broker TLS attempt. The
  // update transport reads this instead of sampling the heap itself: arduino's TLS
  // teardown frees its buffers asynchronously, so a sample taken at the top of the
  // boot window still reports the pre-handshake 55 KB and hides the damage.
  uint32_t _lastMqttMaxBlock = 0;
  bool _rearmPending = false;
  char _rearmId[32] = {0};

  // Metrics timing
  unsigned long _lastMetricsPublish;
};

#endif
