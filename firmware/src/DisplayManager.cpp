#define LV_CONF_INCLUDE_SIMPLE 1
#include "DisplayManager.h"
#include "ControlLogic.h"
#include <Arduino.h>
#include <time.h>

extern "C" {
LV_FONT_DECLARE(lv_font_montserrat_8);
LV_FONT_DECLARE(lv_font_montserrat_10);
LV_FONT_DECLARE(lv_font_montserrat_12);
LV_FONT_DECLARE(lv_font_montserrat_14);
LV_FONT_DECLARE(lv_font_montserrat_18);
LV_FONT_DECLARE(lv_font_montserrat_48);
}

// Alias locali
#define FONT_8 &lv_font_montserrat_8
#define FONT_10 &lv_font_montserrat_10
#define FONT_12 &lv_font_montserrat_12
#define FONT_14 &lv_font_montserrat_14
#define FONT_18 &lv_font_montserrat_18
#define FONT_48 &lv_font_montserrat_48

// Dichiarazioni delle variabili statiche
lv_display_t *DisplayManager::disp = nullptr;
lv_indev_t *DisplayManager::touch_indev = nullptr;
lv_color_t *DisplayManager::buf1 = nullptr;
lv_color_t *DisplayManager::buf2 = nullptr;

DisplayManager::DisplayManager() : tft(TFT_eSPI()), initialized(false) {
  // Inizializza stato UI
  ui_state.systemOn = false;
  ui_state.wifiConnected = false;
  ui_state.temp = {false, 24.5f, 25.0f, false};
  ui_state.hum = {false, 60.0f, 65.0f, false};
}

// Driver di flush per LVGL 9.x
void DisplayManager::disp_flush(lv_display_t *disp, const lv_area_t *area,
                                uint8_t *px_map) {
  uint32_t w = (area->x2 - area->x1 + 1);
  uint32_t h = (area->y2 - area->y1 + 1);

  display.tft.startWrite();
  display.tft.setAddrWindow(area->x1, area->y1, w, h);

  // Usa pushColors invece di pushPixelsDMA
  display.tft.pushColors((uint16_t *)px_map, w * h, true);

  display.tft.endWrite();

  // Notifica LVGL che il flush è completo
  lv_display_flush_ready(disp);
}

// Driver di lettura touch per LVGL 9.x
void DisplayManager::touchpad_read(lv_indev_t *indev, lv_indev_data_t *data) {
  uint16_t touchX, touchY;
  bool touched = display.tft.getTouch(&touchX, &touchY, 600);

  if (!touched) {
    data->state = LV_INDEV_STATE_RELEASED;
  } else {
    data->state = LV_INDEV_STATE_PRESSED;
    data->point.x = touchX;
    data->point.y = touchY;
  }
}

void DisplayManager::begin() {
  DEBUG_PRINTLN("Inizializzazione LVGL 9.x...");

  // Inizializza TFT
  tft.init();
  tft.setRotation(1);

  // Calibrazione touch
  uint16_t calData[5] = {313, 3587, 305, 3431, 7};
  tft.setTouch(calData);

  // Inizializza LVGL
  lv_init();

  // Inizializza buffer di rendering
  if (!buf1) {
    buf1 = new lv_color_t[buffer_size];
    if (!buf1) {
      DEBUG_PRINTLN("ERRORE: Fallita allocazione buf1!");
      return;
    }
  }

  if (!buf2) {
    buf2 = new lv_color_t[buffer_size];
    if (!buf2) {
      DEBUG_PRINTLN("ERRORE: Fallita allocazione buf2!");
      delete[] buf1;
      buf1 = nullptr;
      return;
    }
  }

  // Crea display LVGL 9.x
  disp = lv_display_create(DISP_WIDTH, DISP_HEIGHT);
  lv_display_set_flush_cb(disp, disp_flush);
  lv_display_set_buffers(disp, buf1, buf2, buffer_size * sizeof(lv_color_t),
                         LV_DISPLAY_RENDER_MODE_PARTIAL);

  // Crea dispositivo input touch
  touch_indev = lv_indev_create();
  lv_indev_set_type(touch_indev, LV_INDEV_TYPE_POINTER);
  lv_indev_set_read_cb(touch_indev, touchpad_read);

  // Inizializza stili
  init_styles();

  // Setup UI
  setup_ui();
  update_display();

  initialized = true;
  DEBUG_PRINTLN("LVGL 9.x pronto.");
}

void DisplayManager::update() {
  if (!initialized)
    return;

  static uint32_t last_clock_update = 0;
  uint32_t now = millis();

  // Aggiorna orologio ogni secondo
  if (now - last_clock_update > 1000) {
    last_clock_update = now;
    update_clock();
  }

  // Gestione LVGL
  lv_timer_handler();
}

