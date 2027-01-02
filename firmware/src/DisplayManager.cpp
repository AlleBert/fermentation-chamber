#include "DisplayManager.h"
#include "ControlLogic.h"
#include "Icons.h" // Include delle icone XBM e vettoriali
#include <Arduino.h>
#include <vector>

extern ControlLogic control;
extern bool systemOperational;

// Nessuno storage log sul display per ora

// Colori personalizzati basati sul prototipo (RGB565 Calcolati)
#define CLR_ROSE 0xD473       // #D48C9E
#define CLR_ROSE_LIGHT 0xF7BE // #FCEFF2
#define CLR_SAND 0xB44D       // #B08968
#define CLR_SAND_DARK 0x938A  // #967253
#define CLR_CREAM 0xFFDF      // #FDFBF7
#define CLR_GRAY_800 0x1946   // #1F2937
#define CLR_GRAY_500 0x6B8F   // #6B7280
#define CLR_GRAY_400 0x9D15   // #9CA3AF
#define CLR_GRAY_200 0xE71C   // #E5E7EB
#define CLR_GRAY_100 0xF79E   // #F3F4F6
#define CLR_SUCCESS 0x15D0    // #10B981
#define CLR_ERROR 0xEA28      // #EF4444
#define CLR_WHITE 0xFFFF
#define CLR_BLACK 0x0000
#define CLR_GLASS_BG 0xFFFF
#define CLR_GLASS_BORDER 0xFFFF

#include <time.h>

static unsigned long _lastHeaderUpdate = 0;

DisplayManager::DisplayManager() : tft(TFT_eSPI()) {}

void DisplayManager::begin() {
  DEBUG_PRINTLN("Inizializzazione Display ILI9844...");
  tft.init();
  tft.setRotation(1); // Landscape 480x320

  // Touch calibration (dati già calcolati)
  uint16_t calData[5] = {313, 3587, 305, 3431, 7};
  tft.setTouch(calData);

  // Imposta font di base
  tft.setTextFont(1);

  // Prepara gli sprite. Un'allocazione fallita non e' un crash (TFT_eSPI esce
  // subito quando il buffer non c'e'), ma una zona che non si aggiorna piu':
  // va detto, perche' e' l'unico indizio che il heap era finito.
  if (_spr.createSprite(200, 60) == nullptr ||
      _headSpr.createSprite(300, 32) == nullptr ||
      _ctrlSpr.createSprite(220, 80) == nullptr) {
    // Not a crash: every TFT_eSprite draw returns early while !_created. The
    // cost is a region that keeps the pixels it had and never refreshes, which
    // an operator would read as a stale sensor value. Say so once, at boot.
    _spritesUsable = false;
    DEBUG_PRINTLN("WARNING: display sprite allocation failed - the card value "
                  "and footer areas will NOT refresh");
  } else {
    _spritesUsable = true;
  }

  tft.fillScreen(CLR_CREAM);
  DEBUG_PRINTLN("Display, Touch e Sprite inizializzati.");
}

