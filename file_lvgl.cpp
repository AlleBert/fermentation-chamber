#include <TFT_eSPI.h>
#include <TFT_eSPI_LVGL.h>
#include <WiFi.h>
#include <lvgl.h>
#include <time.h>


// -------------------------------
// Palette colori (esatti dall'HTML)
#define COLOR_ROSE lv_color_make(0xD4, 0x8C, 0x9E)
#define COLOR_ROSE_LIGHT lv_color_make(0xFC, 0xEF, 0xF2)
#define COLOR_ROSE_TRANS                                                       \
  lv_color_make(0xD4, 0x8C, 0x9E) // Opacità gestita separatamente
#define COLOR_SAND lv_color_make(0xB0, 0x89, 0x68)
#define COLOR_SAND_DARK lv_color_make(0x96, 0x72, 0x53)
#define COLOR_CREAM lv_color_make(0xFD, 0xFB, 0xF7)
#define COLOR_GRAY_800 lv_color_make(0x1F, 0x29, 0x37)
#define COLOR_GRAY_500 lv_color_make(0x6B, 0x72, 0x80)
#define COLOR_GRAY_400 lv_color_make(0x9C, 0xA3, 0xAF)
#define COLOR_SUCCESS lv_color_make(0x10, 0xB9, 0x81)
#define COLOR_ERROR lv_color_make(0xEF, 0x44, 0x44)
#define COLOR_WHITE lv_color_make(0xFF, 0xFF, 0xFF)
#define COLOR_TRANSPARENT lv_color_make(0x00, 0x00, 0x00)

// -------------------------------
// TFT LVGL Driver
TFT_eSPI tft = TFT_eSPI();
TFT_eSPI_LVGL tft_lvgl(&tft);

// -------------------------------
// Variabili globali
lv_obj_t *scr;
lv_obj_t *view_dashboard;
lv_obj_t *view_logs;

// Stato del sistema (replica dello JavaScript)
struct SystemState {
  bool systemOn = false;
  bool wifiConnected = true;
  struct {
    bool enabled = false;
    float current = 24.5;
    float setpoint = 25.0;
    bool heating = false;
  } temperature;
  struct {
    bool enabled = false;
    float current = 60;
    float setpoint = 65;
    bool humidifying = false;
  } humidity;
} state;

// -------------------------------
// Stili personalizzati
static lv_style_t style_glass_bg;
static lv_style_t style_glass_border;
static lv_style_t style_card;
static lv_style_t style_card_off;
static lv_style_t style_title;
static lv_style_t style_sensor_label;
static lv_style_t style_value_large;
static lv_style_t style_unit;
static lv_style_t style_setpoint_value;
static lv_style_t style_mode_indicator;
static lv_style_t style_mode_active;
static lv_style_t style_mode_standby;
static lv_style_t style_btn;
static lv_style_t style_btn_standby;
static lv_style_t style_btn_standby_on;
static lv_style_t style_nav_button;
static lv_style_t style_log_item;

