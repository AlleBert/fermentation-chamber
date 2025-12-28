#include "DisplayManager.h"
#include "ControlLogic.h"
#include "Icons.h" // Include delle icone XBM e vettoriali
#include <Arduino.h>
#include <vector>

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

static unsigned long _lastMinuteUpdate = 0;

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

  DEBUG_PRINTLN("Display e Touch inizializzati.");
}

void DisplayManager::setData(float temp, float hum, float targetTemp,
                             float targetHum, bool heater, bool humidifier,
                             bool systemOn, bool wifi, const char *mode) {
  bool isFirstRun = (_headerH == 0);

  // Calcolo altezze dinamiche se non ancora fatto
  if (isFirstRun) {
    tft.setFreeFont(&FreeSans9pt7b);
    int dateH = tft.fontHeight();
    tft.setFreeFont(&FreeSansBold12pt7b);
    int timeH = tft.fontHeight();
    _headerH = dateH + timeH + 8; // Ridotto padding inferiore
    _footerH = 50;                // Fisso per i bottoni
  }

  // Aggiorna solo se necessario per performance
  bool forceRedraw =
      isFirstRun || (systemOn != _systemOn || strcmp(mode, _mode) != 0);

  if (forceRedraw || temp != _temp || hum != _hum || targetTemp != _tTemp ||
      targetHum != _tHum || wifi != _wifi) {

    bool tempChanged = (temp != _temp || targetTemp != _tTemp ||
                        systemOn != _systemOn || forceRedraw);
    bool humChanged = (hum != _hum || targetHum != _tHum ||
                       systemOn != _systemOn || forceRedraw);
    bool wifiChanged = (wifi != _wifi || forceRedraw);

    _temp = temp;
    _hum = hum;
    _tTemp = targetTemp;
    _tHum = targetHum;
    _systemOn = systemOn;
    _mode[0] = '\0';
    strncat(_mode, mode, sizeof(_mode) - 1);
    _heater = heater;
    _humidifier = humidifier;
    _wifi = wifi;

    if (forceRedraw) {
      drawDashboard(true);
    } else {
      if (wifiChanged)
        drawHeader();
      if (tempChanged)
        drawCard(true, false);
      if (humChanged)
        drawCard(false, false);
    }
  }
}

void DisplayManager::update() {
  uint16_t x, y;

  // L'aggiornamento dell'ora avviene ora dinamicamente in drawHeader()
  if (millis() - _lastMinuteUpdate > 60000) {
    _lastMinuteUpdate = millis();
    drawHeader();
  }

  if (getTouch(x, y)) {
    handleTouch(x, y);
    delay(150); // Debounce
  }
}

// ========== FUNZIONI DI DISEGNO ==========

void DisplayManager::drawDashboard(bool force) {
  if (force) {
    tft.fillScreen(CLR_CREAM);
    drawHeader();
    drawFooter();
  }

  // Le card occupano il resto dello spazio
  drawCard(true, force);  // Temp
  drawCard(false, force); // Hum
}

void DisplayManager::drawHeader() {
  tft.fillRect(0, 0, 480, _headerH, CLR_ROSE_LIGHT);

  // Titolo "Climate Control" - Più elegante
  tft.setFreeFont(&FreeSansBold9pt7b);
  tft.setTextColor(CLR_GRAY_800);
  tft.setCursor(12, 28);
  tft.print("Climate Control");

  // --- SEZIONE DATA E ORA REALI (Destra) ---
  int rightMargin = 45; // Spazio per icona WiFi

  time_t now;
  struct tm timeinfo;
  time(&now);
  localtime_r(&now, &timeinfo);

  // Data (Riga superiore - dd/MM/yyyy)
  tft.setFreeFont(&FreeSans9pt7b);
  tft.setTextColor(CLR_GRAY_500);

  char dateStr[16];
  strftime(dateStr, sizeof(dateStr), "%d/%m/%Y", &timeinfo);
  int dateW = tft.textWidth(dateStr);
  tft.setCursor(480 - rightMargin - dateW - 10, 18);
  tft.print(dateStr);

  // Orologio (Riga inferiore - Più grande e Bold)
  tft.setTextColor(CLR_GRAY_800);
  tft.setFreeFont(&FreeSansBold12pt7b);

  char timeStr[9];
  strftime(timeStr, sizeof(timeStr), "%H:%M", &timeinfo);
  int timeW = tft.textWidth(timeStr);
  tft.setCursor(480 - rightMargin - timeW - 10, 38);
  tft.print(timeStr);

  // Icona Stato al posto del WiFi
  drawStatusDot(465, _headerH / 2, _wifi);
}

