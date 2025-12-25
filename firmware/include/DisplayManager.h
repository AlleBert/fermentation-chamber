#ifndef DISPLAY_MANAGER_H
#define DISPLAY_MANAGER_H

#include "Config.h"
#include <TFT_eSPI.h>
#include <lvgl.h>

// Palette colori per LVGL 9.x (usa lv_color_hex invece di lv_color_make)
#define COLOR_ROSE lv_color_hex(0xD48C9E)
#define COLOR_ROSE_LIGHT lv_color_hex(0xFCEFF2)
#define COLOR_SAND lv_color_hex(0xB08968)
#define COLOR_SAND_DARK lv_color_hex(0x967253)
#define COLOR_CREAM lv_color_hex(0xFDFBF7)
#define COLOR_GRAY_800 lv_color_hex(0x1F2937)
#define COLOR_GRAY_500 lv_color_hex(0x6B7280)
#define COLOR_GRAY_400 lv_color_hex(0x9CA3AF)
#define COLOR_SUCCESS lv_color_hex(0x10B981)
#define COLOR_ERROR lv_color_hex(0xEF4444)
#define COLOR_WHITE lv_color_hex(0xFFFFFF)

// Struttura per lo stato di una card (temperatura o umidità)
struct CardState {
  bool enabled;
  float current;
  float setpoint;
  bool active;
};

// Struttura per una card di controllo
struct ControlCard {
  lv_obj_t *card;
  lv_obj_t *label;
  lv_obj_t *power_btn;
  lv_obj_t *value_large;
  lv_obj_t *unit;
  lv_obj_t *setpoint_value;
  lv_obj_t *btn_minus;
  lv_obj_t *btn_plus;
  lv_obj_t *mode_indicator;
  lv_obj_t *mode_icon;
  lv_obj_t *mode_text;
  const char *type; // "temp" o "hum"

  // Stili per LVGL 9.x
  lv_style_t style_card;
  lv_style_t style_card_disabled;
  lv_style_t style_mode_active;
  lv_style_t style_mode_standby;
};

class DisplayManager {
public:
  DisplayManager();

  // Inizializzazione
  void begin();
  void update();

  // Aggiornamento dati
  void setData(float temp, float hum, float targetTemp, float targetHum,
               bool heater, bool humidifier, bool systemOn, bool wifi,
               const char *mode);

  // Gestione logs
  void addLog(const char *msg, const char *type = "info");
  void clearLogs();

  // UI accessors
  lv_obj_t *getDashboardView() { return view_dashboard; }
  lv_obj_t *getLogsView() { return view_logs; }

  // Callback statiche (necessarie per LVGL 9.x)
  static void toggle_global_standby_cb(lv_event_t *e);
  static void toggle_card_cb(lv_event_t *e);
  static void adjust_setpoint_cb(lv_event_t *e);
  static void toggle_view_cb(lv_event_t *e);

  // Driver functions
  static void disp_flush(lv_display_t *disp, const lv_area_t *area,
                         uint8_t *px_map);
  static void touchpad_read(lv_indev_t *indev, lv_indev_data_t *data);

private:
  TFT_eSPI tft;

  // Stato UI
  struct {
    bool systemOn;
    bool wifiConnected;
    CardState temp;
    CardState hum;
  } ui_state;

  // Oggetti UI principali
  lv_obj_t *view_dashboard;
  lv_obj_t *view_logs;

  // Componenti dashboard
  ControlCard temp_card;
  ControlCard hum_card;
  lv_obj_t *standby_btn;
  lv_obj_t *standby_label;
  lv_obj_t *wifi_icon;
  lv_obj_t *clock_time;
  lv_obj_t *clock_date;
  lv_obj_t *logs_list;

  // Stili globali per LVGL 9.x
  lv_style_t style_glass_bg;
  lv_style_t style_glass_border;
  lv_style_t style_btn;
  lv_style_t style_btn_standby_on;
  lv_style_t style_btn_standby_off;
  lv_style_t style_nav_button;
  lv_style_t style_value_large;
  lv_style_t style_unit;
  lv_style_t style_setpoint_value;
  lv_style_t style_log_item;

  // Metodi di inizializzazione UI
  void setup_ui();
  void update_display();
  void update_clock();

  // Metodi helper
  void update_card_state(ControlCard &card, const CardState &state,
                         bool is_temp);
  void apply_glass_effect(lv_obj_t *obj);
  void apply_shadow_effect(lv_obj_t *obj);

  // Creazione componenti UI
  void create_header(lv_obj_t *parent);
  void create_footer(lv_obj_t *parent);
  void create_logs_view(lv_obj_t *parent);
  ControlCard create_control_card(lv_obj_t *parent, const char *type,
                                  const char *title);
  lv_obj_t *create_glass_container(lv_obj_t *parent, int width, int height,
                                   int radius);

  // Inizializzazione stili
  void init_styles();

  // Variabili per il rendering LVGL
  static lv_display_t *disp;
  static lv_indev_t *touch_indev;

  // Buffer per il rendering
  static const uint32_t buffer_size = DISP_WIDTH * 10;
  static lv_color_t *buf1;
  static lv_color_t *buf2;

  // Flag di inizializzazione
  bool initialized;

  // Debug
  void debugPrint(const char *message);
};

// Dichiarazione delle variabili statiche
extern DisplayManager display;

#endif // DISPLAY_MANAGER_H