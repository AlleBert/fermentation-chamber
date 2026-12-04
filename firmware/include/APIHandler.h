#ifndef API_HANDLER_H
#define API_HANDLER_H

#include "ApiQueue.h"
#include "ControlLogic.h"
#include "HardwareManager.h"
#include "NetworkLink.h"
#include "SafetyManager.h"
#include <Arduino.h>
#include <ArduinoJson.h>
#include <functional>

class APIHandler {
public:
  APIHandler(HardwareManager *hw, ControlLogic *ctrl, SafetyManager *safety);

  // Status API
  String getStatusJson(NetworkLink *network);

  // Boot-time filesystem outcome, surfaced rather than left in the serial log.
  void setFsStatus(bool mounted, bool formatted) {
    _fsMounted = mounted;
    _fsFormatted = formatted;
  }

  // Command handlers
  // Each returns true on success, false on failure
  // responseMsg is populated with a user-friendly message
  bool handleSetSetpoints(uint8_t *data, size_t len, String &responseMsg);
  bool handleSetHeater(uint8_t *data, size_t len, String &responseMsg);
  bool handleSetHumidifier(uint8_t *data, size_t len, String &responseMsg);
  bool handleSetMode(uint8_t *data, size_t len, String &responseMsg);
  bool handleSetPID(uint8_t *data, size_t len, String &responseMsg);
  bool handleSetHumidityPID(uint8_t *data, size_t len, String &responseMsg);

  // Autotune API
  String getAutotuneStatusJson();
  bool handleAutotuneStart(String &responseMsg);
  bool handleAutotuneAbort(String &responseMsg);
  String getAutotuneResultsJson();
  String getAutotuneLogCsv();

  // Humidity Autotune API
  String getHumidityAutotuneStatusJson();
  bool handleHumidityAutotuneStart(String &responseMsg);
  bool handleHumidityAutotuneAbort(String &responseMsg);
  String getHumidityAutotuneResultsJson();

  // Update progress for the dashboard: state, release, reason, boot attempts.
  String getUpdateStatusJson();

  // Preset Management API
  String getPresetsJson();
  bool handleCreatePreset(uint8_t *data, size_t len, String &responseMsg);
  bool handleUpdatePreset(const String &id, uint8_t *data, size_t len,
                          String &responseMsg);
  bool handleDeletePreset(const String &id, String &responseMsg);

  // Runtime Program Commands
  bool handleStartProgram(uint8_t *data, size_t len, String &responseMsg);
  bool handleStopProgram(String &responseMsg);

  // Safety
  bool handleResetSafety(String &responseMsg);
  bool handleSaveConfig(uint8_t *data, size_t len, String &responseMsg);
  bool handleRearm(String &responseMsg);

  // Applies everything the network task queued. Must be called from the Arduino
  // loop task: this is where ControlLogic, HardwareManager, SafetyManager and
  // LittleFS are touched. Returns the number of operations applied.
  unsigned int drainQueue();

  // Network provisioning. The read view never contains a secret: the passwords
  // are reported as set/unset, because this endpoint is reachable by anyone who
  // can open the page, and a leaked WiFi key is worse than a leaked SSID.
  String getConfigJson();

  // Why the last drained operation was refused, empty if none was. main.cpp
  // forwards it to the MQTT log so a deferred rejection is still visible.
  const String &lastRejection() const { return _lastRejection; }
  unsigned int queuedOperations() const { return _queue.size(); }
  uint32_t droppedOperations() const { return _queue.dropped(); }

  typedef std::function<void()> SyncCallback;
  void onSyncRequired(SyncCallback cb) { syncCb = cb; }

private:
  ApiQueue _queue;

  // The reply a caller gets for a queued mutation. Validation failures are still
  // answered synchronously with 400; this only says the request was accepted,
  // not that the state changed - see docs/API.md.
  static const char *queuedMessage() { return "Accettato: applicato al prossimo ciclo"; }

  bool _fsMounted = false;
  bool _fsFormatted = false;
  SyncCallback syncCb = nullptr;
  void triggerSync() {
    if (syncCb)
      syncCb();
  }
  HardwareManager *hardware;
  ControlLogic *control;
  SafetyManager *safety;

  String getModeString(ControlMode mode);

  // Preset helpers
  bool loadPresets(JsonDocument &doc);

  // Mutations moved off the network task (see ApiQueue.h).
  bool applyCreatePreset(const uint8_t *data, size_t len, String &responseMsg);
  bool applyUpdatePreset(const char *id, uint8_t *data, size_t len,
                         String &responseMsg);
  bool applyDeletePreset(const char *id, String &responseMsg);
  static bool copyPresetBody(ApiOp &op, const uint8_t *data, size_t len);
  static bool validatePIDShape(float kp, float ki, float kd);
  static void copyInto(char *dst, size_t cap, const char *src);
  String _lastRejection;
  String _scratch;
  bool _configPending = false;
  NetConfig _configDraft;
  bool savePresets(const JsonDocument &doc);
};

#endif // API_HANDLER_H