void DisplayManager::setData(float temp, float hum, float targetTemp,
                             float targetHum, bool heater, bool humidifier,
                             bool systemOn, bool wifi, const char *mode,
                             bool emergency, const char *reason) {
  bool isFirstRun = (_headerH == 0);

  // Calcolo altezze dinamiche se non ancora fatto
  if (isFirstRun) {
    tft.setFreeFont(&FreeSans9pt7b);
    _headerH = tft.fontHeight() +
               16; // Altezza minima: font + padding (8 sopra, 8 sotto)
    _footerH = 44;
  }

  // Aggiorna solo se necessario per performance
  // Il cambio di systemOn viene gestito chirurgicamente nel blocco successivo
  const bool awaiting = control.isAwaitingRearm();
  bool awaitingChanged = (awaiting != _awaitingRearm);
  bool emergencyChanged = (emergency != _emergency);
  bool reasonChanged = emergency && strcmp(reason, _emergencyReason) != 0;
  bool forceRedraw = isFirstRun || (strcmp(mode, _mode) != 0);

  // Check if program state changed BEFORE entering the update block
  bool programActive = control.isProgramActive();
  bool programChanged = (programActive != _programActive);

  // The actuator state and the latch used to be outside the redraw gate, so a
  // heater that switched did not reach the panel until something else changed.
  if (forceRedraw || temp != _temp || hum != _hum || targetTemp != _tTemp ||
      targetHum != _tHum || wifi != _wifi || programChanged ||
      emergencyChanged || reasonChanged || awaitingChanged ||
      heater != _heater || humidifier != _humidifier) {

    bool tempChanged = (temp != _temp || targetTemp != _tTemp ||
                        systemOn != _systemOn || forceRedraw);
    bool humChanged = (hum != _hum || targetHum != _tHum ||
                       systemOn != _systemOn || forceRedraw);
    bool wifiChanged = (wifi != _wifi || forceRedraw);

    // Salva stati precedenti per redraw chirurgico
    bool oldHeater = _heater;
    bool oldHumidifier = _humidifier;
    bool oldSystemOn = _systemOn;
    float oldTtemp = _tTemp;
    float oldThum = _tHum;
    float oldTemp = _temp;
    float oldHum = _hum;

    bool programActive = control.isProgramActive();
    bool programChanged = (programActive != _programActive);
    _temp = temp;
    _hum = hum;
    _tTemp = targetTemp;
    _tHum = targetHum;
    _systemOn = systemOn;
    _awaitingRearm = awaiting;
    _programActive = programActive; // NEW: track program state
    _mode[0] = '\0';
    strncat(_mode, mode, sizeof(_mode) - 1);
    _heater = heater;
    _humidifier = humidifier;
    _wifi = wifi;
    _emergency = emergency;
    if (reason && reason[0]) {
      strncpy(_emergencyReason, reason, sizeof(_emergencyReason) - 1);
      _emergencyReason[sizeof(_emergencyReason) - 1] = '\0';
    } else {
      _emergencyReason[0] = '\0';
    }

    if (forceRedraw || programChanged) {
      DEBUG_PRINTF("--- DEBUG: Display redraw triggered. forceRedraw: %d, "
                   "programChanged: %d, active: %d ---\n",
                   forceRedraw, programChanged, programActive);
      drawDashboard(true);
    } else if (wifiChanged || emergencyChanged) {
      drawHeader();
      if (emergencyChanged)
        drawEmergencyBanner();
    }

    // Unifichiamo la logica: le card vengono aggiornate sempre qui
    // Se è cambiato lo stato globale o il riscaldatore/umidificatore,
    // forziamo un redraw della struttura (sfondo/icone)
    bool forceTempStruct = (systemOn != oldSystemOn || heater != oldHeater ||
                            isFirstRun || forceRedraw);
    bool forceHumStruct =
        (systemOn != oldSystemOn || humidifier != oldHumidifier || isFirstRun ||
         forceRedraw);

    // Se è cambiato solo il target, aggiorniamo solo il footer (più veloce)
    bool forceTempFooter = (targetTemp != oldTtemp || forceTempStruct);
    bool forceHumFooter = (targetHum != oldThum || forceHumStruct);

    // Se è cambiato il valore letto dai sensori
    bool forceTempValue = (temp != oldTemp || forceTempStruct);
    bool forceHumValue = (hum != oldHum || forceHumStruct);

    if (forceTempValue || forceTempFooter)
      drawCard(true, forceTempStruct, forceTempFooter, forceTempValue);
    if (forceHumValue || forceHumFooter)
      drawCard(false, forceHumStruct, forceHumFooter, forceHumValue);

    // The banner is drawn LAST and it is drawn OVER the cards on purpose. The
    // cards start at _headerH + 12 and the band occupies _headerH .. +30, so
    // painting the band first (the old order) buried two thirds of its text
    // behind the card tops: on the device the operator saw an unreadable smear
    // behind the temperature card. Whichever of the events below can repaint a
    // card structure, or moves the band's own state, asks for the band again.
    if (forceTempStruct || forceHumStruct || emergencyChanged || reasonChanged ||
        awaitingChanged || forceRedraw || programChanged)
      drawEmergencyBanner();
  }
}

