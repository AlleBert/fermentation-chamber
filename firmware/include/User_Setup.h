// Custom User_Setup for ILI9488 to be included via include flag
#define ILI9488_DRIVER

// SPI configuration
#define TFT_MISO 17
#define TFT_MOSI 23
#define TFT_SCLK 18
#define TFT_CS 5
#define TFT_DC 16
#define TFT_RST 4

// Touch controller pins (XPT2046)
#define TOUCH_CS 19   // Chip Select del touch
#define TOUCH_IRQ 27  // Interrupt del touch
#define TOUCH_MISO 17 // Dati dal touch (T_DO)
#define TOUCH_MOSI 23 // Condiviso con display (T_DIN)
#define TOUCH_CLK 18  // Condiviso con display

#define TOUCH_XPT2046 // Abilita supporto touch XPT2046

// #define TFT_WIDTH 480
// #define TFT_HEIGHT 320

// Fonts
#define LOAD_GLCD
#define LOAD_FONT2
#define LOAD_FONT4
#define LOAD_FONT6
#define LOAD_FONT7
#define LOAD_FONT8
#define LOAD_GFXFF

// #define SMOOTH_FONT

// SPI Frequencies
#define SPI_FREQUENCY 27000000
#define SPI_READ_FREQUENCY 20000000
#define SPI_TOUCH_FREQUENCY 2500000

// --- Disable SPIFFS usage in TFT_eSPI (ESP32 core 3.x fix)
#define DISABLE_ALL_LIBRARY_WARNINGS
// #define TFT_NO_SPIFFS

// Disabilita tutto il codice assembly LVGL per ESP32
#define LV_USE_DRAW_SW_ASM 0
#define LV_USE_DRAW_SW_ASM_HELIUM 0
#define LV_USE_DRAW_SW_ASM_NEON 0
