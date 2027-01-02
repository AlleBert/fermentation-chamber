#ifndef DISPLAY_MANAGER_H
#define DISPLAY_MANAGER_H

#include "LongPressReset.h"
#include <TFT_eSPI.h>

class DisplayManager {
public:
  DisplayManager();

  void begin();
  // `emergency` is the latched safety state and `reason` the text that caused
  // it; both are drawn as a full-width banner. The latch is only clearable at
  // the device, by holding the master button (see consumeSafetyResetRequest).
  void setData(float temp, float hum, float targetTemp, float targetHum,
               bool heater, bool humidifier, bool systemOn, bool wifi,
               const char *mode, bool emergency = false,
               const char *reason = "");
  void update();

  // True once per completed 3 s hold. main.cpp consumes it and clears the
  // latch; the class never touches safety state itself.
  bool consumeSafetyResetRequest() {
    bool requested = _safetyResetRequest;
    _safetyResetRequest = false;
    return requested;
  }
  void calibrateTouch();
  bool getTouch(uint16_t &x, uint16_t &y);
  TFT_eSPI *getTft() { return &tft; }

private:
  TFT_eSPI tft;

  // Stato corrente
  float _temp = 0;
  float _hum = 0;
  float _tTemp = 0;
  float _tHum = 0;
  float _lastTempTarget = 20.0f;
  float _lastHumTarget = 50.0f;
  bool _heater = false;
  bool _humidifier = false;
  bool _systemOn = false;
  bool _wifi = false;
  bool _programActive = false;
  bool _emergency = false;
  bool _bannerShown = false;
  // The re-arm prompt is drawn from control.isAwaitingRearm(), which main.cpp
  // never passes in: without this cache a REMOTE re-arm (web page, MQTT) changed
  // nothing the redraw gate could see, and the band stayed painted until an
  // unrelated event forced a full dashboard redraw.
  bool _awaitingRearm = false;
  char _mode[16] = "AUTO";
  char _emergencyReason[48] = {0};

  // Re-arm gesture: a 3 s hold, rate-limited to one request per 10 s.
  LongPressReset _rearmHold = LongPressReset(3000, 10000);
  bool _safetyResetRequest = false;
  // Touch polling debounce. The old code called delay(150) inside update(),
  // which ran on the same task as the control loop: one touch cost the control
  // loop 150 ms.
  unsigned long _nextTouchMs = 0;

  // True when all three sprite buffers were allocated. A failed allocation is
  // not a crash (the vendored TFT_eSPI returns early when !_created); the cost
  // is a region that stops refreshing, so begin() logs it instead.
  bool _spritesUsable = false;

  // Region test shared by the hold gesture and the tap dispatch.
  bool inPowerRegion(uint16_t x, uint16_t y) const;
  // The re-arm band itself is a hold target: mirroring drawEmergencyBanner()'s
  // geometry. It runs before the tap dispatch, so while a hold is owed, the band
  // outranks whatever card control sits underneath it.
  bool inBannerRegion(uint16_t x, uint16_t y) const;

  // Stato per redraw chirurgico (evita flickers)
  bool _lastHeater = false;
  bool _lastHumidifier = false;
  bool _lastSystemOn = false;

  // Sprite per aggiornamenti rapidi senza flicker
  TFT_eSprite _spr = TFT_eSprite(&tft);
  TFT_eSprite _headSpr = TFT_eSprite(&tft);
  TFT_eSprite _ctrlSpr = TFT_eSprite(&tft);

  int _lastMinute = -1;

  // Cache Layout (Calcolati dinamicamente)
  int _headerH = 0;
  int _footerH = 0;

  // Funzioni di disegno
  void drawDashboard(bool force = false);
  void drawHeader();
  void drawFooter();
  void drawCard(bool isTemp, bool forceStructure = false,
                bool forceFooter = false, bool forceValue = false);
  void drawStatusDot(int x, int y, bool connected);
  void drawEmergencyBanner();
  void handleTouch(uint16_t x, uint16_t y);
};

#endif