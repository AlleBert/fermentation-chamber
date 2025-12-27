#include "DisplayManager.h"
#include "ControlLogic.h"
#include "Icons.h" // Include delle icone XBM e vettoriali
#include <Arduino.h>
#include <vector>

// Struttura per i log
struct LogEntry {
  String msg;
  String type;
  String time;
};

// Storage per i log
static std::vector<LogEntry> systemLogs;

// Colori personalizzati basati sul prototipo (RGB565 Calcolati)
#define CLR_ROSE 0xD473       // #D48C9E
#define CLR_ROSE_LIGHT 0xF7BE // #FCEFF2
#define CLR_SAND 0xB44D       // #B08968
#define CLR_SAND_DARK 0x938A  // #967253
#define CLR_CREAM 0xFFDF      // #FDFBF7
#define CLR_GRAY_800 0x1946   // #1F2937
#define CLR_GRAY_500 0x6B8F   // #6B7280
#define CLR_GRAY_400 0x9D15   // #9CA3AF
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
  // Aggiorna solo se necessario per performance
  bool forceRedraw = (systemOn != _systemOn || strcmp(mode, _mode) != 0);

  if (forceRedraw) {
    _systemOn = systemOn;
    strncpy(_mode, mode, sizeof(_mode) - 1);
    drawDashboard(true);
  }

  // Controlla cambiamenti significativi
  bool tempChanged = (abs(temp - _temp) >= 0.1) || (targetTemp != _tTemp) ||
                     (heater != _heater);
  bool humChanged = (abs(hum - _hum) >= 0.5) || (targetHum != _tHum) ||
                    (humidifier != _humidifier);
  bool wifiChanged = (wifi != _wifi);

  if (tempChanged || humChanged || wifiChanged) {
    _temp = temp;
    _hum = hum;
    _tTemp = targetTemp;
    _tHum = targetHum;
    _heater = heater;
    _humidifier = humidifier;
    _wifi = wifi;

    if (currentView == DASHBOARD) {
      if (wifiChanged)
        drawHeader();
      if (tempChanged)
        drawCard(true, false);
      if (humChanged)
        drawCard(false, false);
    }
  }
}

void DisplayManager::addLog(const char *msg, const char *type) {
  // Crea nuovo log entry
  LogEntry entry;
  entry.msg = msg;
  entry.type = type;

  // Formatta il tempo in secondi da accensione
  unsigned long seconds = millis() / 1000;
  entry.time = String(seconds) + "s";

  // Aggiungi e mantieni max 50 log
  systemLogs.push_back(entry);
  if (systemLogs.size() > 50) {
    systemLogs.erase(systemLogs.begin());
  }

  // Aggiorna vista se attiva
  if (currentView == LOGS) {
    drawLogsView();
  }
}

void DisplayManager::update() {
  uint16_t x, y;

  // Aggiorna orologio  // L'aggiornamento dell'ora avviene ora dinamicamente in
  // drawHeader()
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
    // Sfondo principale
    tft.fillScreen(CLR_ROSE_LIGHT);

    drawHeader();
    drawFooter();
  }

  drawCard(true, force);
  drawCard(false, force);
}

void DisplayManager::drawHeader() {
  // Aumentiamo l'altezza dell'header a 45px per ospitare due righe
  int headerH = 45;
  tft.fillRect(0, 0, 480, headerH, CLR_ROSE_LIGHT);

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
  tft.setCursor(480 - rightMargin - dateW - 10, 20);
  tft.print(dateStr);

  // Orologio (Riga inferiore - Più grande e Bold)
  tft.setTextColor(CLR_GRAY_800);
  tft.setFreeFont(&FreeSansBold12pt7b);

  char timeStr[9];
  strftime(timeStr, sizeof(timeStr), "%H:%M", &timeinfo);
  int timeW = tft.textWidth(timeStr);
  tft.setCursor(480 - rightMargin - timeW - 10, 40);
  tft.print(timeStr);

  // Icona WiFi (Bitmap) posizionata centralmente rispetto all'header più alto
  drawWiFiIcon(448, (headerH / 2) - 12, _wifi);
}

void DisplayManager::drawWiFiIcon(int x, int y, bool connected) {
  uint16_t color = connected ? CLR_SUCCESS : CLR_ERROR;

  if (connected) {
    tft.drawXBitmap(x, y, icon_wifi_connected_bits, 24, 24, color);
  } else {
    tft.drawXBitmap(x, y, icon_wifi_disconnected_bits, 24, 24, color);
  }
}

