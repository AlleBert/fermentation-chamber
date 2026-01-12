#ifndef DISPLAY_MANAGER_H
#define DISPLAY_MANAGER_H

#include <TFT_eSPI.h>

class DisplayManager {
public:
  DisplayManager();

  void begin();
  void setData(float temp, float hum, float targetTemp, float targetHum,
               bool heater, bool humidifier, bool systemOn, bool wifi,
               const char *mode);
  void update();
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
  char _mode[16] = "AUTO";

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
  void handleTouch(uint16_t x, uint16_t y);
};

#endif