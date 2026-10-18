#ifndef API_HANDLER_H
#define API_HANDLER_H

#include "ControlLogic.h"
#include "HardwareManager.h"
#include "NetworkManager.h"
#include "SafetyManager.h"
#include <Arduino.h>
#include <ArduinoJson.h>
#include <functional>

class APIHandler {
public:
  APIHandler(HardwareManager *hw, ControlLogic *ctrl, SafetyManager *safety);

  // Status API
  String getStatusJson(NetworkManager *network);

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

  typedef std::function<void()> SyncCallback;
  void onSyncRequired(SyncCallback cb) { syncCb = cb; }

private:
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
  bool savePresets(const JsonDocument &doc);
};

#endif // API_HANDLER_H