// -------------------------------
// Funzioni helper per effetti glass
lv_obj_t *create_glass_container(lv_obj_t *parent, int width, int height,
                                 int radius) {
  lv_obj_t *container = lv_obj_create(parent);
  lv_obj_set_size(container, width, height);
  lv_obj_clear_flag(container, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_radius(container, radius, 0);

  // Effetto glass (simulato con gradiente bianco trasparente)
  static lv_grad_dsc_t grad;
  grad.dir = LV_GRAD_DIR_VER;
  grad.stops_count = 2;
  grad.stops[0].color = lv_color_make(0xFF, 0xFF, 0xFF);
  grad.stops[0].opa = LV_OPA_65; // 65% opacità
  grad.stops[0].frac = 0;
  grad.stops[1].color = lv_color_make(0xFF, 0xFF, 0xFF);
  grad.stops[1].opa = LV_OPA_45;
  grad.stops[1].frac = 255;

  lv_obj_set_style_bg_grad(container, &grad, 0);
  lv_obj_set_style_bg_opa(container, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(container, 1, 0);
  lv_obj_set_style_border_color(container, lv_color_make(0xFF, 0xFF, 0xFF), 0);
  lv_obj_set_style_border_opa(container, LV_OPA_80, 0);
  lv_obj_set_style_shadow_width(container, 10, 0);
  lv_obj_set_style_shadow_color(container, lv_color_make(0xB0, 0x89, 0x68), 0);
  lv_obj_set_style_shadow_opa(container, LV_OPA_10, 0);
  lv_obj_set_style_shadow_spread(container, -5, 0);

  return container;
}

// -------------------------------
// Creazione header (WiFi, clock, titolo)
lv_obj_t *create_header(lv_obj_t *parent) {
  lv_obj_t *header = lv_obj_create(parent);
  lv_obj_set_size(header, 456, 24);
  lv_obj_clear_flag(header, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_bg_opa(header, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(header, 0, 0);
  lv_obj_set_style_pad_all(header, 0, 0);

  // Titolo a sinistra
  lv_obj_t *title = lv_label_create(header);
  lv_label_set_text(title, "Climate Control");
  lv_obj_set_style_text_color(title, COLOR_GRAY_800, 0);
  lv_obj_set_style_text_font(title, &lv_font_montserrat_14, 0);
  lv_obj_set_style_text_weight(title, LV_FONT_WEIGHT_600, 0);
  lv_obj_align(title, LV_ALIGN_LEFT_MID, 0, 0);

  // Container status bar a destra
  lv_obj_t *status_bar = lv_obj_create(header);
  lv_obj_set_size(status_bar, 100, 24);
  lv_obj_clear_flag(status_bar, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_bg_opa(status_bar, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(status_bar, 0, 0);
  lv_obj_align(status_bar, LV_ALIGN_RIGHT_MID, 0, 0);

  // WiFi icon (simulata con label)
  lv_obj_t *wifi_icon = lv_label_create(status_bar);
  lv_label_set_text(wifi_icon, LV_SYMBOL_WIFI);
  lv_obj_set_style_text_color(wifi_icon, COLOR_SUCCESS, 0);
  lv_obj_set_style_text_font(wifi_icon, &lv_font_montserrat_18, 0);
  lv_obj_align(wifi_icon, LV_ALIGN_LEFT_MID, 0, -1);

  // Container orologio
  lv_obj_t *time_container = lv_obj_create(status_bar);
  lv_obj_set_size(time_container, 45, 24);
  lv_obj_clear_flag(time_container, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_bg_opa(time_container, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(time_container, 0, 0);
  lv_obj_set_flex_flow(time_container, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(time_container, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_CENTER);
  lv_obj_align(time_container, LV_ALIGN_RIGHT_MID, 0, 0);

  // Ora
  lv_obj_t *clock_time = lv_label_create(time_container);
  lv_label_set_text(clock_time, "12:30");
  lv_obj_set_style_text_color(clock_time, COLOR_GRAY_800, 0);
  lv_obj_set_style_text_font(clock_time, &lv_font_montserrat_11, 0);
  lv_obj_set_style_text_weight(clock_time, LV_FONT_WEIGHT_600, 0);

  // Data
  lv_obj_t *clock_date = lv_label_create(time_container);
  lv_label_set_text(clock_date, "18/12");
  lv_obj_set_style_text_color(clock_date, COLOR_GRAY_500, 0);
  lv_obj_set_style_text_font(clock_date, &lv_font_montserrat_8, 0);
  lv_obj_set_style_text_weight(clock_date, LV_FONT_WEIGHT_500, 0);

  return header;
}

// -------------------------------
// Creazione card di controllo
typedef struct {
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
} ControlCard;

ControlCard create_control_card(lv_obj_t *parent, const char *type,
                                const char *title) {
  ControlCard card;
  card.type = type;

  // Card principale
  card.card = create_glass_container(parent, 218, 180, 14);
  lv_obj_set_style_pad_all(card.card, 10, 0);

  // Header della card
  lv_obj_t *card_header = lv_obj_create(card.card);
  lv_obj_set_size(card_header, 198, 18);
  lv_obj_clear_flag(card_header, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_bg_opa(card_header, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(card_header, 0, 0);
  lv_obj_set_style_pad_all(card_header, 0, 0);
  lv_obj_align(card_header, LV_ALIGN_TOP_MID, 0, 0);

  // Label sensore
  card.label = lv_label_create(card_header);
  lv_label_set_text(card.label, title);
  lv_obj_set_style_text_color(card.label, COLOR_GRAY_500, 0);
  lv_obj_set_style_text_font(card.label, &lv_font_montserrat_11, 0);
  lv_obj_set_style_text_weight(card.label, LV_FONT_WEIGHT_500, 0);
  lv_obj_set_style_text_letter_space(card.label, 1, 0);
  lv_obj_align(card.label, LV_ALIGN_LEFT_MID, 0, 0);

  // Pulsante power (icona)
  card.power_btn = lv_btn_create(card_header);
  lv_obj_set_size(card.power_btn, 16, 16);
  lv_obj_clear_flag(card.power_btn, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_bg_opa(card.power_btn, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(card.power_btn, 0, 0);
  lv_obj_align(card.power_btn, LV_ALIGN_RIGHT_MID, 0, 0);

  lv_obj_t *power_icon = lv_label_create(card.power_btn);
  lv_label_set_text(power_icon, LV_SYMBOL_POWER);
  lv_obj_set_style_text_color(power_icon, COLOR_GRAY_400, 0);
  lv_obj_set_style_text_font(power_icon, &lv_font_montserrat_14, 0);
  lv_obj_center(power_icon);

  // Container valore principale
  lv_obj_t *value_container = lv_obj_create(card.card);
  lv_obj_set_size(value_container, 198, 80);
  lv_obj_clear_flag(value_container, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_bg_opa(value_container, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(value_container, 0, 0);
  lv_obj_align(value_container, LV_ALIGN_CENTER, 0, 0);

  // Valore grande
  card.value_large = lv_label_create(value_container);
  if (strcmp(type, "temp") == 0) {
    lv_label_set_text(card.value_large, "24.5");
  } else {
    lv_label_set_text(card.value_large, "60");
  }
  lv_obj_set_style_text_color(card.value_large, COLOR_GRAY_800, 0);
  lv_obj_set_style_text_font(card.value_large, &lv_font_montserrat_48, 0);
  lv_obj_set_style_text_weight(card.value_large, LV_FONT_WEIGHT_600, 0);
  lv_obj_align(card.value_large, LV_ALIGN_CENTER, 0, 0);

  // Unità
  card.unit = lv_label_create(value_container);
  if (strcmp(type, "temp") == 0) {
    lv_label_set_text(card.unit, "°C");
  } else {
    lv_label_set_text(card.unit, "%");
  }
  lv_obj_set_style_text_color(card.unit, COLOR_GRAY_500, 0);
  lv_obj_set_style_text_font(card.unit, &lv_font_montserrat_18, 0);
  lv_obj_set_style_text_weight(card.unit, LV_FONT_WEIGHT_400, 0);
  lv_obj_align_to(card.unit, card.value_large, LV_ALIGN_OUT_RIGHT_MID, 2, 0);

  // Sezione setpoint
  lv_obj_t *setpoint_section = lv_obj_create(card.card);
  lv_obj_set_size(setpoint_section, 198, 42);
  lv_obj_clear_flag(setpoint_section, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_bg_opa(setpoint_section, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(setpoint_section, 0, 0);
  lv_obj_align(setpoint_section, LV_ALIGN_BOTTOM_MID, 0, -35);

  // Label setpoint
  lv_obj_t *setpoint_label = lv_label_create(setpoint_section);
  lv_label_set_text(setpoint_label, "SETPOINT");
  lv_obj_set_style_text_color(setpoint_label, COLOR_GRAY_500, 0);
  lv_obj_set_style_text_font(setpoint_label, &lv_font_montserrat_9, 0);
  lv_obj_set_style_text_opa(setpoint_label, LV_OPA_80, 0);
  lv_obj_align(setpoint_label, LV_ALIGN_TOP_MID, 0, 0);

  // Controllo setpoint (contenitore)
  lv_obj_t *setpoint_control = lv_obj_create(setpoint_section);
  lv_obj_set_size(setpoint_control, 198, 32);
  lv_obj_set_style_radius(setpoint_control, 8, 0);
  lv_obj_set_style_bg_color(setpoint_control, lv_color_make(0xFF, 0xFF, 0xFF),
                            0);
  lv_obj_set_style_bg_opa(setpoint_control, LV_OPA_50, 0);
  lv_obj_set_style_border_width(setpoint_control, 1, 0);
  lv_obj_set_style_border_color(setpoint_control,
                                lv_color_make(0xFF, 0xFF, 0xFF), 0);
  lv_obj_set_style_border_opa(setpoint_control, LV_OPA_60, 0);
  lv_obj_align(setpoint_control, LV_ALIGN_BOTTOM_MID, 0, 0);
  lv_obj_set_flex_flow(setpoint_control, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(setpoint_control, LV_FLEX_ALIGN_SPACE_BETWEEN,
                        LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_all(setpoint_control, 5, 0);

  // Pulsante meno
  card.btn_minus = lv_btn_create(setpoint_control);
  lv_obj_set_size(card.btn_minus, 24, 24);
  lv_obj_set_style_radius(card.btn_minus, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(card.btn_minus, COLOR_WHITE, 0);
  lv_obj_set_style_bg_opa(card.btn_minus, LV_OPA_COVER, 0);
  lv_obj_set_style_shadow_width(card.btn_minus, 2, 0);
  lv_obj_set_style_shadow_color(card.btn_minus, lv_color_make(0, 0, 0), 0);
  lv_obj_set_style_shadow_opa(card.btn_minus, LV_OPA_5, 0);

  lv_obj_t *minus_label = lv_label_create(card.btn_minus);
  lv_label_set_text(minus_label, "-");
  lv_obj_set_style_text_color(minus_label, COLOR_GRAY_500, 0);
  lv_obj_set_style_text_font(minus_label, &lv_font_montserrat_16, 0);
  lv_obj_center(minus_label);

  // Valore setpoint
  card.setpoint_value = lv_label_create(setpoint_control);
  if (strcmp(type, "temp") == 0) {
    lv_label_set_text(card.setpoint_value, "25.0°");
  } else {
    lv_label_set_text(card.setpoint_value, "65%");
  }
  lv_obj_set_style_text_color(card.setpoint_value, COLOR_SAND_DARK, 0);
  lv_obj_set_style_text_font(card.setpoint_value, &lv_font_montserrat_15, 0);
  lv_obj_set_style_text_weight(card.setpoint_value, LV_FONT_WEIGHT_600, 0);
  lv_obj_set_style_min_width(card.setpoint_value, 48, 0);

  // Pulsante più
  card.btn_plus = lv_btn_create(setpoint_control);
  lv_obj_set_size(card.btn_plus, 24, 24);
  lv_obj_set_style_radius(card.btn_plus, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(card.btn_plus, COLOR_WHITE, 0);
  lv_obj_set_style_bg_opa(card.btn_plus, LV_OPA_COVER, 0);
  lv_obj_set_style_shadow_width(card.btn_plus, 2, 0);
  lv_obj_set_style_shadow_color(card.btn_plus, lv_color_make(0, 0, 0), 0);
  lv_obj_set_style_shadow_opa(card.btn_plus, LV_OPA_5, 0);

  lv_obj_t *plus_label = lv_label_create(card.btn_plus);
  lv_label_set_text(plus_label, "+");
  lv_obj_set_style_text_color(plus_label, COLOR_GRAY_500, 0);
  lv_obj_set_style_text_font(plus_label, &lv_font_montserrat_16, 0);
  lv_obj_center(plus_label);

  // Indicatore modalità
  card.mode_indicator = lv_obj_create(card.card);
  lv_obj_set_size(card.mode_indicator, 198, 26);
  lv_obj_set_style_radius(card.mode_indicator, 12, 0);
  lv_obj_set_style_bg_color(card.mode_indicator,
                            lv_color_make(0xFF, 0xFF, 0xFF), 0);
  lv_obj_set_style_bg_opa(card.mode_indicator, LV_OPA_30, 0);
  lv_obj_set_style_border_width(card.mode_indicator, 0, 0);
  lv_obj_align(card.mode_indicator, LV_ALIGN_BOTTOM_MID, 0, -5);
  lv_obj_set_flex_flow(card.mode_indicator, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(card.mode_indicator, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_hor(card.mode_indicator, 12, 0);
  lv_obj_set_style_pad_ver(card.mode_indicator, 4, 0);
  lv_obj_set_style_gap(card.mode_indicator, 6, 0);

  // Icona modalità
  card.mode_icon = lv_label_create(card.mode_indicator);
  if (strcmp(type, "temp") == 0) {
    lv_label_set_text(card.mode_icon, "🔥");
  } else {
    lv_label_set_text(card.mode_icon, "💧");
  }
  lv_obj_set_style_text_font(card.mode_icon, &lv_font_montserrat_12, 0);

  // Testo modalità
  card.mode_text = lv_label_create(card.mode_indicator);
  if (strcmp(type, "temp") == 0) {
    lv_label_set_text(card.mode_text, "HEAT");
  } else {
    lv_label_set_text(card.mode_text, "HUMID");
  }
  lv_obj_set_style_text_color(card.mode_text, COLOR_GRAY_500, 0);
  lv_obj_set_style_text_font(card.mode_text, &lv_font_montserrat_11, 0);
  lv_obj_set_style_text_weight(card.mode_text, LV_FONT_WEIGHT_600, 0);

  return card;
}

// -------------------------------
// Creazione footer
lv_obj_t *create_footer(lv_obj_t *parent) {
  lv_obj_t *footer = lv_obj_create(parent);
  lv_obj_set_size(footer, 456, 24);
  lv_obj_clear_flag(footer, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_bg_opa(footer, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(footer, 0, 0);
  lv_obj_set_flex_flow(footer, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(footer, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_all(footer, 0, 0);
  lv_obj_set_style_gap(footer, 15, 0);
  lv_obj_align(footer, LV_ALIGN_BOTTOM_MID, 0, 0);

  // Pulsante Logs
  lv_obj_t *btn_logs = lv_btn_create(footer);
  lv_obj_set_size(btn_logs, 80, 22);
  lv_obj_set_style_radius(btn_logs, 20, 0);
  lv_obj_set_style_bg_color(btn_logs, lv_color_make(0xFF, 0xFF, 0xFF), 0);
  lv_obj_set_style_bg_opa(btn_logs, LV_OPA_50, 0);
  lv_obj_set_style_border_width(btn_logs, 1, 0);
  lv_obj_set_style_border_color(btn_logs, lv_color_make(0xFF, 0xFF, 0xFF), 0);
  lv_obj_set_style_border_opa(btn_logs, LV_OPA_60, 0);
  lv_obj_set_flex_flow(btn_logs, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(btn_logs, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_hor(btn_logs, 10, 0);
  lv_obj_set_style_pad_ver(btn_logs, 0, 0);
  lv_obj_set_style_gap(btn_logs, 6, 0);

  lv_obj_t *logs_icon = lv_label_create(btn_logs);
  lv_label_set_text(logs_icon, LV_SYMBOL_LIST);
  lv_obj_set_style_text_color(logs_icon, COLOR_GRAY_500, 0);
  lv_obj_set_style_text_font(logs_icon, &lv_font_montserrat_12, 0);

  lv_obj_t *logs_label = lv_label_create(btn_logs);
  lv_label_set_text(logs_label, "LOGS");
  lv_obj_set_style_text_color(logs_label, COLOR_GRAY_500, 0);
  lv_obj_set_style_text_font(logs_label, &lv_font_montserrat_10, 0);
  lv_obj_set_style_text_weight(logs_label, LV_FONT_WEIGHT_700, 0);
  lv_obj_set_style_text_letter_space(logs_label, 1, 0);

  // Pulsante Standby
  lv_obj_t *btn_standby = lv_btn_create(footer);
  lv_obj_set_size(btn_standby, 80, 22);
  lv_obj_set_style_radius(btn_standby, 20, 0);
  lv_obj_set_style_bg_color(btn_standby, COLOR_ERROR, 0);
  lv_obj_set_style_bg_opa(btn_standby, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(btn_standby, 0, 0);
  lv_obj_set_style_shadow_width(btn_standby, 2, 0);
  lv_obj_set_style_shadow_color(btn_standby, COLOR_ERROR, 0);
  lv_obj_set_style_shadow_opa(btn_standby, LV_OPA_20, 0);
  lv_obj_set_flex_flow(btn_standby, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(btn_standby, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_hor(btn_standby, 10, 0);
  lv_obj_set_style_pad_ver(btn_standby, 0, 0);
  lv_obj_set_style_gap(btn_standby, 6, 0);

  lv_obj_t *standby_icon = lv_label_create(btn_standby);
  lv_label_set_text(standby_icon, LV_SYMBOL_POWER);
  lv_obj_set_style_text_color(standby_icon, COLOR_WHITE, 0);
  lv_obj_set_style_text_font(standby_icon, &lv_font_montserrat_12, 0);

  lv_obj_t *standby_label = lv_label_create(btn_standby);
  lv_label_set_text(standby_label, "OFF");
  lv_obj_set_style_text_color(standby_label, COLOR_WHITE, 0);
  lv_obj_set_style_text_font(standby_label, &lv_font_montserrat_10, 0);
  lv_obj_set_style_text_weight(standby_label, LV_FONT_WEIGHT_700, 0);
  lv_obj_set_style_text_letter_space(standby_label, 1, 0);

  return footer;
}

// -------------------------------
// Creazione view logs
lv_obj_t *create_logs_view(lv_obj_t *parent) {
  lv_obj_t *view = lv_obj_create(parent);
  lv_obj_set_size(view, 480, 320);
  lv_obj_clear_flag(view, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_bg_opa(view, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(view, 0, 0);
  lv_obj_set_style_pad_all(view, 5, 0);
  lv_obj_set_style_pad_top(view, 12, 0);

  // Header logs
  lv_obj_t *logs_header = lv_obj_create(view);
  lv_obj_set_size(logs_header, 456, 32);
  lv_obj_clear_flag(logs_header, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_bg_opa(logs_header, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(logs_header, 0, 0);
  lv_obj_set_style_border_side(logs_header, LV_BORDER_SIDE_BOTTOM, 0);
  lv_obj_set_style_border_color(logs_header, lv_color_make(0, 0, 0), 0);
  lv_obj_set_style_border_opa(logs_header, LV_OPA_5, 0);
  lv_obj_set_style_border_width(logs_header, 1, 0);
  lv_obj_align(logs_header, LV_ALIGN_TOP_MID, 0, 0);

  // Pulsante Back
  lv_obj_t *btn_back = lv_btn_create(logs_header);
  lv_obj_set_size(btn_back, 70, 25);
  lv_obj_set_style_radius(btn_back, 8, 0);
  lv_obj_set_style_bg_color(btn_back, lv_color_make(0xFF, 0xFF, 0xFF), 0);
  lv_obj_set_style_bg_opa(btn_back, LV_OPA_50, 0);
  lv_obj_set_style_border_width(btn_back, 1, 0);
  lv_obj_set_style_border_color(btn_back, lv_color_make(0xFF, 0xFF, 0xFF), 0);
  lv_obj_set_style_border_opa(btn_back, LV_OPA_60, 0);
  lv_obj_set_flex_flow(btn_back, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(btn_back, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_hor(btn_back, 8, 0);
  lv_obj_set_style_gap(btn_back, 4, 0);
  lv_obj_align(btn_back, LV_ALIGN_LEFT_MID, 0, 0);

  lv_obj_t *back_icon = lv_label_create(btn_back);
  lv_label_set_text(back_icon, LV_SYMBOL_LEFT);
  lv_obj_set_style_text_color(back_icon, COLOR_GRAY_500, 0);
  lv_obj_set_style_text_font(back_icon, &lv_font_montserrat_12, 0);

  lv_obj_t *back_label = lv_label_create(btn_back);
  lv_label_set_text(back_label, "BACK");
  lv_obj_set_style_text_color(back_label, COLOR_GRAY_500, 0);
  lv_obj_set_style_text_font(back_label, &lv_font_montserrat_11, 0);
  lv_obj_set_style_text_weight(back_label, LV_FONT_WEIGHT_600, 0);

  // Titolo logs
  lv_obj_t *logs_title = lv_label_create(logs_header);
  lv_label_set_text(logs_title, "SYSTEM LOGS");
  lv_obj_set_style_text_color(logs_title, COLOR_GRAY_500, 0);
  lv_obj_set_style_text_font(logs_title, &lv_font_montserrat_12, 0);
  lv_obj_align(logs_title, LV_ALIGN_CENTER, 0, 0);

  // Lista logs
  lv_obj_t *logs_list = lv_obj_create(view);
  lv_obj_set_size(logs_list, 456, 260);
  lv_obj_set_style_radius(logs_list, 12, 0);
  lv_obj_set_style_bg_color(logs_list, lv_color_make(0xFF, 0xFF, 0xFF), 0);
  lv_obj_set_style_bg_opa(logs_list, LV_OPA_40, 0);
  lv_obj_set_style_border_width(logs_list, 1, 0);
  lv_obj_set_style_border_color(logs_list, lv_color_make(0xFF, 0xFF, 0xFF), 0);
  lv_obj_set_style_border_opa(logs_list, LV_OPA_50, 0);
  lv_obj_align(logs_list, LV_ALIGN_TOP_MID, 0, 40);
  lv_obj_set_flex_flow(logs_list, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_all(logs_list, 8, 0);

  // Logs di esempio
  const char *log_messages[] = {
      "12:30 System initialized",         "12:31 Temperature sensor online",
      "12:32 Humidity sensor calibrated", "12:35 WiFi connected",
      "12:40 Heating mode activated",     "12:45 Setpoint adjusted",
      "12:50 System in standby"};

  for (int i = 0; i < 7; i++) {
    lv_obj_t *log_item = lv_obj_create(logs_list);
    lv_obj_set_size(log_item, 440, 30);
    lv_obj_clear_flag(log_item, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_opa(log_item, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(log_item, 0, 0);
    lv_obj_set_style_border_side(log_item, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_set_style_border_color(log_item, lv_color_make(0, 0, 0), 0);
    lv_obj_set_style_border_opa(log_item, LV_OPA_5, 0);
    lv_obj_set_style_border_width(log_item, 1, 0);
    lv_obj_set_flex_flow(log_item, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(log_item, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_all(log_item, 0, 0);
    lv_obj_set_style_gap(log_item, 8, 0);

    lv_obj_t *log_time = lv_label_create(log_item);
    lv_label_set_text(log_time, "12:30");
    lv_obj_set_style_text_color(log_time, COLOR_GRAY_400, 0);
    lv_obj_set_style_text_font(log_time, &lv_font_montserrat_11, 0);
    lv_obj_set_style_min_width(log_time, 45, 0);

    lv_obj_t *log_msg = lv_label_create(log_item);
    lv_label_set_text(log_msg, log_messages[i]);
    lv_obj_set_style_text_color(log_msg, COLOR_GRAY_800, 0);
    lv_obj_set_style_text_font(log_msg, &lv_font_montserrat_11, 0);
  }

  return view;
}

// -------------------------------
// Variabili globali per le card
ControlCard temp_card;
ControlCard hum_card;
lv_obj_t *standby_btn;
lv_obj_t *standby_label;
lv_obj_t *wifi_icon;

// -------------------------------
// Aggiornamento display (replica della logica JavaScript)
void update_display() {
  // Sistema globale
  if (state.systemOn) {
    lv_obj_set_style_bg_color(standby_btn, COLOR_SUCCESS, 0);
    lv_label_set_text(standby_label, "ON");
    lv_obj_set_style_shadow_color(standby_btn, COLOR_SUCCESS, 0);
  } else {
    lv_obj_set_style_bg_color(standby_btn, COLOR_ERROR, 0);
    lv_label_set_text(standby_label, "OFF");
    lv_obj_set_style_shadow_color(standby_btn, COLOR_ERROR, 0);
  }

  // WiFi
  if (state.wifiConnected) {
    lv_obj_set_style_text_color(wifi_icon, COLOR_SUCCESS, 0);
  } else {
    lv_obj_set_style_text_color(wifi_icon, COLOR_ERROR, 0);
  }

  // Funzione helper per aggiornare una card
  auto update_card = [](ControlCard &card, const SystemState::Temperature &data,
                        bool isTemp) {
    // Stato della card
    if (!data.enabled || !state.systemOn) {
      lv_obj_set_style_bg_opa(card.card, LV_OPA_60, 0);
      lv_obj_set_style_bg_opa(card.mode_indicator, LV_OPA_30, 0);
      lv_obj_set_style_bg_color(card.mode_indicator,
                                lv_color_make(0xFF, 0xFF, 0xFF), 0);
      lv_obj_set_style_border_width(card.mode_indicator, 1, 0);
      lv_obj_set_style_border_color(card.mode_indicator, lv_color_make(0, 0, 0),
                                    0);
      lv_obj_set_style_border_opa(card.mode_indicator, LV_OPA_10, 0);
      lv_obj_set_style_border_side(card.mode_indicator, LV_BORDER_SIDE_FULL, 0);
      lv_obj_set_style_border_width(card.mode_indicator, 1, 0);

      if (!state.systemOn) {
        lv_label_set_text(card.mode_text, "SYSTEM OFF");
      } else {
        lv_label_set_text(card.mode_text, "STAND-BY");
      }
      lv_obj_set_style_text_color(card.mode_text, COLOR_GRAY_400, 0);
      lv_obj_set_hidden(card.mode_icon, true);
    } else {
      lv_obj_set_style_bg_opa(card.card, LV_OPA_COVER, 0);
      lv_obj_set_hidden(card.mode_icon, false);

      // Controlla se attivo
      bool isActive = false;
      if (isTemp) {
        isActive = data.current < data.setpoint - 0.3;
        lv_label_set_text(card.mode_text, isActive ? "HEATING" : "STAND-BY");
      } else {
        isActive = data.current < data.setpoint - 2;
        lv_label_set_text(card.mode_text, isActive ? "HUMIDIFY" : "STAND-BY");
      }

      if (isActive) {
        lv_obj_set_style_bg_color(card.mode_indicator, COLOR_WHITE, 0);
        lv_obj_set_style_bg_opa(card.mode_indicator, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(card.mode_indicator, 1, 0);
        lv_obj_set_style_border_color(card.mode_indicator,
                                      lv_color_make(0, 0, 0), 0);
        lv_obj_set_style_border_opa(card.mode_indicator, LV_OPA_5, 0);
        lv_obj_set_style_shadow_width(card.mode_indicator, 4, 0);
        lv_obj_set_style_shadow_color(card.mode_indicator,
                                      lv_color_make(0, 0, 0), 0);
        lv_obj_set_style_shadow_opa(card.mode_indicator, LV_OPA_8, 0);

        if (isTemp) {
          lv_obj_set_style_text_color(card.mode_text, COLOR_ROSE, 0);
        } else {
          lv_obj_set_style_text_color(card.mode_text, COLOR_SAND, 0);
        }
      } else {
        lv_obj_set_style_bg_opa(card.mode_indicator, LV_OPA_30, 0);
        lv_obj_set_style_bg_color(card.mode_indicator,
                                  lv_color_make(0xFF, 0xFF, 0xFF), 0);
        lv_obj_set_style_border_width(card.mode_indicator, 1, 0);
        lv_obj_set_style_border_color(card.mode_indicator,
                                      lv_color_make(0, 0, 0), 0);
        lv_obj_set_style_border_opa(card.mode_indicator, LV_OPA_10, 0);
        lv_obj_set_style_border_side(card.mode_indicator, LV_BORDER_SIDE_FULL,
                                     0);
        lv_obj_set_style_border_width(card.mode_indicator, 1, 0);
        lv_obj_set_style_text_color(card.mode_text, COLOR_GRAY_500, 0);
      }
    }

    // Valori
    if (isTemp) {
      lv_label_set_text_fmt(card.value_large, "%.1f", data.current);
      lv_label_set_text_fmt(card.setpoint_value, "%.1f°", data.setpoint);
    } else {
      lv_label_set_text_fmt(card.value_large, "%.0f", data.current);
      lv_label_set_text_fmt(card.setpoint_value, "%.0f%%", data.setpoint);
    }
  };

  // Aggiorna entrambe le card
  update_card(temp_card, state.temperature, true);
  update_card(hum_card, state.humidity, false);
}

// -------------------------------
// Callbacks
static void toggle_global_standby_cb(lv_event_t *e) {
  state.systemOn = !state.systemOn;

  // Safety: Reset sensors to OFF when system goes to Standby
  if (!state.systemOn) {
    state.temperature.enabled = false;
    state.humidity.enabled = false;
  }

  update_display();
}

static void toggle_card_cb(lv_event_t *e) {
  if (!state.systemOn)
    return;

  const char *type = (const char *)lv_event_get_user_data(e);
  if (strcmp(type, "temp") == 0) {
    state.temperature.enabled = !state.temperature.enabled;
  } else {
    state.humidity.enabled = !state.humidity.enabled;
  }

  update_display();
}

static void adjust_setpoint_cb(lv_event_t *e) {
  if (!state.systemOn)
    return;

  const char *data = (const char *)lv_event_get_user_data(e);
  char type = data[0];
  float delta = atof(data + 1);

  if (type == 't') {
    if (!state.temperature.enabled)
      return;
    state.temperature.setpoint += delta;
  } else {
    if (!state.humidity.enabled)
      return;
    state.humidity.setpoint += delta;
  }

  update_display();
}

// -------------------------------
// Setup UI completa
void setup_ui() {
  scr = lv_scr_act();
  lv_obj_clean(scr);

  // Sfondo principale
  static lv_grad_dsc_t bg_grad;
  bg_grad.dir = LV_GRAD_DIR_VER;
  bg_grad.stops_count = 2;
  bg_grad.stops[0].color = COLOR_ROSE_LIGHT;
  bg_grad.stops[0].opa = LV_OPA_COVER;
  bg_grad.stops[0].frac = 0;
  bg_grad.stops[1].color = COLOR_CREAM;
  bg_grad.stops[1].opa = LV_OPA_COVER;
  bg_grad.stops[1].frac = 255;

  lv_obj_set_style_bg_grad(scr, &bg_grad, 0);
  lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
  lv_obj_set_size(scr, 480, 320);

  // Dashboard View
  view_dashboard = lv_obj_create(scr);
  lv_obj_set_size(view_dashboard, 480, 320);
  lv_obj_set_style_bg_opa(view_dashboard, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(view_dashboard, 0, 0);
  lv_obj_set_style_pad_all(view_dashboard, 5, 0);
  lv_obj_set_style_pad_top(view_dashboard, 12, 0);

  // Header
  create_header(view_dashboard);

  // Main content (grid 2 colonne)
  lv_obj_t *main_content = lv_obj_create(view_dashboard);
  lv_obj_set_size(main_content, 456, 230);
  lv_obj_clear_flag(main_content, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_bg_opa(main_content, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(main_content, 0, 0);
  lv_obj_set_flex_flow(main_content, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(main_content, LV_FLEX_ALIGN_SPACE_BETWEEN,
                        LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_all(main_content, 0, 0);
  lv_obj_align(main_content, LV_ALIGN_TOP_MID, 0, 30);

  // Creazione card temperatura
  temp_card = create_control_card(main_content, "temp", "Temperature");

  // Creazione card umidità
  hum_card = create_control_card(main_content, "hum", "Humidity");

  // Footer
  lv_obj_t *footer = lv_obj_create(view_dashboard);
  lv_obj_set_size(footer, 456, 24);
  lv_obj_clear_flag(footer, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_bg_opa(footer, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(footer, 0, 0);
  lv_obj_set_flex_flow(footer, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(footer, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_all(footer, 0, 0);
  lv_obj_set_style_gap(footer, 15, 0);
  lv_obj_align(footer, LV_ALIGN_BOTTOM_MID, 0, -5);

  // Pulsante Logs
  lv_obj_t *btn_logs = lv_btn_create(footer);
  lv_obj_set_size(btn_logs, 80, 22);
  lv_obj_set_style_radius(btn_logs, 20, 0);
  lv_obj_set_style_bg_color(btn_logs, lv_color_make(0xFF, 0xFF, 0xFF), 0);
  lv_obj_set_style_bg_opa(btn_logs, LV_OPA_50, 0);
  lv_obj_set_style_border_width(btn_logs, 1, 0);
  lv_obj_set_style_border_color(btn_logs, lv_color_make(0xFF, 0xFF, 0xFF), 0);
  lv_obj_set_style_border_opa(btn_logs, LV_OPA_60, 0);

  lv_obj_t *logs_container = lv_obj_create(btn_logs);
  lv_obj_set_size(logs_container, 80, 22);
  lv_obj_clear_flag(logs_container, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_bg_opa(logs_container, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(logs_container, 0, 0);
  lv_obj_set_flex_flow(logs_container, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(logs_container, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_all(logs_container, 0, 0);
  lv_obj_set_style_gap(logs_container, 6, 0);
  lv_obj_center(logs_container);

  lv_obj_t *logs_icon = lv_label_create(logs_container);
  lv_label_set_text(logs_icon, LV_SYMBOL_LIST);
  lv_obj_set_style_text_color(logs_icon, COLOR_GRAY_500, 0);
  lv_obj_set_style_text_font(logs_icon, &lv_font_montserrat_12, 0);

  lv_obj_t *logs_label = lv_label_create(logs_container);
  lv_label_set_text(logs_label, "LOGS");
  lv_obj_set_style_text_color(logs_label, COLOR_GRAY_500, 0);
  lv_obj_set_style_text_font(logs_label, &lv_font_montserrat_10, 0);
  lv_obj_set_style_text_weight(logs_label, LV_FONT_WEIGHT_700, 0);

  // Pulsante Standby (riferimento globale)
  standby_btn = lv_btn_create(footer);
  lv_obj_set_size(standby_btn, 80, 22);
  lv_obj_set_style_radius(standby_btn, 20, 0);
  lv_obj_set_style_bg_color(standby_btn, COLOR_ERROR, 0);
  lv_obj_set_style_bg_opa(standby_btn, LV_OPA_COVER, 0);
  lv_obj_set_style_shadow_width(standby_btn, 2, 0);
  lv_obj_set_style_shadow_color(standby_btn, COLOR_ERROR, 0);
  lv_obj_set_style_shadow_opa(standby_btn, LV_OPA_20, 0);

  lv_obj_t *standby_container = lv_obj_create(standby_btn);
  lv_obj_set_size(standby_container, 80, 22);
  lv_obj_clear_flag(standby_container, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_bg_opa(standby_container, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(standby_container, 0, 0);
  lv_obj_set_flex_flow(standby_container, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(standby_container, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_all(standby_container, 0, 0);
  lv_obj_set_style_gap(standby_container, 6, 0);
  lv_obj_center(standby_container);

  lv_obj_t *standby_icon = lv_label_create(standby_container);
  lv_label_set_text(standby_icon, LV_SYMBOL_POWER);
  lv_obj_set_style_text_color(standby_icon, COLOR_WHITE, 0);
  lv_obj_set_style_text_font(standby_icon, &lv_font_montserrat_12, 0);

  standby_label = lv_label_create(standby_container);
  lv_label_set_text(standby_label, "OFF");
  lv_obj_set_style_text_color(standby_label, COLOR_WHITE, 0);
  lv_obj_set_style_text_font(standby_label, &lv_font_montserrat_10, 0);
  lv_obj_set_style_text_weight(standby_label, LV_FONT_WEIGHT_700, 0);

  // Aggiungi event listeners
  lv_obj_add_event_cb(temp_card.power_btn, toggle_card_cb, LV_EVENT_CLICKED,
                      (void *)"temp");
  lv_obj_add_event_cb(hum_card.power_btn, toggle_card_cb, LV_EVENT_CLICKED,
                      (void *)"hum");
  lv_obj_add_event_cb(standby_btn, toggle_global_standby_cb, LV_EVENT_CLICKED,
                      NULL);
  lv_obj_add_event_cb(temp_card.btn_minus, adjust_setpoint_cb, LV_EVENT_CLICKED,
                      (void *)"t-0.5");
  lv_obj_add_event_cb(temp_card.btn_plus, adjust_setpoint_cb, LV_EVENT_CLICKED,
                      (void *)"t0.5");
  lv_obj_add_event_cb(hum_card.btn_minus, adjust_setpoint_cb, LV_EVENT_CLICKED,
                      (void *)"h-5");
  lv_obj_add_event_cb(hum_card.btn_plus, adjust_setpoint_cb, LV_EVENT_CLICKED,
                      (void *)"h5");

  // Logs View (nascosta inizialmente)
  view_logs = create_logs_view(scr);
  lv_obj_add_flag(view_logs, LV_OBJ_FLAG_HIDDEN);

  // WiFi icon reference
  wifi_icon = lv_obj_get_child(lv_obj_get_child(view_dashboard, 1),
                               0); // Prima icona nella status bar
}

// -------------------------------
// Setup
void setup() {
  Serial.begin(115200);
  tft.init();
  tft.setRotation(1);

  lv_init();
  tft_lvgl.begin();

  setup_ui();
  update_display();
}

// -------------------------------
// Loop principale
void loop() {
  lv_timer_handler();
  delay(10);
}