void DisplayManager::update() {
  uint16_t x, y;

  // Aggiorna l'header solo quando cambia il minuto (meno tearing)
  time_t now;
  struct tm timeinfo;
  time(&now);
  localtime_r(&now, &timeinfo);

  if (timeinfo.tm_min != _lastMinute) {
    drawHeader();
    // Self-guarded: returns without painting when neither the latch nor a re-arm
    // hold is owed. Keeping only the `_emergency` case here was half of the
    // stale-band problem: the re-arm prompt refreshed once and was then left to
    // the cards to overwrite.
    drawEmergencyBanner();
  }

  // The old code did delay(150) here. update() runs on the same task as the
  // control loop, so every touch stole 150 ms from it; a timestamp costs none.
  unsigned long nowMs = millis();
  bool pressed = getTouch(x, y);

  if (!pressed) {
    _rearmHold.update(false, nowMs);
    _nextTouchMs = nowMs + 50;
    return;
  }

  // While the latch is up, the master button is not a toggle: the heater must
  // not be able to come back on with a brush of a finger. The region becomes
  // the re-arm gesture instead, and it needs a 3 s hold.
  const bool holdOwed = _emergency || control.isAwaitingRearm();
  if (holdOwed && (inPowerRegion(x, y) || inBannerRegion(x, y))) {
    if (_rearmHold.update(true, nowMs)) {
      _safetyResetRequest = true;
      DEBUG_PRINTLN("[DISP] Riarmo di emergenza richiesto (hold 3s)");
    }
    return;
  }
  _rearmHold.update(false, nowMs);

  if (nowMs < _nextTouchMs)
    return;
  _nextTouchMs = nowMs + 250;

  handleTouch(x, y);
}

bool DisplayManager::inBannerRegion(uint16_t x, uint16_t y) const {
  (void)x;  // the band spans the whole panel width
  // Mirrors the fillRect in drawEmergencyBanner(): the strip under the header.
  return _bannerShown && y >= _headerH && y < _headerH + 30;
}

bool DisplayManager::inPowerRegion(uint16_t x, uint16_t y) const {
  // Mirrors the geometry drawFooter() paints and handleTouch() dispatches on.
  int powerW = control.isProgramActive() ? 280 : 120;
  int powerX = (480 - powerW) / 2;
  int footerTopY = 320 - _footerH;
  int powerY = footerTopY + (_footerH - 36) / 2;
  return x > powerX && x < powerX + powerW && y > powerY && y < powerY + 36;
}

void DisplayManager::drawEmergencyBanner() {
  const bool awaiting = control.isAwaitingRearm();
  // Nothing outstanding: clear the band, otherwise the old banner stays painted
  // on the panel after a successful re-arm.
  if (!_emergency && !awaiting) {
    if (_bannerShown) {
      tft.fillRect(0, _headerH, 480, 30, CLR_CREAM);
      _bannerShown = false;
    }
    return;
  }
  _bannerShown = true;

  if (!_emergency) {
    // Reboot re-arm prompt. Same physical gesture as clearing a latch, because
    // it is the same question: is a human standing here, meaning this?
    tft.fillRect(0, _headerH, 480, 30, CLR_SAND);
    tft.setTextColor(CLR_GRAY_800);
    tft.setTextDatum(ML_DATUM);
    // "QUI" because the band itself is now a hold target, and short because the
    // previous line ("PREMI 3s PER RIATTIVARE" + "target ripristinati, uscite
    // spente") measured ~600 px against a 480 px panel: the second phrase was
    // clipped off the right edge even when nothing covered the band.
    tft.setFreeFont(&FreeSansBold9pt7b);
    tft.drawString("RIARMO: TIENI 3s QUI", 10, _headerH + 15, 1);
    tft.setFreeFont(&FreeSans9pt7b);
    int used = tft.textWidth("RIARMO: TIENI 3s QUI", 1);
    tft.drawString("uscite spente", 10 + used + 14, _headerH + 15, 1);
    tft.setTextDatum(TL_DATUM);
    return;
  }

  // Full-width red bar under the header: the latch has to be impossible to miss
  // on a panel that sits on the chamber, and it has to say what to do about it.
  int y = _headerH;
  tft.fillRect(0, y, 480, 30, CLR_ERROR);
  tft.setTextColor(CLR_WHITE);
  tft.setTextDatum(ML_DATUM);
  char line[96];
  snprintf(line, sizeof(line), "EMERGENZA: %s",
           _emergencyReason[0] ? _emergencyReason : "sistema bloccato");
  // The reason can carry a temperature with a degree sign; clip rather than let
  // it run under the instruction text.
  line[sizeof(line) - 1] = '\0';
  tft.setFreeFont(&FreeSansBold9pt7b);
  tft.drawString(line, 10, y + 15, 1);
  int used = tft.textWidth(line, 1);
  tft.setFreeFont(&FreeSans9pt7b);
  tft.drawString("Tieni 3s per riarmare", 10 + used + 14, y + 15, 1);
  tft.setTextDatum(TL_DATUM);
}