void DisplayManager::drawStatusDot(int x, int y, bool connected) {
  tft.fillCircle(x, y, 6, connected ? CLR_SUCCESS : CLR_ERROR);
  // Un piccolo bordo per renderlo più "Apple-ish"
  tft.drawCircle(x, y, 7, CLR_WHITE);
}

void DisplayManager::drawCard(bool isTemp, bool force) {
  // Proporzioni Responsive
  int cardW = (480 * 46) / 100; // 46% della larghezza
  int marginX = (480 - (2 * cardW)) / 3;
  int x = isTemp ? marginX : (2 * marginX + cardW);
  int y = _headerH + 12; // Un po' di padding sotto l'header
  int w = cardW;
  int h = 320 - _headerH - _footerH - 24; // Spazio restante meno paddings

  if (force) {
    tft.fillRoundRect(x, y, w, h, 20, CLR_WHITE);
    tft.drawRoundRect(x, y, w, h, 20, CLR_GRAY_200);
  }

  int centerX = x + w / 2;

  // === CARD HEADER ===
  // Pulisci solo header per icone/titolo (proporzionale)
  tft.fillRect(x + 10, y + 10, w - 20, 30, CLR_WHITE);

  tft.drawXBitmap(x + 15, y + 15, isTemp ? icon_fire_bits : icon_drop_bits, 16,
                  16, isTemp ? CLR_ERROR : CLR_SUCCESS);

  tft.setFreeFont(&FreeSans9pt7b);
  tft.setTextColor(CLR_GRAY_500);
  tft.setCursor(x + 40, y + 28);
  tft.print(isTemp ? "TEMP" : "HUMIDITY");

  // === MAIN VALUE SECTION ===
  // Pulisci area valore (più ampia per evitare flickering sui decimali)
  tft.fillRect(x + 10, y + 50, w - 20, 60, CLR_WHITE);

  tft.setFreeFont(&FreeSansBold24pt7b);
  tft.setTextColor(CLR_GRAY_800);

  String valStr;
  if (isTemp) {
    char buf[10];
    sprintf(buf, "%.1f", _temp); // 1 Decimale per Temp
    valStr = String(buf);
  } else {
    valStr = String((int)_hum); // Intero per Umidità
  }

  int valW = tft.textWidth(valStr);

  // Posiziona cursore per centrare (approssimativo)
  tft.setCursor(centerX - (valW / 2) - 10, y + 100);
  tft.print(valStr);

  // Simbolo unità
  tft.setFreeFont(&FreeSans12pt7b);
  tft.setTextColor(CLR_GRAY_500);
  tft.print(isTemp ? " C" : " %");

  // === CONTROL FOOTER SECTION ===
  int footerAreaY = y + h - 65; // Dinamico rispetto all'altezza della card

  // Pulisci area footer
  tft.fillRect(x + 10, footerAreaY - 5, w - 20, 60, CLR_WHITE);

  // Bottoni - e + (Disegno grafico)
  int btnY = footerAreaY;
  int btnSize = 42;
  int minusX = x + 15;
  int plusX = x + w - 15 - btnSize;

  // Bottone Meno [-]
  tft.fillRoundRect(minusX, btnY, btnSize, btnSize, 8, CLR_ROSE_LIGHT);
  tft.drawRoundRect(minusX, btnY, btnSize, btnSize, 8, CLR_ROSE);
  tft.setTextColor(CLR_ROSE);
  tft.setFreeFont(&FreeSansBold12pt7b);

  int minusW = tft.textWidth("-");
  int fontH = tft.fontHeight();
  // Centratura precisa: centro_y - (altezza_font / 2) + offset_baseline
  // Per FreeSansBold12pt7b, la baseline è circa all'80% dell'altezza font
  tft.setCursor(minusX + (btnSize - minusW) / 2,
                btnY + (btnSize / 2) + (fontH / 4));
  tft.print("-");

  // Bottone Più [+]
  tft.fillRoundRect(plusX, btnY, btnSize, btnSize, 8, CLR_ROSE_LIGHT);
  tft.drawRoundRect(plusX, btnY, btnSize, btnSize, 8, CLR_ROSE);
  tft.setTextColor(CLR_ROSE);

  int plusW = tft.textWidth("+");
  tft.setCursor(plusX + (btnSize - plusW) / 2,
                btnY + (btnSize / 2) + (fontH / 4));
  tft.print("+");

  // Valore Target (Centrale)
  tft.setTextColor(CLR_SAND_DARK);
  tft.setFreeFont(&FreeSansBold12pt7b);

  String targetVal;
  if (isTemp) {
    char buf[10];
    sprintf(buf, "%.1f", _tTemp); // Decimale anche qui
    targetVal = String(buf);
  } else {
    targetVal = String((int)_tHum);
  }

  // Scritta "Target" piccola sopra il valore
  tft.setFreeFont(&FreeSans9pt7b);
  int targetLabelW = tft.textWidth("Target");
  tft.setCursor(centerX - (targetLabelW / 2), btnY + 12);
  tft.print("Target");

  // Valore target sotto la label
  tft.setFreeFont(&FreeSansBold12pt7b);
  int targetW = tft.textWidth(targetVal);
  tft.setCursor(centerX - (targetW / 2), btnY + 35);
  tft.print(targetVal);

  // === INDICATORE STATO ===
  // (Angolo in alto a destra, come prima ma più pulito)
  int indicatorX = x + w - 25;
  int indicatorY = y + 20;

  // Pulisci
  tft.fillCircle(indicatorX, indicatorY, 12, CLR_WHITE);

  bool active = _systemOn && (isTemp ? _heater : _humidifier);

  if (active) {
    if (isTemp) {
      tft.drawXBitmap(indicatorX - 8, indicatorY - 8, icon_fire_bits, 16, 16,
                      CLR_ROSE);
    } else {
      tft.drawXBitmap(indicatorX - 8, indicatorY - 8, icon_drop_bits, 16, 16,
                      CLR_SAND);
    }
  } else {
    // Standby dot
    tft.fillCircle(indicatorX, indicatorY, 3, CLR_GRAY_400);
  }
}

