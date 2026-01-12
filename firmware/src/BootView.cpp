#include "BootView.h"
#include <SPI.h>
#include <TFT_eSPI.h>

// I font sono già inclusi tramite TFT_eSPI se correttamente configurati in
// User_Setup.h Non includere manualmente <Fonts/FreeSans...h> per evitare
// duplicazioni.

// Colori coordinati con DisplayManager
#define CLR_ROSE 0xD473       // #D48C9E
#define CLR_ROSE_LIGHT 0xF7BE // #FCEFF2
#define CLR_CREAM 0xFFDF      // #FDFBF7
#define CLR_GRAY_800 0x1946   // #1F2937
#define CLR_GRAY_500 0x6B8F   // #6B7280
#define CLR_GRAY_200 0xE71C   // #E5E7EB

TFT_eSPI *BootView::_tft = nullptr;

void BootView::show(TFT_eSPI *tft) {
  _tft = tft;
  if (!_tft)
    return;

  Serial.println("[BOOT] Mostrando schermata di avvio...");

  // Sfondo monocromatico Cream
  _tft->fillScreen(CLR_CREAM);
  delay(50); // Piccolo delay per stabilità dopo fillScreen

  // Branding: ELLI'S BAKERY
  // Usiamo font 4 (standard TFT_eSPI) invece di GFX per testare se è un
  // problema di fontff
  _tft->setTextFont(4);
  _tft->setTextColor(CLR_GRAY_800);
  _tft->setTextDatum(MC_DATUM);
  _tft->drawString("ELLI'S BAKERY", 240, 120);

  // Sottotitolo
  _tft->setTextFont(2);
  _tft->setTextColor(CLR_GRAY_500);
  _tft->drawString("Sistema di Lievitazione", 240, 160);

  // Inizializza barra al 0%
  drawProgressBar(0);
}

void BootView::setProgress(int percent, const char *status) {
  if (!_tft)
    return;

  Serial.printf("[BOOT] %d%% - %s\n", percent, status);

  // Aggiorna testo di stato
  _tft->fillRect(0, 240, 480, 40, CLR_CREAM);
  _tft->setTextFont(2);
  _tft->setTextColor(CLR_GRAY_500);
  _tft->setTextDatum(MC_DATUM);
  _tft->drawString(status, 240, 255);

  // Aggiorna barra
  drawProgressBar(percent);
}

void BootView::drawProgressBar(int percent) {
  if (!_tft)
    return;

  int bw = 300; // Bar width
  int bh = 12;  // Bar height
  int bx = (480 - bw) / 2;
  int by = 200;

  // Sfondo barra (Gray 200)
  _tft->fillRoundRect(bx, by, bw, bh, 6, CLR_GRAY_200);

  // Progresso (Rose)
  if (percent > 0) {
    if (percent > 100)
      percent = 100;
    int pw = (bw * percent) / 100;
    if (pw < 12)
      pw = 12; // Min width for round corners
    _tft->fillRoundRect(bx, by, pw, bh, 6, CLR_ROSE);
  }
}