void DisplayManager::drawDashboard(bool force) {
  if (force) {
    tft.fillScreen(CLR_CREAM);
  }
  drawFooter();
  drawHeader();
  // The banner is NOT drawn here: setData paints the cards after this returns,
  // and the band must end up on top of them. setData calls drawEmergencyBanner()
  // last. (Calling it here too double-painted the band under the cards, which is
  // how the re-arm prompt became unreadable.)
}

void DisplayManager::drawHeader() {
  // Pulisci l'intero header con il colore Cream
  tft.fillRect(0, 0, 480, _headerH, CLR_CREAM);

  // Titolo fisso
  tft.setFreeFont(&FreeSansBold9pt7b);
  tft.setTextColor(CLR_GRAY_800);
  tft.setCursor(12, (_headerH / 2) + 6);
  tft.print("Climate Control");

  // --- SEZIONE DATA E ORA CON SPRITE (Zero flicker) ---
  _headSpr.fillSprite(CLR_CREAM);
  _headSpr.setFreeFont(&FreeSansBold9pt7b);
  _headSpr.setTextColor(CLR_GRAY_800);

  time_t now;
  struct tm timeinfo;
  time(&now);
  localtime_r(&now, &timeinfo);

  char dateTimeStr[32];
  strftime(dateTimeStr, sizeof(dateTimeStr), "%H:%M  -  %d/%m/%Y", &timeinfo);
  _lastMinute = timeinfo.tm_min;

  int textW = _headSpr.textWidth(dateTimeStr);
  _headSpr.setCursor(300 - textW - 40, 23); // Centrato nello sprite
  _headSpr.print(dateTimeStr);

  _headSpr.pushSprite(480 - 300, 0);

  // Bollino di stato (sempre disegnato per sicurezza)
  drawStatusDot(460, _headerH / 2, _wifi);
}

void DisplayManager::drawStatusDot(int x, int y, bool connected) {
  tft.fillCircle(x, y, 6, connected ? CLR_SUCCESS : CLR_ERROR);
  // Un piccolo bordo per renderlo più "Apple-ish"
  tft.drawCircle(x, y, 7, CLR_WHITE);
}