void DisplayManager::drawFooter() {
  int y = 320 - _footerH;
  tft.fillRect(0, y, 480, _footerH, CLR_ROSE_LIGHT);
  tft.drawFastHLine(0, y, 480, CLR_GRAY_200);

  // Rimosso Info Modalità come richiesto

  // Bottone ON/OFF (Destra) - Proporzionale
  // Bottone ON/OFF (Centrato)
  int powerW = 120;
  int powerX = (480 - powerW) / 2;
  int powerY = y + (_footerH - 36) / 2;
  uint16_t powerColor = _systemOn ? CLR_SUCCESS : CLR_GRAY_500;

  tft.fillRoundRect(powerX, powerY, powerW, 36, 18, powerColor);
  tft.setTextColor(CLR_WHITE);
  int textW = tft.textWidth(_systemOn ? "ON" : "OFF");
  tft.setCursor(powerX + (powerW - textW) / 2, powerY + 24);
  tft.print(_systemOn ? "ON" : "OFF");
}

void DisplayManager::handleTouch(uint16_t x, uint16_t y) {
  extern ControlLogic control;
  extern bool systemOperational;

  // Debug
  DEBUG_PRINTF("Touch: %d, %d\n", x, y);

  // Calcolo layout speculare a drawCard
  int cardW = (480 * 46) / 100;
  int marginX = (480 - (2 * cardW)) / 3;
  int cardH = 320 - _headerH - _footerH - 24;
  int cardY = _headerH + 12;
  int footerAreaY = cardY + cardH - 65;

  // Controlli setpoint (area footer della card)
  if (y > footerAreaY && y < footerAreaY + 50) {
    // --- TEMPERATURA (Sinistra) ---
    if (x > marginX && x < marginX + 60) {
      control.setTemperatureSetpoint(control.getTemperatureSetpoint() - 0.5f);
      drawCard(true, false);
    }
    if (x > marginX + cardW - 60 && x < marginX + cardW) {
      control.setTemperatureSetpoint(control.getTemperatureSetpoint() + 0.5f);
      drawCard(true, false);
    }

    // --- UMIDITÀ (Destra) ---
    int humX = 2 * marginX + cardW;
    if (x > humX && x < humX + 60) {
      control.setHumiditySetpoint(control.getHumiditySetpoint() - 1.0f);
      drawCard(false, false);
    }
    if (x > humX + cardW - 60 && x < humX + cardW) {
      control.setHumiditySetpoint(control.getHumiditySetpoint() + 1.0f);
      drawCard(false, false);
    }
  }

  // Bottone ON/OFF (Footer - Centrato)
  int powerW = 120;
  int powerX = (480 - powerW) / 2;
  int footerTopY = 320 - _footerH;
  int powerY = footerTopY + (_footerH - 36) / 2;

  if (x > powerX && x < powerX + powerW && y > powerY && y < powerY + 36) {
    systemOperational = !systemOperational;
    drawFooter();
  }

  // Toggle WiFi / Status Dot (Header Area)
  if (x > 440 && x < 480 && y < _headerH) {
    _wifi = !_wifi; // Solo per test visivo
    drawStatusDot(460, _headerH / 2, _wifi);
  }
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
