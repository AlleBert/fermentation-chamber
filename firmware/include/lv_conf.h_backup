#include <lvgl.h>

#if LV_USE_TFT_ESPI
#include <TFT_eSPI.h>
#endif

#include <stdint.h>

/* Use Arm-2D to accelerate the sw render */
#define LV_USE_DRAW_ARM2D_SYNC 0

/* Enable native helium assembly to be compiled */
#define LV_USE_NATIVE_HELIUM_ASM 0

/*====================
 * COLOR SETTINGS
 *====================*/
#define LV_COLOR_DEPTH 16
#define LV_COLOR_16_SWAP 0
#define LV_COLOR_SCREEN_TRANSP 0

/*====================
 * MEMORY SETTINGS
 *====================*/
#define LV_MEM_CUSTOM 0
#define LV_MEM_SIZE (64U * 1024U)
#define LV_MEM_ADR 0
#define LV_MEM_ALIGN 8
#define LV_MEM_BUF_ALIGN 32
#define LV_MEMCPY_MEMSET_STD 0

/*====================
 * HAL SETTINGS
 *====================*/
#define LV_DISP_DEF_REFR_PERIOD 30
#define LV_INDEV_DEF_READ_PERIOD 30
#define LV_TICK_CUSTOM 0
#define LV_DPI_DEF 130

/*====================
 * DRAW ENGINE (SW SAFE)
 *====================*/
#define LV_USE_DRAW_SW 1
#define LV_USE_DRAW_SW_ASM 0
#define LV_USE_DRAW_ARM2D 0
#define LV_USE_NATIVE_HELIUM_ASM 0

/*====================
 * FEATURE CONFIGURATION
 *====================*/
#define LV_DRAW_COMPLEX 1

/*====================
 * THEMES
 *====================*/
#define LV_USE_THEME_DEFAULT 1
#if LV_USE_THEME_DEFAULT
#define LV_THEME_DEFAULT_DARK 0
#define LV_THEME_DEFAULT_GROW 1
#define LV_THEME_DEFAULT_TRANSITION_TIME 80
#endif
#define LV_USE_THEME_BASIC 0
#define LV_USE_THEME_MONO 0

/*====================
 * FONTS
 *====================*/
#define LV_FONT_MONTSERRAT_8 1
#define LV_FONT_MONTSERRAT_10 1
#define LV_FONT_MONTSERRAT_12 1
#define LV_FONT_MONTSERRAT_14 1
#define LV_FONT_MONTSERRAT_16 1
#define LV_FONT_MONTSERRAT_18 1
#define LV_FONT_MONTSERRAT_48 1

#define LV_FONT_DEFAULT &lv_font_montserrat_14
#define LV_FONT_FMT_TXT_LARGE 0
#define LV_USE_FONT_COMPRESSED 0
#define LV_USE_FONT_SUBPX 0

/*====================
 * TEXT SETTINGS
 *====================*/
#define LV_TXT_ENC LV_TXT_ENC_UTF8
#define LV_USE_BIDI 0
#define LV_USE_ARABIC_PERSIAN_CHARS 0

/*====================
 * CORE WIDGETS
 *====================*/
#define LV_USE_LABEL 1
#define LV_USE_BTN 1
#define LV_USE_BAR 1
#define LV_USE_SLIDER 1
#define LV_USE_SWITCH 1
#define LV_USE_CHECKBOX 1
#define LV_USE_DROPDOWN 1
#define LV_USE_IMAGE 1
#define LV_USE_TEXTAREA 1
#define LV_USE_TABLE 1

/*====================
 * EXTRA WIDGETS
 *====================*/
#define LV_USE_LIST 1
#define LV_USE_MSGBOX 1
#define LV_USE_TABVIEW 1

/* Widgets not used */
#define LV_USE_ARC 0
#define LV_USE_BTNMATRIX 0
#define LV_USE_CANVAS 0
#define LV_USE_LINE 0
#define LV_USE_ROLLER 0
#define LV_USE_MENU 0
#define LV_USE_METER 0
#define LV_USE_CHART 0
#define LV_USE_KEYBOARD 0
#define LV_USE_TILEVIEW 0
#define LV_USE_WIN 0
#define LV_USE_SPINNER 0

/*====================
 * LAYOUTS
 *====================*/
#define LV_USE_FLEX 1
#define LV_USE_GRID 1

/*====================
 * LOGGING
 *====================*/
#define LV_USE_LOG 0

/*====================
 * ASSERTS
 *====================*/
#define LV_USE_ASSERT_NULL 1
#define LV_USE_ASSERT_MALLOC 1

/*====================
 * USER DATA
 *====================*/
#define LV_USE_USER_DATA 1

/*====================
 * INTERNAL
 *====================*/
#ifndef LV_CONF_SKIP
#define LV_CONF_SKIP 1
#endif

#endif /*LV_CONF_H*/