void DisplayManager::drawCard(bool isTemp, bool forceStructure,
                              bool forceFooter, bool forceValue) {
  // Proporzioni Responsive
  int cardW = (480 * 46) / 100; // 46% della larghezza
  int marginX = (480 - (2 * cardW)) / 3;
  int x = isTemp ? marginX : (2 * marginX + cardW);
  int y = _headerH + 12; // Un po' di padding sotto l'header
  int w = cardW;
  int h = 320 - _headerH - _footerH - 24; // Spazio restante meno paddings

  bool isOff = (isTemp ? _tTemp : _tHum) < 0.1f;
  int centerX = x + w / 2;
  uint16_t primaryColor = isTemp ? CLR_ERROR : CLR_SUCCESS;
  uint16_t textColor = isOff ? CLR_GRAY_400 : CLR_GRAY_800;

  if (forceStructure) {
    tft.fillRoundRect(x, y, w, h, 20, CLR_WHITE);
    tft.drawRoundRect(x, y, w, h, 20, CLR_GRAY_200);

    // === CARD HEADER ===
    bool active = _systemOn && (isTemp ? _heater : _humidifier);
    int dotX = x + 23;
    int dotY = y + 23;
    if (active) {
      const unsigned char *icon = isTemp ? icon_fire_bits : icon_drop_bits;
      tft.drawXBitmap(dotX - 8, dotY - 8, icon, 16, 16, primaryColor);
    } else {
      tft.fillCircle(dotX, dotY, 4, CLR_GRAY_200);
    }

    tft.setFreeFont(&FreeSans9pt7b);
    tft.setTextColor(isOff ? CLR_GRAY_400 : CLR_GRAY_500);
    tft.setCursor(x + 40, y + 28);
    tft.print(isTemp ? "TEMP" : "UMIDITA'");

    int swW = 44;
    int swH = 22;
    int swX = x + w - swW - 15;
    int swY = y + 12;
    uint16_t swColor = (isOff || !_systemOn) ? CLR_GRAY_200 : CLR_SUCCESS;
    tft.fillRoundRect(swX, swY, swW, swH, swH / 2, swColor);
    bool swState = !isOff && _systemOn;
    int knobX = swState ? (swX + swW - swH + 2) : (swX + 2);
    tft.fillCircle(knobX + (swH / 2) - 2, swY + (swH / 2), (swH / 2) - 3,
                   CLR_WHITE);
  }

  // === MAIN VALUE SECTION (SPRITE BASED) ===
  if (forceStructure || forceValue) {
    int valAreaY = y + 50;
    _spr.fillSprite(CLR_WHITE);
    _spr.setFreeFont(&FreeSansBold24pt7b);
    _spr.setTextColor(textColor);

    char buf[10];
    sprintf(buf, "%.1f", isTemp ? _temp : _hum);
    String valStr = String(buf);

    int valW = _spr.textWidth(valStr);
    _spr.setCursor(100 - (valW / 2) - 10, 45);
    _spr.print(valStr);

    _spr.setFreeFont(&FreeSans12pt7b);
    _spr.setTextColor(isOff ? CLR_GRAY_400 : CLR_GRAY_500);
    _spr.print(isTemp ? " C" : " %");

    _spr.pushSprite(centerX - 100, valAreaY);
  }

  // === CONTROL FOOTER SECTION (SPRITE BASED) ===
  if (forceStructure || forceFooter) {
    int sprH = 75; // Un po' più alto per sicurezza
    int footerAreaY = y + h - sprH;

    // Pulisci lo sprite con il colore di sfondo del display (Cream)
    // per non avere angoli bianchi fuori dalla card
    _ctrlSpr.fillSprite(CLR_CREAM);

    // Disegna la parte finale della card (bianca con bordo grigio) direttamente
    // nello sprite. Usiamo una coordinata Y negativa per iniziare il rettangolo
    // sopra lo sprite in modo che si veda solo la curvatura inferiore.
    int cardRectY = -40;
    _ctrlSpr.fillRoundRect(0, cardRectY, w, sprH - cardRectY, 20, CLR_WHITE);
    _ctrlSpr.drawRoundRect(0, cardRectY, w, sprH - cardRectY, 20, CLR_GRAY_200);

    if (!isOff) {
      // Bottoni - e + (Rendering nello Sprite)
      int btnW = 42;
      int btnH = 42;
      int btnY = 15; // Un po' di padding dall'alto dello sprite
      int sprW = w;

      int minusX = 15;
      int plusX = sprW - 15 - btnW;

      // Bottone Meno [-]
      _ctrlSpr.fillRoundRect(minusX, btnY, btnW, btnH, 8, CLR_ROSE_LIGHT);
      _ctrlSpr.drawRoundRect(minusX, btnY, btnW, btnH, 8, CLR_ROSE);
      _ctrlSpr.setTextColor(CLR_ROSE);
      _ctrlSpr.setFreeFont(&FreeSansBold12pt7b);
      int minusLineW = _ctrlSpr.textWidth("-");
      _ctrlSpr.setCursor(minusX + (btnW - minusLineW) / 2,
                         btnY + (btnH / 2) + 6);
      _ctrlSpr.print("-");

      // Bottone Più [+]
      _ctrlSpr.fillRoundRect(plusX, btnY, btnW, btnH, 8, CLR_ROSE_LIGHT);
      _ctrlSpr.drawRoundRect(plusX, btnY, btnW, btnH, 8, CLR_ROSE);
      _ctrlSpr.setTextColor(CLR_ROSE);
      int plusLineW = _ctrlSpr.textWidth("+");
      _ctrlSpr.setCursor(plusX + (btnW - plusLineW) / 2, btnY + (btnH / 2) + 5);
      _ctrlSpr.print("+");

      // Valore Target
      _ctrlSpr.setTextColor(CLR_SAND_DARK);
      _ctrlSpr.setFreeFont(&FreeSansBold12pt7b);
      String targetVal = String(isTemp ? _tTemp : _tHum, 1);
      int targetValW = _ctrlSpr.textWidth(targetVal);

      // Label "Target"
      _ctrlSpr.setFreeFont(&FreeSans9pt7b);
      int targetLabelW = _ctrlSpr.textWidth("Target");
      _ctrlSpr.setCursor((sprW / 2) - (targetLabelW / 2), btnY + 12);
      _ctrlSpr.print("Target");

      // Valore
      _ctrlSpr.setFreeFont(&FreeSansBold12pt7b);
      _ctrlSpr.setCursor((sprW / 2) - (targetValW / 2), btnY + 35);
      _ctrlSpr.print(targetVal);

    } else {
      // Messaggio OFF
      _ctrlSpr.setFreeFont(&FreeSans9pt7b);
      _ctrlSpr.setTextColor(CLR_GRAY_400);
      String offMsg = "DISABILITATO";
      int msgW = _ctrlSpr.textWidth(offMsg);
      _ctrlSpr.setCursor((w / 2) - (msgW / 2), 45);
      _ctrlSpr.print(offMsg);
    }

    // Push dello sprite (Fast & Zero flicker)
    _ctrlSpr.pushSprite(x, footerAreaY);
  }
}

