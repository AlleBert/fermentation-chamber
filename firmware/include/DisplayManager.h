#ifndef DISPLAY_MANAGER_H
#define DISPLAY_MANAGER_H

#include <TFT_eSPI.h>

class DisplayManager {
public:
  enum View { DASHBOARD, LOGS };

  DisplayManager();

  void begin();
  void setData(float temp, float hum, float targetTemp, float targetHum,
               bool heater, bool humidifier, bool systemOn, bool wifi,
               const char *mode);
  void addLog(const char *msg, const char *type = "info");
  void update();
  void calibrateTouch();
  bool getTouch(uint16_t &x, uint16_t &y);

private:
  TFT_eSPI tft;
  View currentView = DASHBOARD;

  // Stato corrente
  float _temp = 0;
  float _hum = 0;
  float _tTemp = 0;
  float _tHum = 0;
  bool _heater = false;
  bool _humidifier = false;
  bool _systemOn = false;
  bool _wifi = false;
  char _mode[16] = "AUTO";

  // Funzioni di disegno
  void drawDashboard(bool force = false);
  void drawHeader();
  void drawFooter();
  void drawCard(bool isTemp, bool force = false);
  void drawLogsView();
  void drawWiFiIcon(int x, int y, bool connected);
  void handleTouch(uint16_t x, uint16_t y);
  void testDisplay();
};

#endif