void DisplayManager::setData(float temp, float hum, float targetTemp,
                             float targetHum, bool heater, bool humidifier,
                             bool systemOn, bool wifi, const char *mode) {
  if (!initialized)
    return;

  ui_state.systemOn = systemOn;
  ui_state.wifiConnected = wifi;

  ui_state.temp.current = temp;
  ui_state.temp.setpoint = targetTemp;
  ui_state.temp.active = heater;
  ui_state.temp.enabled = (targetTemp > 0 && systemOn);

  ui_state.hum.current = hum;
  ui_state.hum.setpoint = targetHum;
  ui_state.hum.active = humidifier;
  ui_state.hum.enabled = (targetHum > 0 && systemOn);

  update_display();
}

void DisplayManager::addLog(const char *msg, const char *type) {
  if (!initialized || !logs_list)
    return;

  // Crea elemento log
  lv_obj_t *log_item = lv_obj_create(logs_list);
  lv_obj_set_size(log_item, 440, 30);
  lv_obj_remove_flag(log_item, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_style(log_item, &style_log_item, 0);
  lv_obj_set_flex_flow(log_item, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(log_item, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_all(log_item, 0, 0);
  lv_obj_set_style_pad_column(log_item, 8, 0);

  // Timestamp
  lv_obj_t *log_time = lv_label_create(log_item);
  char time_str[10];
  snprintf(time_str, sizeof(time_str), "%lus", millis() / 1000);
  lv_label_set_text(log_time, time_str);
  lv_obj_set_style_text_color(log_time, COLOR_GRAY_400, 0);
  lv_obj_set_style_text_font(log_time, &lv_font_montserrat_10, 0);
  lv_obj_set_style_min_width(log_time, 45, 0);

  // Messaggio
  lv_obj_t *log_msg = lv_label_create(log_item);
  lv_label_set_text(log_msg, msg);

  // Colore in base al tipo
  lv_obj_set_style_text_font(log_msg, &lv_font_montserrat_12, 0);

  // Scroll automatico
  lv_obj_scroll_to_view(log_item, LV_ANIM_ON);

  // Limita numero di log
  if (lv_obj_get_child_cnt(logs_list) > 20) {
    lv_obj_del(lv_obj_get_child(logs_list, 0));
  }
}

void DisplayManager::clearLogs() {
  if (!initialized || !logs_list)
    return;
  lv_obj_clean(logs_list);
}

void DisplayManager::init_styles() {
  // Stile glass background
  lv_style_init(&style_glass_bg);
  lv_style_set_bg_color(&style_glass_bg, COLOR_WHITE);
  lv_style_set_bg_opa(&style_glass_bg, LV_OPA_60);
  lv_style_set_border_color(&style_glass_bg, COLOR_WHITE);
  lv_style_set_border_opa(&style_glass_bg, LV_OPA_80);
  lv_style_set_border_width(&style_glass_bg, 1);
  lv_style_set_radius(&style_glass_bg, 14);
  lv_style_set_shadow_color(&style_glass_bg, COLOR_SAND);
  lv_style_set_shadow_opa(&style_glass_bg, LV_OPA_20);
  lv_style_set_shadow_width(&style_glass_bg, 10);
  lv_style_set_shadow_ofs_y(&style_glass_bg, 5);
  lv_style_init(&style_setpoint_value);
  lv_style_set_text_color(&style_setpoint_value, COLOR_SAND_DARK);
  lv_style_set_text_font(&style_setpoint_value, &lv_font_montserrat_14);

  // Stile glass border
  lv_style_init(&style_glass_border);
  lv_style_set_border_color(&style_glass_border, COLOR_WHITE);
  lv_style_set_border_opa(&style_glass_border, LV_OPA_80);
  lv_style_set_border_width(&style_glass_border, 1);

  // Stile bottoni
  lv_style_init(&style_btn);
  lv_style_set_bg_color(&style_btn, COLOR_WHITE);
  lv_style_set_bg_opa(&style_btn, LV_OPA_COVER);
  lv_style_set_radius(&style_btn, LV_RADIUS_CIRCLE);
  lv_style_set_shadow_color(&style_btn, lv_color_black());
  lv_style_set_shadow_opa(&style_btn, LV_OPA_20);
  lv_style_set_shadow_width(&style_btn, 2);

  // Stile standby ON
  lv_style_init(&style_btn_standby_on);
  lv_style_set_bg_color(&style_btn_standby_on, COLOR_SUCCESS);
  lv_style_set_bg_opa(&style_btn_standby_on, LV_OPA_COVER);
  lv_style_set_shadow_color(&style_btn_standby_on, COLOR_SUCCESS);
  lv_style_set_shadow_opa(&style_btn_standby_on, LV_OPA_20);
  lv_style_set_shadow_width(&style_btn_standby_on, 2);

  // Stile standby OFF
  lv_style_init(&style_btn_standby_off);
  lv_style_set_bg_color(&style_btn_standby_off, COLOR_ERROR);
  lv_style_set_bg_opa(&style_btn_standby_off, LV_OPA_COVER);
  lv_style_set_shadow_color(&style_btn_standby_off, COLOR_ERROR);
  lv_style_set_shadow_opa(&style_btn_standby_off, LV_OPA_20);
  lv_style_set_shadow_width(&style_btn_standby_off, 2);

  // Stile valore grande
  lv_style_init(&style_value_large);
  lv_style_set_text_color(&style_value_large, COLOR_GRAY_800);
  lv_style_set_text_font(&style_value_large, &lv_font_montserrat_48);

  // Stile unità
  lv_style_init(&style_unit);
  lv_style_set_text_color(&style_unit, COLOR_GRAY_500);
  lv_style_set_text_font(&style_unit, &lv_font_montserrat_18);

  // Stile log item
  lv_style_init(&style_log_item);
  lv_style_set_border_side(&style_log_item, LV_BORDER_SIDE_BOTTOM);
  lv_style_set_border_color(&style_log_item, lv_color_black());
  lv_style_set_border_opa(&style_log_item, LV_OPA_10);
  lv_style_set_border_width(&style_log_item, 1);
  lv_style_set_bg_opa(&style_log_item, LV_OPA_TRANSP);
}

lv_obj_t *DisplayManager::create_glass_container(lv_obj_t *parent, int width,
                                                 int height, int radius) {
  lv_obj_t *container = lv_obj_create(parent);
  lv_obj_set_size(container, width, height);
  lv_obj_remove_flag(container, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_style(container, &style_glass_bg, 0);
  lv_obj_set_style_radius(container, radius, 0);

  return container;
}

void DisplayManager::create_header(lv_obj_t *parent) {
  lv_obj_t *header = lv_obj_create(parent);
  lv_obj_set_size(header, 456, 24);
  lv_obj_remove_flag(header, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_bg_opa(header, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(header, 0, 0);
  lv_obj_set_style_pad_all(header, 0, 0);
  lv_obj_align(header, LV_ALIGN_TOP_MID, 0, 0);
  lv_obj_set_flex_flow(header, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(header, LV_FLEX_ALIGN_SPACE_BETWEEN,
                        LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

  // Titolo
  lv_obj_t *title = lv_label_create(header);
  lv_label_set_text(title, "Climate Control");
  lv_obj_set_style_text_color(title, COLOR_GRAY_800, 0);
  lv_obj_set_style_text_font(title, &lv_font_montserrat_14, 0);

  // Container status bar
  lv_obj_t *status_bar = lv_obj_create(header);
  lv_obj_set_size(status_bar, 100, 24);
  lv_obj_remove_flag(status_bar, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_bg_opa(status_bar, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(status_bar, 0, 0);
  lv_obj_set_flex_flow(status_bar, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(status_bar, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_CENTER);

  // WiFi icon
  wifi_icon = lv_label_create(status_bar);
  lv_label_set_text(wifi_icon, LV_SYMBOL_WIFI);
  lv_obj_set_style_text_color(wifi_icon, COLOR_ERROR, 0);
  lv_obj_set_style_text_font(wifi_icon, &lv_font_montserrat_14, 0);

  // Container orologio
  lv_obj_t *time_container = lv_obj_create(status_bar);
  lv_obj_set_size(time_container, 45, 24);
  lv_obj_remove_flag(time_container, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_bg_opa(time_container, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(time_container, 0, 0);
  lv_obj_set_flex_flow(time_container, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(time_container, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_CENTER);

  // Ora
  clock_time = lv_label_create(time_container);
  lv_label_set_text(clock_time, "12:30");
  lv_obj_set_style_text_color(clock_time, COLOR_GRAY_800, 0);
  lv_obj_set_style_text_font(clock_time, &lv_font_montserrat_10, 0);

  // Data
  clock_date = lv_label_create(time_container);
  lv_label_set_text(clock_date, "18/12");
  lv_obj_set_style_text_color(clock_date, COLOR_GRAY_500, 0);
  lv_obj_set_style_text_font(clock_date, &lv_font_montserrat_8, 0);
}

ControlCard DisplayManager::create_control_card(lv_obj_t *parent,
                                                const char *type,
                                                const char *title) {
  ControlCard card;
  card.type = type;

  // Inizializza stili della card
  lv_style_init(&card.style_card);
  lv_style_init(&card.style_card_disabled);
  lv_style_init(&card.style_mode_active);
  lv_style_init(&card.style_mode_standby);

  // Card principale
  card.card = create_glass_container(parent, 218, 180, 14);
  lv_obj_set_style_pad_all(card.card, 10, 0);

  // Header card
  lv_obj_t *card_header = lv_obj_create(card.card);
  lv_obj_set_size(card_header, 198, 18);
  lv_obj_remove_flag(card_header, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_bg_opa(card_header, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(card_header, 0, 0);
  lv_obj_set_style_pad_all(card_header, 0, 0);
  lv_obj_align(card_header, LV_ALIGN_TOP_MID, 0, 0);
  lv_obj_set_flex_flow(card_header, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(card_header, LV_FLEX_ALIGN_SPACE_BETWEEN,
                        LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

  // Label sensore
  card.label = lv_label_create(card_header);
  lv_label_set_text(card.label, title);
  lv_obj_set_style_text_color(card.label, COLOR_GRAY_500, 0);
  lv_obj_set_style_text_font(card.label, &lv_font_montserrat_12, 0);
  lv_obj_set_style_text_letter_space(card.label, 1, 0);

  // Toggle power button
  card.power_btn = lv_button_create(card_header);
  lv_obj_set_size(card.power_btn, 16, 16);
  lv_obj_set_style_bg_opa(card.power_btn, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(card.power_btn, 0, 0);

  lv_obj_t *power_icon = lv_label_create(card.power_btn);
  lv_label_set_text(power_icon, LV_SYMBOL_POWER);
  lv_obj_set_style_text_color(power_icon, COLOR_GRAY_400, 0);
  lv_obj_set_style_text_font(power_icon, &lv_font_montserrat_14, 0);
  lv_obj_center(power_icon);
  lv_obj_add_event(card.power_btn, toggle_card_cb, LV_EVENT_CLICKED,
                   (void *)type);

  // Container valore
  lv_obj_t *value_container = lv_obj_create(card.card);
  lv_obj_set_size(value_container, 198, 80);
  lv_obj_remove_flag(value_container, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_bg_opa(value_container, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(value_container, 0, 0);
  lv_obj_align(value_container, LV_ALIGN_CENTER, 0, 0);

  // Valore grande
  card.value_large = lv_label_create(value_container);
  lv_label_set_text(card.value_large,
                    (strcmp(type, "temp") == 0) ? "24.5" : "60");
  lv_obj_add_style(card.value_large, &style_value_large, 0);
  lv_obj_align(card.value_large, LV_ALIGN_CENTER, 0, 0);

  // Unità
  card.unit = lv_label_create(value_container);
  lv_label_set_text(card.unit, (strcmp(type, "temp") == 0) ? "°C" : "%");
  lv_obj_add_style(card.unit, &style_unit, 0);
  lv_obj_align_to(card.unit, card.value_large, LV_ALIGN_OUT_RIGHT_MID, 2, 0);

  // Label SETPOINT
  lv_obj_t *setpoint_label = lv_label_create(card.card);
  lv_label_set_text(setpoint_label, "SETPOINT");
  lv_obj_set_style_text_color(setpoint_label, COLOR_GRAY_500, 0);
  lv_obj_set_style_text_font(setpoint_label, &lv_font_montserrat_10, 0);
  lv_obj_set_style_text_opa(setpoint_label, LV_OPA_80, 0);
  lv_obj_align(setpoint_label, LV_ALIGN_TOP_MID, 0, 125);

  // Controllo setpoint
  lv_obj_t *setpoint_control = lv_obj_create(card.card);
  lv_obj_set_size(setpoint_control, 198, 32);
  lv_obj_set_style_radius(setpoint_control, 8, 0);
  lv_obj_set_style_bg_color(setpoint_control, COLOR_WHITE, 0);
  lv_obj_set_style_bg_opa(setpoint_control, LV_OPA_50, 0);
  lv_obj_set_style_border_color(setpoint_control, COLOR_WHITE, 0);
  lv_obj_set_style_border_opa(setpoint_control, LV_OPA_60, 0);
  lv_obj_set_style_border_width(setpoint_control, 1, 0);
  lv_obj_align(setpoint_control, LV_ALIGN_TOP_MID, 0, 140);
  lv_obj_set_flex_flow(setpoint_control, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(setpoint_control, LV_FLEX_ALIGN_SPACE_BETWEEN,
                        LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_hor(setpoint_control, 5, 0);

  // Pulsante meno
  card.btn_minus = lv_button_create(setpoint_control);
  lv_obj_set_size(card.btn_minus, 24, 24);
  lv_obj_add_style(card.btn_minus, &style_btn, 0);

  lv_obj_t *minus_label = lv_label_create(card.btn_minus);
  lv_label_set_text(minus_label, "-");
  lv_obj_set_style_text_color(minus_label, COLOR_GRAY_500, 0);
  lv_obj_set_style_text_font(minus_label, &lv_font_montserrat_14, 0);
  lv_obj_center(minus_label);
  lv_obj_add_event(card.btn_minus, adjust_setpoint_cb, LV_EVENT_CLICKED,
                   (void *)(strcmp(type, "temp") == 0 ? "t-0.5" : "h-5"));

  // Valore setpoint
  card.setpoint_value = lv_label_create(setpoint_control);
  lv_label_set_text(card.setpoint_value,
                    (strcmp(type, "temp") == 0) ? "25.0°" : "65%");
  lv_obj_set_style_text_color(card.setpoint_value, COLOR_SAND_DARK, 0);
  lv_obj_add_style(card.setpoint_value, &style_setpoint_value, 0);
  lv_obj_set_style_min_width(card.setpoint_value, 48, 0);

  // Pulsante più
  card.btn_plus = lv_button_create(setpoint_control);
  lv_obj_set_size(card.btn_plus, 24, 24);
  lv_obj_add_style(card.btn_plus, &style_btn, 0);

  lv_obj_t *plus_label = lv_label_create(card.btn_plus);
  lv_label_set_text(plus_label, "+");
  lv_obj_set_style_text_color(plus_label, COLOR_GRAY_500, 0);
  lv_obj_set_style_text_font(plus_label, &lv_font_montserrat_14, 0);
  lv_obj_center(plus_label);
  lv_obj_add_event(card.btn_plus, adjust_setpoint_cb, LV_EVENT_CLICKED,
                   (void *)(strcmp(type, "temp") == 0 ? "t0.5" : "h5"));

  // Indicatore modalità
  card.mode_indicator = lv_obj_create(card.card);
  lv_obj_set_size(card.mode_indicator, 198, 26);
  lv_obj_set_style_radius(card.mode_indicator, 12, 0);
  lv_obj_set_style_bg_color(card.mode_indicator, COLOR_WHITE, 0);
  lv_obj_set_style_bg_opa(card.mode_indicator, LV_OPA_30, 0);
  lv_obj_set_style_border_width(card.mode_indicator, 0, 0);
  lv_obj_align(card.mode_indicator, LV_ALIGN_BOTTOM_MID, 0, -10);
  lv_obj_set_flex_flow(card.mode_indicator, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(card.mode_indicator, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_hor(card.mode_indicator, 12, 0);
  lv_obj_set_style_pad_column(card.mode_indicator, 6, 0);

  // Icona modalità
  card.mode_icon = lv_label_create(card.mode_indicator);
  lv_label_set_text(card.mode_icon, (strcmp(type, "temp") == 0) ? "🔥" : "💧");
  lv_obj_set_style_text_font(card.mode_icon, &lv_font_montserrat_14, 0);

  // Testo modalità
  card.mode_text = lv_label_create(card.mode_indicator);
  lv_label_set_text(card.mode_text,
                    (strcmp(type, "temp") == 0) ? "HEAT" : "HUMID");
  lv_obj_set_style_text_color(card.mode_text, COLOR_GRAY_500, 0);
  lv_obj_set_style_text_font(card.mode_text, &lv_font_montserrat_10, 0);

  return card;
}

void DisplayManager::create_footer(lv_obj_t *parent) {
  lv_obj_t *footer = lv_obj_create(parent);
  lv_obj_set_size(footer, 456, 24);
  lv_obj_remove_flag(footer, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_bg_opa(footer, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(footer, 0, 0);
  lv_obj_set_flex_flow(footer, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(footer, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_all(footer, 0, 0);
  lv_obj_set_style_pad_column(footer, 15, 0);
  lv_obj_align(footer, LV_ALIGN_BOTTOM_MID, 0, 0);

  // LOGS Button
  lv_obj_t *btn_logs = lv_button_create(footer);
  lv_obj_set_size(btn_logs, 80, 22);
  lv_obj_set_style_radius(btn_logs, 20, 0);
  lv_obj_set_style_bg_color(btn_logs, COLOR_WHITE, 0);
  lv_obj_set_style_bg_opa(btn_logs, LV_OPA_50, 0);
  lv_obj_set_style_border_color(btn_logs, COLOR_WHITE, 0);
  lv_obj_set_style_border_opa(btn_logs, LV_OPA_60, 0);
  lv_obj_set_style_border_width(btn_logs, 1, 0);

  lv_obj_t *logs_container = lv_obj_create(btn_logs);
  lv_obj_set_size(logs_container, 80, 22);
  lv_obj_set_style_bg_opa(logs_container, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(logs_container, 0, 0);
  lv_obj_set_flex_flow(logs_container, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(logs_container, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_all(logs_container, 0, 0);
  lv_obj_set_style_pad_column(logs_container, 6, 0);
  lv_obj_center(logs_container);

  lv_obj_t *logs_icon = lv_label_create(logs_container);
  lv_label_set_text(logs_icon, LV_SYMBOL_LIST);
  lv_obj_set_style_text_color(logs_icon, COLOR_GRAY_500, 0);
  lv_obj_set_style_text_font(logs_icon, &lv_font_montserrat_14, 0);

  lv_obj_t *logs_label = lv_label_create(logs_container);
  lv_label_set_text(logs_label, "LOGS");
  lv_obj_set_style_text_color(logs_label, COLOR_GRAY_500, 0);
  lv_obj_set_style_text_font(logs_label, &lv_font_montserrat_10, 0);
  lv_obj_set_style_text_letter_space(logs_label, 1, 0);

  lv_obj_add_event(btn_logs, toggle_view_cb, LV_EVENT_CLICKED,
                   (void *)"to_logs");

  // STANDBY Button
  standby_btn = lv_button_create(footer);
  lv_obj_set_size(standby_btn, 80, 22);
  lv_obj_set_style_radius(standby_btn, 20, 0);
  lv_obj_add_style(standby_btn, &style_btn_standby_off, 0);
  lv_obj_set_style_border_width(standby_btn, 0, 0);

  lv_obj_t *standby_container = lv_obj_create(standby_btn);
  lv_obj_set_size(standby_container, 80, 22);
  lv_obj_set_style_bg_opa(standby_container, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(standby_container, 0, 0);
  lv_obj_set_flex_flow(standby_container, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(standby_container, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_all(standby_container, 0, 0);
  lv_obj_set_style_pad_column(standby_container, 6, 0);
  lv_obj_center(standby_container);

  lv_obj_t *standby_icon = lv_label_create(standby_container);
  lv_label_set_text(standby_icon, LV_SYMBOL_POWER);
  lv_obj_set_style_text_color(standby_icon, COLOR_WHITE, 0);
  lv_obj_set_style_text_font(standby_icon, &lv_font_montserrat_14, 0);

  standby_label = lv_label_create(standby_container);
  lv_label_set_text(standby_label, "OFF");
  lv_obj_set_style_text_color(standby_label, COLOR_WHITE, 0);
  lv_obj_set_style_text_font(standby_label, &lv_font_montserrat_10, 0);
  lv_obj_set_style_text_letter_space(standby_label, 1, 0);

  lv_obj_add_event(standby_btn, toggle_global_standby_cb, LV_EVENT_CLICKED,
                   NULL);
}

void DisplayManager::create_logs_view(lv_obj_t *parent) {
  view_logs = lv_obj_create(parent);
  lv_obj_set_size(view_logs, 480, 320);
  lv_obj_add_flag(view_logs, LV_OBJ_FLAG_HIDDEN);
  lv_obj_set_style_pad_all(view_logs, 5, 0);
  lv_obj_set_style_pad_top(view_logs, 12, 0);

  // Header logs
  lv_obj_t *logs_header = lv_obj_create(view_logs);
  lv_obj_set_size(logs_header, 456, 32);
  lv_obj_remove_flag(logs_header, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_bg_opa(logs_header, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(logs_header, 0, 0);
  lv_obj_set_style_border_side(logs_header, LV_BORDER_SIDE_BOTTOM, 0);
  lv_obj_set_style_border_color(logs_header, lv_color_black(), 0);
  lv_obj_set_style_border_opa(logs_header, LV_OPA_10, 0);
  lv_obj_set_style_border_width(logs_header, 1, 0);
  lv_obj_align(logs_header, LV_ALIGN_TOP_MID, 0, 0);

  // Back button
  lv_obj_t *btn_back = lv_button_create(logs_header);
  lv_obj_set_size(btn_back, 70, 25);
  lv_obj_set_style_radius(btn_back, 8, 0);
  lv_obj_set_style_bg_color(btn_back, COLOR_WHITE, 0);
  lv_obj_set_style_bg_opa(btn_back, LV_OPA_50, 0);
  lv_obj_set_style_border_color(btn_back, COLOR_WHITE, 0);
  lv_obj_set_style_border_opa(btn_back, LV_OPA_60, 0);
  lv_obj_set_style_border_width(btn_back, 1, 0);
  lv_obj_set_flex_flow(btn_back, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(btn_back, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_hor(btn_back, 8, 0);
  lv_obj_set_style_pad_column(btn_back, 4, 0);
  lv_obj_align(btn_back, LV_ALIGN_LEFT_MID, 0, 0);

  lv_obj_t *back_icon = lv_label_create(btn_back);
  lv_label_set_text(back_icon, LV_SYMBOL_LEFT);
  lv_obj_set_style_text_color(back_icon, COLOR_GRAY_500, 0);
  lv_obj_set_style_text_font(back_icon, &lv_font_montserrat_14, 0);

  lv_obj_t *back_label = lv_label_create(btn_back);
  lv_label_set_text(back_label, "BACK");
  lv_obj_set_style_text_color(back_label, COLOR_GRAY_500, 0);
  lv_obj_set_style_text_font(back_label, &lv_font_montserrat_14, 0);

  lv_obj_add_event(btn_back, toggle_view_cb, LV_EVENT_CLICKED,
                   (void *)"to_dashboard");

  // Title
  lv_obj_t *logs_title = lv_label_create(logs_header);
  lv_label_set_text(logs_title, "SYSTEM LOGS");
  lv_obj_set_style_text_color(logs_title, COLOR_GRAY_500, 0);
  lv_obj_set_style_text_font(logs_title, &lv_font_montserrat_14, 0);
  lv_obj_align(logs_title, LV_ALIGN_CENTER, 0, 0);

  // Logs list
  logs_list = lv_obj_create(view_logs);
  lv_obj_set_size(logs_list, 456, 260);
  lv_obj_set_style_radius(logs_list, 12, 0);
  lv_obj_set_style_bg_color(logs_list, COLOR_WHITE, 0);
  lv_obj_set_style_bg_opa(logs_list, LV_OPA_40, 0);
  lv_obj_set_style_border_color(logs_list, COLOR_WHITE, 0);
  lv_obj_set_style_border_opa(logs_list, LV_OPA_50, 0);
  lv_obj_set_style_border_width(logs_list, 1, 0);
  lv_obj_align(logs_list, LV_ALIGN_TOP_MID, 0, 40);
  lv_obj_set_flex_flow(logs_list, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_all(logs_list, 8, 0);
}

void DisplayManager::setup_ui() {
  lv_obj_t *scr = lv_screen_active();

  // Gradient
  static lv_style_t style_bg;
  lv_style_init(&style_bg);
  lv_style_set_bg_color(&style_bg, COLOR_ROSE_LIGHT);
  lv_obj_add_style(scr, &style_bg, 0);

  // Dashboard View
  view_dashboard = lv_obj_create(scr);
  lv_obj_set_size(view_dashboard, 480, 320);
  lv_obj_set_style_bg_opa(view_dashboard, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(view_dashboard, 0, 0);
  lv_obj_set_style_pad_all(view_dashboard, 5, 0);
  lv_obj_set_style_pad_top(view_dashboard, 12, 0);

  create_header(view_dashboard);

  // Main content grid
  lv_obj_t *main_content = lv_obj_create(view_dashboard);
  lv_obj_set_size(main_content, 456, 230);
  lv_obj_remove_flag(main_content, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_bg_opa(main_content, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(main_content, 0, 0);
  lv_obj_set_flex_flow(main_content, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(main_content, LV_FLEX_ALIGN_SPACE_BETWEEN,
                        LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_all(main_content, 0, 0);
  lv_obj_align(main_content, LV_ALIGN_TOP_MID, 0, 30);

  // Create cards
  temp_card = create_control_card(main_content, "temp", "Temperature");
  hum_card = create_control_card(main_content, "hum", "Humidity");

  create_footer(view_dashboard);

  // Logs View
  create_logs_view(scr);
}

void DisplayManager::update_display() {
  if (!initialized)
    return;

  // Sistema globale
  if (ui_state.systemOn) {
    lv_obj_remove_style(standby_btn, &style_btn_standby_off, 0);
    lv_obj_add_style(standby_btn, &style_btn_standby_on, 0);
    lv_label_set_text(standby_label, "ON");
  } else {
    lv_obj_remove_style(standby_btn, &style_btn_standby_on, 0);
    lv_obj_add_style(standby_btn, &style_btn_standby_off, 0);
    lv_label_set_text(standby_label, "OFF");
  }

  // WiFi
  lv_obj_set_style_text_color(
      wifi_icon, ui_state.wifiConnected ? COLOR_SUCCESS : COLOR_ERROR, 0);

  // Aggiorna card
  update_card_state(temp_card, ui_state.temp, true);
  update_card_state(hum_card, ui_state.hum, false);

  // Valori numerici
  lv_label_set_text_fmt(temp_card.value_large, "%.1f", ui_state.temp.current);
  lv_label_set_text_fmt(temp_card.setpoint_value, "%.1f°",
                        ui_state.temp.setpoint);

  lv_label_set_text_fmt(hum_card.value_large, "%.0f", ui_state.hum.current);
  lv_label_set_text_fmt(hum_card.setpoint_value, "%.0f%%",
                        ui_state.hum.setpoint);
}

void DisplayManager::update_card_state(ControlCard &card,
                                       const CardState &state, bool is_temp) {
  // Logica identica a HTML/JavaScript originale
  if (!state.enabled || !ui_state.systemOn) {
    // Card disabilitata
    lv_obj_set_style_bg_opa(card.card, LV_OPA_60, 0);
    lv_obj_set_style_bg_opa(card.mode_indicator, LV_OPA_30, 0);
    lv_obj_set_style_bg_color(card.mode_indicator, COLOR_WHITE, 0);
    lv_obj_set_style_border_color(card.mode_indicator, lv_color_black(), 0);
    lv_obj_set_style_border_opa(card.mode_indicator, LV_OPA_10, 0);
    lv_obj_set_style_border_width(card.mode_indicator, 1, 0);

    if (!ui_state.systemOn) {
      lv_label_set_text(card.mode_text, "SYSTEM OFF");
    } else {
      lv_label_set_text(card.mode_text, "STAND-BY");
    }
    lv_obj_set_style_text_color(card.mode_text, COLOR_GRAY_400, 0);
  } else {
    // Card abilitata
    lv_obj_set_style_bg_opa(card.card, LV_OPA_COVER, 0);

    // Controlla se attivo
    bool isActive = false;
    if (is_temp) {
      isActive = state.current < state.setpoint - 0.3;
      lv_label_set_text(card.mode_text, isActive ? "HEATING" : "STAND-BY");
    } else {
      isActive = state.current < state.setpoint - 2;
      lv_label_set_text(card.mode_text, isActive ? "HUMIDIFY" : "STAND-BY");
    }

    if (isActive) {
      // Modalità attiva
      lv_obj_set_style_bg_color(card.mode_indicator, COLOR_WHITE, 0);
      lv_obj_set_style_bg_opa(card.mode_indicator, LV_OPA_COVER, 0);
      lv_obj_set_style_border_color(card.mode_indicator, lv_color_black(), 0);
      lv_obj_set_style_border_opa(card.mode_indicator, LV_OPA_10, 0);
      lv_obj_set_style_border_width(card.mode_indicator, 1, 0);
      lv_obj_set_style_shadow_color(card.mode_indicator, lv_color_black(), 0);
      lv_obj_set_style_shadow_opa(card.mode_indicator, LV_OPA_10, 0);
      lv_obj_set_style_shadow_width(card.mode_indicator, 4, 0);

      lv_obj_set_style_text_color(card.mode_text,
                                  is_temp ? COLOR_ROSE : COLOR_SAND, 0);
    } else {
      // Modalità standby
      lv_obj_set_style_bg_opa(card.mode_indicator, LV_OPA_30, 0);
      lv_obj_set_style_bg_color(card.mode_indicator, COLOR_WHITE, 0);
      lv_obj_set_style_border_color(card.mode_indicator, lv_color_black(), 0);
      lv_obj_set_style_border_opa(card.mode_indicator, LV_OPA_10, 0);
      lv_obj_set_style_border_width(card.mode_indicator, 1, 0);
      lv_obj_set_style_text_color(card.mode_text, COLOR_GRAY_500, 0);
    }
  }

  // Colore pulsante power
  lv_obj_t *power_icon = lv_obj_get_child(card.power_btn, 0);
  if (power_icon) {
    lv_obj_set_style_text_color(
        power_icon,
        (state.enabled && ui_state.systemOn) ? COLOR_SUCCESS : COLOR_GRAY_400,
        0);
  }
}

void DisplayManager::update_clock() {
  static uint8_t hour = 12, minute = 30, day = 18, month = 12;

  // Simulazione orologio - sostituire con RTC reale
  minute++;
  if (minute >= 60) {
    minute = 0;
    hour = (hour + 1) % 24;
  }

  if (clock_time) {
    lv_label_set_text_fmt(clock_time, "%02d:%02d", hour, minute);
  }

  if (clock_date) {
    lv_label_set_text_fmt(clock_date, "%02d/%02d", day, month);
  }
}

// ==================== CALLBACKS STATICHE ====================

extern bool systemOperational;
extern ControlLogic control;

void DisplayManager::toggle_global_standby_cb(lv_event_t *e) {
  systemOperational = !systemOperational;

  // Safety: Reset sensors when system goes to standby
  if (!systemOperational) {
    display.ui_state.temp.enabled = false;
    display.ui_state.hum.enabled = false;
  }

  display.ui_state.systemOn = systemOperational;
  display.update_display();
}

void DisplayManager::toggle_view_cb(lv_event_t *e) {
  const char *action = (const char *)lv_event_get_user_data(e);

  if (strcmp(action, "to_logs") == 0) {
    lv_obj_remove_flag(display.view_logs, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(display.view_dashboard, LV_OBJ_FLAG_HIDDEN);
  } else { // "to_dashboard"
    lv_obj_add_flag(display.view_logs, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(display.view_dashboard, LV_OBJ_FLAG_HIDDEN);
  }
}

void DisplayManager::toggle_card_cb(lv_event_t *e) {
  if (!display.ui_state.systemOn)
    return;

  const char *type = (const char *)lv_event_get_user_data(e);

  if (strcmp(type, "temp") == 0) {
    display.ui_state.temp.enabled = !display.ui_state.temp.enabled;
  } else if (strcmp(type, "hum") == 0) {
    display.ui_state.hum.enabled = !display.ui_state.hum.enabled;
  }

  display.update_display();
}

void DisplayManager::adjust_setpoint_cb(lv_event_t *e) {
  if (!display.ui_state.systemOn)
    return;

  const char *data = (const char *)lv_event_get_user_data(e);
  char type = data[0];
  float delta = atof(data + 1);

  if (type == 't') {
    if (!display.ui_state.temp.enabled)
      return;
    control.setTemperatureSetpoint(control.getTemperatureSetpoint() + delta);
    display.ui_state.temp.setpoint = control.getTemperatureSetpoint();
  } else if (type == 'h') {
    if (!display.ui_state.hum.enabled)
      return;
    control.setHumiditySetpoint(control.getHumiditySetpoint() + delta);
    display.ui_state.hum.setpoint = control.getHumiditySetpoint();
  }

  display.update_display();
}

void DisplayManager::debugPrint(const char *message) { DEBUG_PRINTLN(message); }