void DisplayManager::drawFooter() {
  int y = 320 - _footerH;
  tft.fillRect(0, y, 480, _footerH, CLR_CREAM);

  if (control.isProgramActive()) {
    // Bottone Annulla Programma (Largo)
    int btnW = 280;
    int btnX = (480 - btnW) / 2;
    int btnY = y + (_footerH - 36) / 2;
    tft.fillRoundRect(btnX, btnY, btnW, 36, 18, CLR_ERROR);

    tft.setFreeFont(&FreeSansBold9pt7b);
    tft.setTextColor(CLR_WHITE);
    String btnText = "Annulla: " + control.getProgramName();
    int textW = tft.textWidth(btnText);
    // Truncate if too long (highly unlikely for 280px)
    if (textW > btnW - 20) {
      btnText = "Annulla Prog.";
      textW = tft.textWidth(btnText);
    }
    tft.setCursor(btnX + (btnW - textW) / 2, btnY + 24);
    tft.print(btnText);
  } else {
    // Bottone ON/OFF Standard
    int powerW = 120;
    int powerX = (480 - powerW) / 2;
    int powerY = y + (_footerH - 36) / 2;
    uint16_t powerColor = _systemOn ? CLR_SUCCESS : CLR_ERROR;

    tft.fillRoundRect(powerX, powerY, powerW, 36, 18, powerColor);
    tft.setFreeFont(&FreeSansBold9pt7b);
    tft.setTextColor(CLR_WHITE);
    int textW = tft.textWidth(_systemOn ? "ON" : "OFF");
    tft.setCursor(powerX + (powerW - textW) / 2, powerY + 24);
    tft.print(_systemOn ? "ON" : "OFF");
  }
}