void DisplayManager::drawCard(bool isTemp, bool force) {
  int x = isTemp ? 12 : 246; // Due card affiancate con gap
  int y = 30;                // Sotto l'header
  int w = 222;               // Larghezza card
  int h = 215;               // Altezza card

  // Disegna sfondo card se forzato
  if (force) {
    // Card con effetto glass (simulato)
    tft.fillRoundRect(x, y, w, h, 14, CLR_CREAM);
    tft.drawRoundRect(x, y, w, h, 14, CLR_WHITE);

    // Etichetta sensore (Header Card)
    tft.setFreeFont(&FreeSans9pt7b);
    tft.setTextColor(CLR_GRAY_500);
    // Disegna icona piccola nell'header della card
    if (isTemp) {
      tft.drawXBitmap(x + 12, y + 12, icon_fire_bits, 16, 16, CLR_ROSE);
    } else {
      tft.drawXBitmap(x + 12, y + 12, icon_drop_bits, 16, 16, CLR_SAND);
    }
    tft.setCursor(x + 35, y + 24);
    tft.print(isTemp ? "TEMPERATURE" : "HUMIDITY");
  }

  // === MAIN VALUE SECTION ===
  // Pulisci area valore (più ampia per evitare flickering sui decimali)
  tft.fillRect(x + 10, y + 50, w - 20, 60, CLR_CREAM);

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
  int centerX = x + (w / 2);

  // Posiziona cursore per centrare (approssimativo)
  tft.setCursor(centerX - (valW / 2) - 10, y + 100);
  tft.print(valStr);

  // Simbolo unità
  tft.setFreeFont(&FreeSans12pt7b);
  tft.setTextColor(CLR_GRAY_500);
  tft.print(isTemp ? " C" : " %");

  // === CONTROL FOOTER SECTION ===
  int footerY =
      y + 155; // Abbassiamo un po' per usare meglio lo spazio verticale

  // Pulisci area footer
  tft.fillRect(x + 10, footerY - 5, w - 20, 60, CLR_CREAM);

  // Bottoni - e + (Disegno grafico)
  int btnY = footerY;
  int btnSize = 42; // Ingrandito da 30 a 42
  int minusX = x + 15;
  int plusX = x + w - 15 - btnSize;

  // Bottone Meno [-]
  tft.fillRoundRect(minusX, btnY, btnSize, btnSize, 8, CLR_ROSE_LIGHT);
  tft.drawRoundRect(minusX, btnY, btnSize, btnSize, 8, CLR_ROSE);
  tft.setTextColor(CLR_ROSE);
  tft.setFreeFont(&FreeSansBold12pt7b);

  int minusW = tft.textWidth("-");
  tft.setCursor(minusX + (btnSize - minusW) / 2, btnY + (btnSize / 2) + 8);
  tft.print("-");

  // Bottone Più [+]
  tft.fillRoundRect(plusX, btnY, btnSize, btnSize, 8, CLR_ROSE_LIGHT);
  tft.drawRoundRect(plusX, btnY, btnSize, btnSize, 8, CLR_ROSE);
  tft.setTextColor(CLR_ROSE);

  int plusW = tft.textWidth("+");
  tft.setCursor(plusX + (btnSize - plusW) / 2, btnY + (btnSize / 2) + 9);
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
  tft.fillCircle(indicatorX, indicatorY, 12, CLR_CREAM);

  bool active = isTemp ? _heater : _humidifier;

  if (_systemOn && active) {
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
  // Footer area (0,280 -> 480,320)
  tft.fillRect(0, 280, 480, 40, CLR_ROSE_LIGHT);

  int buttonY = 285;
  int buttonH = 32;

  // Pulsante LOGS
  int logsX = 140;
  int logsW = 90;

  tft.fillRoundRect(logsX, buttonY, logsW, buttonH, 16, CLR_WHITE);
  tft.drawRoundRect(logsX, buttonY, logsW, buttonH, 16, CLR_GRAY_500);

  tft.setFreeFont(&FreeSansBold9pt7b);
  tft.setTextColor(CLR_GRAY_800);
  tft.setCursor(logsX + 22, buttonY + 22);
  tft.print("LOGS");

  // Pulsante ON/OFF
  int powerX = 250;
  int powerW = 90;

  uint16_t powerColor = _systemOn ? CLR_SUCCESS : CLR_ERROR;
  tft.fillRoundRect(powerX, buttonY, powerW, buttonH, 16, powerColor);

  tft.setTextColor(CLR_WHITE);

  // Rimosso l'uso di icon_power_bits per pulizia
  tft.setCursor(powerX + 30, buttonY + 22);
  tft.print(_systemOn ? "ON" : "OFF");
}

void DisplayManager::handleTouch(uint16_t x, uint16_t y) {
  extern ControlLogic control;
  extern bool systemOperational;

  // Debug
  DEBUG_PRINTF("Touch: %d, %d\n", x, y);

  // Se siamo nella vista LOGS, gestisci solo il back button
  if (currentView == LOGS) {
    if (x < 80 && y < 40) {
      currentView = DASHBOARD;
      drawDashboard(true);
    }
    return;
  }

  // Controlli setpoint (area footer della card)
  // Visual Button Y: ~185-227. Touch Y range: 170-240
  if (y > 170 && y < 240) {

    // --- TEMPERATURA ---
    // Minus (Visual: 15-57) -> Touch: 10-80
    if (x > 10 && x < 80) {
      control.setTemperatureSetpoint(control.getTemperatureSetpoint() - 0.5f);
      addLog("Temp setpoint -0.5C", "info");
      drawCard(true, false); // Ridisegna per aggiornare target
    }
    // Plus (Visual: 177-219) -> Touch: 160-230
    if (x > 160 && x < 230) {
      control.setTemperatureSetpoint(control.getTemperatureSetpoint() + 0.5f);
      addLog("Temp setpoint +0.5C", "info");
      drawCard(true, false);
    }

    // --- UMIDITÀ ---
    // x per umidità traslato di 234px
    // Minus (Visual: 246+15=261 to 303) -> Touch: 250-320
    if (x > 250 && x < 320) {
      control.setHumiditySetpoint(control.getHumiditySetpoint() - 1.0f);
      addLog("Hum setpoint -1%", "info");
      drawCard(false, false);
    }
    // Plus (Visual: 246+177=423 to 465) -> Touch: 410-475
    if (x > 410 && x < 475) {
      control.setHumiditySetpoint(control.getHumiditySetpoint() + 1.0f);
      addLog("Hum setpoint +1%", "info");
      drawCard(false, false);
    }
  }

  // Pulsante ON/OFF (footer)
  if (x > 250 && x < 340 && y > 280 && y < 320) {
    systemOperational = !systemOperational;
    addLog(systemOperational ? "System ON" : "System OFF", "info");
    drawFooter();
  }

  // Pulsante LOGS (footer)
  if (x > 140 && x < 230 && y > 280 && y < 320) {
    currentView = LOGS;
    drawLogsView();
  }

  // Toggle WiFi (icona nell'header)
  if (x > 450 && x < 470 && y > 5 && y < 25) {
    _wifi = !_wifi;
    drawWiFiIcon(460, 12, _wifi);
    addLog(_wifi ? "WiFi connected" : "WiFi disconnected", "info");
  }
}

void DisplayManager::drawLogsView() {
  // Sfondo
  tft.fillScreen(CLR_ROSE_LIGHT);

  // Header con back button
  tft.fillRect(0, 0, 480, 40, CLR_ROSE_LIGHT);

  // Back button
  tft.fillRoundRect(10, 8, 60, 24, 12, CLR_WHITE);
  tft.drawRoundRect(10, 8, 60, 24, 12, CLR_GRAY_500);

  // Icona Back
  tft.drawXBitmap(18, 14, icon_back_bits, 12, 12, CLR_GRAY_500);

  tft.setFreeFont(&FreeSans9pt7b);
  tft.setTextColor(CLR_GRAY_500);
  tft.setCursor(35, 25);
  tft.print("BACK");

  // Titolo
  tft.setCursor(200, 25);
  tft.setTextColor(CLR_GRAY_500);
  tft.print("SYSTEM LOGS");
  tft.drawFastHLine(0, 45, 480, CLR_GRAY_400);

  // Area log
  int logY = 55;
  int maxLogs = 10;
  tft.setFreeFont(&FreeSans9pt7b);
  int startIdx = systemLogs.size() > maxLogs ? systemLogs.size() - maxLogs : 0;

  for (int i = startIdx; i < systemLogs.size(); i++) {
    if (logY > 270)
      break;
    const LogEntry &log = systemLogs[i];
    uint16_t textColor = CLR_GRAY_800;
    if (log.type == "error")
      textColor = CLR_ERROR;
    else if (log.type == "warning")
      textColor = CLR_ROSE;
    else if (log.type == "info")
      textColor = CLR_SAND_DARK;

    tft.setTextColor(textColor);
    tft.setCursor(10, logY);
    tft.print("[");
    tft.print(log.time);
    tft.print("]");
    String displayMsg = log.msg;
    if (displayMsg.length() > 30)
      displayMsg = displayMsg.substring(0, 27) + "...";
    tft.setCursor(70, logY);
    tft.print(displayMsg);
    logY += 20;
  }

  tft.fillRect(0, 280, 480, 40, CLR_ROSE_LIGHT);
  tft.setTextColor(CLR_GRAY_500);
  tft.setCursor(10, 300);
  tft.printf("Logs: %d/%d", systemLogs.size(), 50);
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

void DisplayManager::testDisplay() {
  tft.fillScreen(CLR_ERROR);
  delay(500);
  for (int i = 0; i < 320; i++) {
    int color = tft.color565(255, i / 320.0 * 255, 0);
    tft.drawFastHLine(0, i, 480, color);
  }
  delay(500);
  tft.fillScreen(CLR_CREAM);
  tft.setFreeFont(&FreeSansBold18pt7b);
  tft.setTextColor(CLR_GRAY_800);
  tft.setCursor(100, 150);
  tft.print("ILI9844 Ready");
  delay(1000);
}