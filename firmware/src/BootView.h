#ifndef BOOT_VIEW_H
#define BOOT_VIEW_H

#include <TFT_eSPI.h>

class BootView {
public:
  static void show(TFT_eSPI *tft);
  static void setProgress(int percent, const char *status);

private:
  static TFT_eSPI *_tft;
  static void drawProgressBar(int percent);
};

#endif
