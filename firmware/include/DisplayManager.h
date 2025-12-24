#ifndef DISPLAY_MANAGER_H
#define DISPLAY_MANAGER_H

#include "Config.h"
#include <TFT_eSPI.h>

class DisplayManager {
public:
  DisplayManager();
  void begin();
  void update();
  void calibrate();
  void testRedScreen();
  bool getTouch(uint16_t &x, uint16_t &y);

private:
  TFT_eSPI tft;
};

#endif // DISPLAY_MANAGER_H
