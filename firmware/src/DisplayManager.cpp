#include "DisplayManager.h"
#include <Arduino.h>

DisplayManager::DisplayManager() : tft(TFT_eSPI()) {}

void DisplayManager::begin() {
  DEBUG_PRINTLN("Inizializzazione Display ILI9488...");
  tft.init();
  tft.setRotation(1); // Landscape

  // Applicazione dati calibrazione ricevuti
  uint16_t calData[5] = {313, 3587, 305, 3431, 7};
  tft.setTouch(calData);

  // Initial test
  testRedScreen();

  DEBUG_PRINTLN("Display e Touch inizializzati (Calibrati).");
}

void DisplayManager::calibrate() {
  uint16_t calData[5];
  tft.fillScreen(TFT_BLACK);
  tft.setCursor(20, 20);
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.setTextSize(2);
  tft.println("Calibrazione Touch...");
  tft.setCursor(20, 50);
  tft.setTextSize(1);
  tft.println("Tocca i 4 angoli seguendo il mirino.");

  tft.calibrateTouch(calData, TFT_WHITE, TFT_RED, 15);

  DEBUG_PRINTLN("\n--- DATI CALIBRAZIONE TOUCH ---");
  DEBUG_PRINT("Copia ed inviami questi 5 numeri: ");
  for (uint8_t i = 0; i < 5; i++) {
    DEBUG_PRINTF("%d, ", calData[i]);
  }
  DEBUG_PRINTLN("\n-------------------------------");

  tft.fillScreen(TFT_BLACK);
  tft.setCursor(20, 20);
  tft.println("Calibrazione completata!");
  delay(1000);
}

void DisplayManager::update() {
  uint16_t x, y;
  if (getTouch(x, y)) {
    // Visual feedback for testing
    tft.fillCircle(x, y, 2, TFT_WHITE);
    DEBUG_PRINTF("Touch: x=%d, y=%d\n", x, y);
  }
}

void DisplayManager::testRedScreen() { tft.fillScreen(TFT_RED); }

bool DisplayManager::getTouch(uint16_t &x, uint16_t &y) {
#ifdef TOUCH_CS
  uint16_t threshold = 600; // soglia touch
  return tft.getTouch(&x, &y, threshold);
#else
  return false; // Touch non abilitato
#endif
}