void DisplayManager::handleTouch(uint16_t x, uint16_t y) {
  // Debug
  DEBUG_PRINTF("Touch: %d, %d\n", x, y);

  // Calcolo layout speculare a drawCard
  int cardW = (480 * 46) / 100;
  int marginX = (480 - (2 * cardW)) / 3;
  int cardH = 320 - _headerH - _footerH - 24;
  int cardY = _headerH + 12;
  int footerAreaY = cardY + cardH - 65;
  // 1. Toggle Switch (In alto a destra delle card)
  // Sbloccato solo se il sistema globale è ON
  if (_systemOn && y > cardY && y < cardY + 50) {
    // Definizione area touch dello switch (allargata per i nuovi 44x22)
    int swTouchW = 50;

    // --- TEMPERATURA (Sinistra) ---
    int swX_temp_touch = marginX + cardW - swTouchW - 10;
    if (x > swX_temp_touch && x < swX_temp_touch + swTouchW) {
      if (control.getTemperatureSetpoint() < 0.1f) {
        control.setTemperatureSetpoint(_lastTempTarget);
      } else {
        _lastTempTarget = control.getTemperatureSetpoint();
        control.setTemperatureSetpoint(0.0f);
      }
      _tTemp = control.getTemperatureSetpoint(); // Sync
      drawCard(true, true, true, true);
    }
    // --- UMIDITÀ (Destra) ---
    int swX_hum_touch = (2 * marginX + cardW) + cardW - swTouchW - 10;
    if (x > swX_hum_touch && x < swX_hum_touch + swTouchW) {
      if (control.getHumiditySetpoint() < 0.1f) {
        control.setHumiditySetpoint(_lastHumTarget);
      } else {
        _lastHumTarget = control.getHumiditySetpoint();
        control.setHumiditySetpoint(0.0f);
      }
      _tHum = control.getHumiditySetpoint(); // Sync
      drawCard(false, true, true, true);
    }
  }

  // 2. Controlli setpoint (area footer della card)
  if (y > footerAreaY && y < footerAreaY + 50) {
    // Solo se la card è ON
    // --- TEMPERATURA ---
    if (control.getTemperatureSetpoint() > 0.1f) {
      if (x > marginX && x < marginX + 60) {
        control.setTemperatureSetpoint(control.getTemperatureSetpoint() - 0.5f);
        _lastTempTarget = _tTemp = control.getTemperatureSetpoint();
        drawCard(true, false, true, false);
      }
      if (x > marginX + cardW - 60 && x < marginX + cardW) {
        control.setTemperatureSetpoint(control.getTemperatureSetpoint() + 0.5f);
        _lastTempTarget = _tTemp = control.getTemperatureSetpoint();
        drawCard(true, false, true, false);
      }
    }

    // --- UMIDITÀ ---
    if (control.getHumiditySetpoint() > 0.1f) {
      int humX = 2 * marginX + cardW;
      if (x > humX && x < humX + 60) {
        control.setHumiditySetpoint(control.getHumiditySetpoint() - 1.0f);
        _lastHumTarget = _tHum = control.getHumiditySetpoint();
        drawCard(false, false, true, false);
      }
      if (x > humX + cardW - 60 && x < humX + cardW) {
        control.setHumiditySetpoint(control.getHumiditySetpoint() + 1.0f);
        _lastHumTarget = _tHum = control.getHumiditySetpoint();
        drawCard(false, false, true, false);
      }
    }
  }

  // 3. Bottone Footer (ON/OFF o Annulla Programma)
  int powerW = control.isProgramActive() ? 280 : 120;
  int powerX = (480 - powerW) / 2;
  int footerTopY = 320 - _footerH;
  int powerY = footerTopY + (_footerH - 36) / 2;

  if (x > powerX && x < powerX + powerW && y > powerY && y < powerY + 36) {
    if (control.isProgramActive()) {
      control.stopProgram();
      systemOperational =
          true; // Assicuriamoci che rimanga ON dopo l'annullamento
    } else {
      systemOperational = !systemOperational;
    }
    _systemOn = systemOperational; // Sincronizzazione immediata

    // Se stiamo spegnendo il sistema, disattiviamo gli switch attivi
    if (!systemOperational) {
      // Salva i setpoint correnti prima di disattivare gli switch
      if (control.getTemperatureSetpoint() > 0.1f) {
        _lastTempTarget = control.getTemperatureSetpoint();
        control.setTemperatureSetpoint(0.0f);
        _tTemp = 0.0f;
      }
      if (control.getHumiditySetpoint() > 0.1f) {
        _lastHumTarget = control.getHumiditySetpoint();
        control.setHumiditySetpoint(0.0f);
        _tHum = 0.0f;
      }
    }

    // Feedback visivo immediato solo sul pulsante master
    drawFooter();

    // NOTA: Non chiamiamo drawCard qui. Sarà la setData() chiamata nel prossimo
    // loop di main.cpp a gestire il ridisegno chirurgico delle card (una sola
    // volta).
  }

  // There is deliberately no affordance here for the status dot: it used to
  // flip _wifi on tap "for visual testing", which showed an operator a
  // connection the device does not have.
}

void DisplayManager::calibrateTouch() {
  uint16_t calData[5];
  tft.fillScreen(CLR_BLACK);
  tft.setTextColor(CLR_WHITE, CLR_BLACK);
  tft.setFreeFont(&FreeSansBold12pt7b);
  tft.setCursor(50, 50);
  tft.print("Touch Calibration");
  tft.calibrateTouch(calData, CLR_WHITE, CLR_ROSE, 15);
  tft.fillScreen(CLR_BLACK);
  tft.setCursor(20, 50);
  tft.print("Calibration Data:");
  String calStr = "";
  for (uint8_t i = 0; i < 5; i++) {
    calStr += String(calData[i]);
    if (i < 4)
      calStr += ", ";
  }
  tft.setCursor(20, 150);
  tft.print(calStr);
  delay(3000);
}

bool DisplayManager::getTouch(uint16_t &x, uint16_t &y) {
  return tft.getTouch(&x, &y);
}
