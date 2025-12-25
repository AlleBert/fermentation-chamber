/**
 * @file lv_conf.h
 * Configuration file for LVGL v9.0.0+
 */

#ifndef LV_CONF_H
#define LV_CONF_H

#include <stdint.h>

/*====================
   COLOR SETTINGS
 *====================*/

/*Color depth: 1 (1 byte per pixel), 8 (RGB332), 16 (RGB565), 32 (ARGB8888)*/
#define LV_COLOR_DEPTH 16

/*Swap the 2 bytes of RGB565 color. Useful if the display has an 8-bit interface
 * (e.g. SPI)*/
#define LV_COLOR_16_SWAP 0

/*Enable features to draw on transparent background.
 *It's required if opa, and transform_* style properties are used.
 *Can be also used if the UI is above another layer, e.g. an OSD menu or video
 * player.*/
#define LV_COLOR_SCREEN_TRANSP 0

/*Images pixels with this color will not be drawn (with chroma keying)*/
#define LV_COLOR_CHROMA_KEY lv_color_hex(0x00ff00)

/*=========================
   MEMORY SETTINGS
 *=========================*/

/*1: use custom malloc/free, 0: use the built-in `lv_mem_alloc()` and
 * `lv_mem_free()`*/
#define LV_MEM_CUSTOM 0

/*Size of the memory available for `lv_mem_alloc()` in bytes (>= 2kB)*/
#define LV_MEM_SIZE (64U * 1024U) /*[bytes]*/

/*Set an address for the memory pool instead of allocating it as a normal array.
 * Can be in external SRAM too.*/
#define LV_MEM_ADR 0 /*0: unused*/

/*Default alignment for memory allocations*/
#define LV_MEM_ALIGN 8

/*Use 32 bytes alignment for contiguous memory chunks*/
#define LV_MEM_BUF_ALIGN 32

/*Use the standard `memcpy` and `memset` instead of LVGL's own functions. (Might
 * or might not be faster).*/
#define LV_MEMCPY_MEMSET_STD 0

/*====================
   HAL SETTINGS
 *====================*/

/*Default display refresh period. LVG will redraw just a created area with this
 * period time*/
#define LV_DISP_DEF_REFR_PERIOD 30 /*[ms]*/

/*Input device read period in milliseconds*/
#define LV_INDEV_DEF_READ_PERIOD 30 /*[ms]*/

/*Use a custom tick source that tells the elapsed time in milliseconds.
 *It removes the need to manually update the tick with `lv_tick_inc()`)*/
#define LV_TICK_CUSTOM 0
#if LV_TICK_CUSTOM
#define LV_TICK_CUSTOM_INCLUDE                                                 \
  "Arduino.h" /*Header for the system time function*/
#define LV_TICK_CUSTOM_SYS_TIME_EXPR                                           \
  (millis()) /*Expression evaluating to current system time in ms*/
#define LV_TICK_CUSTOM_SYS_TIME_EXPR_INCLUDE <Arduino.h>
#endif /*LV_TICK_CUSTOM*/

/*Default Dot Per Inch. Used to initialize default sizes such as widgets sized,
 * style paddings. (Not so important, you can adjust it to modify default sizes
 * and spaces)*/
#define LV_DPI_DEF 130 /*[px/inch]*/

/*========================
 * DRAW CONFIGURATION
 *========================*/

/*Default image cache size. Image caching keeps the images opened.
 *If only the built-in image formats are used there is no real advantage of
 * caching. (I.e. if no new image decoder is added) With complex image decoders
 * (e.g. PNG or JPG) caching can save the continuous open/decode of images.
 *However the opened images might consume additional RAM.
 *0: to disable caching*/
#define LV_IMG_CACHE_DEF_SIZE 8

/*Maximum buffer size to allocate for partial decoding*/
#define LV_IMG_DECODER_SCR_BUF_DEF_SIZE (32 * 1024)

/*Default gradient buffer size.
 *When LVGL calculates the gradient "maps" it can save them here to avoid
 * calculating them again. 0: to disable caching*/
#define LV_GRAD_CACHE_DEF_SIZE 0

/*Allow dithering the gradients (to achieve visual smooth color gradients on
 * limited color depth display) LV_DITHER_GRADIENT implies allocating one or two
 * more lines of the object's rendering surface The increase in memory
 * consumption is (32 bits * object width) plus 24 bits * object width if using
 * error diffusion */
#define LV_DITHER_GRADIENT 0

/*Number of stops allowed per gradient. Increase this to allow more stops.
 *This adds (sizeof(lv_color_t) + 1) bytes per additional stop*/
#define LV_GRADIENT_MAX_STOPS 2

/*Default blend mode for images and colors*/
#define LV_BLEND_MODE_DEFAULT LV_BLEND_MODE_NORMAL

/*=====================
 * FEATURE CONFIGURATION
 *=====================*/

/*-------------
 * Drawing
 *-----------*/

/*Enable complex draw engine.
 *Required to draw shadow, gradient, rounded corners, circles, arc, skew lines,
 * image transformations or any masks*/
#define LV_DRAW_COMPLEX 1

/*Default image decoder. Can be used to support custom formats.
 *LV_USE_IMAGE_DECODER must be enabled*/
#define LV_IMAGE_DECODER_DEFAULT NULL

/*-------------
 * Others
 *-----------*/

/*Default cache size in bytes.
 *Used by image decoders such as `lv_lodepng` to keep the decoded image in the
 * memory.*/
#define LV_CACHE_DEFAULT_SIZE (32 * 1024)

/*Default number of image header cache entries. The cache is used to store the
 * headers of images The main logic is like `LV_CACHE_DEFAULT_SIZE` but for
 * image headers.*/
#define LV_IMAGE_HEADER_CACHE_DEF_CNT 8

/*Number of stops allowed per gradient. Increase this to allow more stops.
 *This adds (sizeof(lv_color_t) + 1) bytes per additional stop*/
#define LV_GRADIENT_MAX_STOPS 2

/*Adjust color mix functions rounding. GPUs might calculate color mix (blending)
 * differently. 0: round down, 64: round up from x.75, 128: round up from half,
 * 192: round up from x.25, 254: round up */
#define LV_COLOR_MIX_ROUND_OFS 0

/*=====================
 *  OBJ/STYLE USAGE
 *====================*/

/*Maximum size of buffer where object IDs are stored during sorting.
 *Used by `lv_obj_get_sorted_children()` and `lv_obj_sort_children_by_z()`.*/
#define LV_OBJ_SORT_CHILDREN_BY_Z_MAX_BUF_SIZE 64

/*1: Enable grid navigation*/
#define LV_USE_GRIDNAV 0

/*1: Enable lv_obj fragment*/
#define LV_USE_FRAGMENT 0

/*1: Support using themes*/
#define LV_USE_THEME_DEFAULT 1
#if LV_USE_THEME_DEFAULT

/*0: Light mode; 1: Dark mode*/
#define LV_THEME_DEFAULT_DARK 0

/*1: Enable grow on press*/
#define LV_THEME_DEFAULT_GROW 1

/*Default transition time in [ms]*/
#define LV_THEME_DEFAULT_TRANSITION_TIME 80
#endif /*LV_USE_THEME_DEFAULT*/

/*==================
 *  FONT USAGE
 *==================*/

/*Montserrat fonts with ASCII range and some symbols using bpp = 4*/
#define LV_FONT_MONTSERRAT_8 1
#define LV_FONT_MONTSERRAT_10 1
#define LV_FONT_MONTSERRAT_12 1
#define LV_FONT_MONTSERRAT_14 1
#define LV_FONT_MONTSERRAT_16 1
#define LV_FONT_MONTSERRAT_18 1
#define LV_FONT_MONTSERRAT_20 1
#define LV_FONT_MONTSERRAT_22 1
#define LV_FONT_MONTSERRAT_24 1
#define LV_FONT_MONTSERRAT_26 1
#define LV_FONT_MONTSERRAT_28 1
#define LV_FONT_MONTSERRAT_30 1
#define LV_FONT_MONTSERRAT_32 1
#define LV_FONT_MONTSERRAT_34 1
#define LV_FONT_MONTSERRAT_36 1
#define LV_FONT_MONTSERRAT_38 1
#define LV_FONT_MONTSERRAT_40 1
#define LV_FONT_MONTSERRAT_42 1
#define LV_FONT_MONTSERRAT_44 1
#define LV_FONT_MONTSERRAT_46 1
#define LV_FONT_MONTSERRAT_48 1

/*Demonstrate special features*/
#define LV_FONT_MONTSERRAT_12_SUBPX 0
#define LV_FONT_MONTSERRAT_28_COMPRESSED 0 /*bpp = 3*/
#define LV_FONT_DEJAVU_16_PERSIAN_HEBREW                                       \
  0 /*Hebrew, Arabic, Persian letters and all their forms*/
#define LV_FONT_SIMSUN_16_CJK 0 /*1000 most common CJK radicals*/

/*Pixel perfect monospace fonts*/
#define LV_FONT_UNSCII_8 0
#define LV_FONT_UNSCII_16 0

/*Optionally declare custom fonts here.
 *You can use these fonts as default font too and they will be available
 * globally.
 *E.g. #define LV_FONT_CUSTOM_DECLARE   LV_FONT_DECLARE(my_font_1) \
 *                                      LV_FONT_DECLARE(my_font_2)*/
#define LV_FONT_CUSTOM_DECLARE

/*Always set a default font*/
#define LV_FONT_DEFAULT &lv_font_montserrat_14

/*Enable handling large font and/or fonts with a lot of characters.
 *The limit depends on the font size, font face and bpp.
 *Compiler error happens if a font needs it.*/
#define LV_FONT_FMT_TXT_LARGE 0

/*Enables/disables support for compressed fonts.*/
#define LV_USE_FONT_COMPRESSED 0

/*Enable subpixel rendering*/
#define LV_USE_FONT_SUBPX 0
#if LV_USE_FONT_SUBPX
/*Set the pixel order of the display. Physical order of RGB channels. Doesn't
 * matter with "normal" fonts.*/
#define LV_FONT_SUBPX_BGR 0 /*0: RGB; 1:BGR order*/
#endif

/*=================
 *  TEXT SETTINGS
 *=================*/

/*Select a character encoding for strings.
 *Your IDE or editor should have the same character encoding*/
#define LV_TXT_ENC LV_TXT_ENC_UTF8

/*Can break (wrap) texts on these chars*/
#define LV_TXT_BREAK_CHARS " ,.;:-_)]}"

/*If a word is at least this long, will break wherever "prettiest"
 *To disable, set to a value <= 0*/
#define LV_TXT_LINE_BREAK_LONG_LEN 0

/*Minimum number of characters in a long word to put on a line before a break.
 *Depends on LV_TXT_LINE_BREAK_LONG_LEN.*/
#define LV_TXT_LINE_BREAK_LONG_PRE_MIN_LEN 3

/*Minimum number of characters in a long word to put on a line after a break.
 *Depends on LV_TXT_LINE_BREAK_LONG_LEN.*/
#define LV_TXT_LINE_BREAK_LONG_POST_MIN_LEN 3

/*The control character to use for signalling text recoloring*/
#define LV_TXT_COLOR_CMD "#"

/*Support bidirectional texts. Allows mixing Left-to-Right and Right-to-Left
 * texts. The direction will be processed according to the Unicode Bidirectional
 * Algorithm:
 *https://www.w3.org/International/articles/inline-bidi-markup/uba-basics*/
#define LV_USE_BIDI 0
#if LV_USE_BIDI
/*Set the default direction. Supported values:
 *`LV_BASE_DIR_LTR` Left-to-Right
 *`LV_BASE_DIR_RTL` Right-to-Left
 *`LV_BASE_DIR_AUTO` detect texts base direction*/
#define LV_BIDI_BASE_DIR_DEF LV_BASE_DIR_AUTO
#endif

/*Enable Arabic/Persian processing
 *In these languages characters should be replaced with other forms based on
 * their position in the text*/
#define LV_USE_ARABIC_PERSIAN_CHARS 0

/*==================
 *  WIDGET USAGE
 *==================*/

/*Documentation of the widgets:
 * https://docs.lvgl.io/latest/en/html/widgets/index.html*/

#define LV_USE_ARC 1
#define LV_USE_BAR 1
#define LV_USE_BTN 1
#define LV_USE_BTNMATRIX 1
#define LV_USE_CANVAS 1
#define LV_USE_CHECKBOX 1
#define LV_USE_DROPDOWN 1 /*Requires: lv_label*/
#define LV_USE_IMAGE 1    /*Requires: lv_label*/
#define LV_USE_LABEL 1
#if LV_USE_LABEL
#define LV_LABEL_TEXT_SELECTION 1 /*Enable selecting text of the label*/
#define LV_LABEL_LONG_TXT_HINT                                                 \
  1 /*Store some extra info in labels to speed up drawing of very long texts*/
#endif
#define LV_USE_LINE 1
#define LV_USE_ROLLER 1 /*Requires: lv_label*/
#define LV_USE_SLIDER 1 /*Requires: lv_bar*/
#define LV_USE_SWITCH 1
#define LV_USE_TEXTAREA 1 /*Requires: lv_label*/
#define LV_USE_TABLE 1

/*==================
 * EXTRA COMPONENTS
 *==================*/

/*-----------
 * Widgets
 *-----------*/

#define LV_USE_ANIMIMG 1
#define LV_USE_CALENDAR 1
#define LV_USE_CHART 1
#define LV_USE_COLORWHEEL 1
#define LV_USE_IMGBTN 1
#define LV_USE_KEYBOARD 1
#define LV_USE_LED 1
#define LV_USE_LIST 1
#define LV_USE_MENU 1
#define LV_USE_METER 1
#define LV_USE_MSGBOX 1
#define LV_USE_SPAN 1
#if LV_USE_SPAN
/*A line text can contain maximum this many span descriptors */
#define LV_SPAN_SNIPPET_STACK_SIZE 64
#endif
#define LV_USE_SPINBOX 1
#define LV_USE_SPINNER 1
#define LV_USE_TABVIEW 1
#define LV_USE_TILEVIEW 1
#define LV_USE_WIN 1

/*-----------
 * Themes
 *-----------*/

/*A simple, impressive and very complete theme*/
#define LV_USE_THEME_DEFAULT 1
#if LV_USE_THEME_DEFAULT
/*0: Light mode; 1: Dark mode*/
#define LV_THEME_DEFAULT_DARK 0

/*1: Enable grow on press*/
#define LV_THEME_DEFAULT_GROW 1

/*Default transition time in [ms]*/
#define LV_THEME_DEFAULT_TRANSITION_TIME 80
#endif /*LV_USE_THEME_DEFAULT*/

/*A very simple theme that is a good starting point for a custom theme*/
#define LV_USE_THEME_BASIC 0

/*A theme designed for monochrome displays*/
#define LV_USE_THEME_MONO 0

/*-----------
 * Layouts
 *-----------*/

/*A layout similar to Flexbox in CSS.*/
#define LV_USE_FLEX 1

/*A layout similar to Grid in CSS.*/
#define LV_USE_GRID 1

/*==================
 * 3RD PARTS LIBRARIES
 *==================*/

/*File system interfaces for common APIs */

/*API for fopen, fread, etc*/
#define LV_USE_FS_STDIO 0
#if LV_USE_FS_STDIO
#define LV_FS_STDIO_LETTER                                                     \
  '\0' /*Set an upper cased letter on which the drive will accessible (e.g.    \
          'A')*/
#define LV_FS_STDIO_PATH                                                       \
  "" /*Set the working directory. File/directory paths will be appended to     \
        it.*/
#define LV_FS_STDIO_CACHE_SIZE                                                 \
  0 /*>0 to cache this number of bytes in lv_fs_read()*/
#endif

/*API for open, read, etc*/
#define LV_USE_FS_POSIX 0
#if LV_USE_FS_POSIX
#define LV_FS_POSIX_LETTER                                                     \
  '\0' /*Set an upper cased letter on which the drive will accessible (e.g.    \
          'A')*/
#define LV_FS_POSIX_PATH                                                       \
  "" /*Set the working directory. File/directory paths will be appended to     \
        it.*/
#define LV_FS_POSIX_CACHE_SIZE                                                 \
  0 /*>0 to cache this number of bytes in lv_fs_read()*/
#endif

/*API for CreateFile, ReadFile, etc*/
#define LV_USE_FS_WIN32 0
#if LV_USE_FS_WIN32
#define LV_FS_WIN32_LETTER                                                     \
  '\0' /*Set an upper cased letter on which the drive will accessible (e.g.    \
          'A')*/
#define LV_FS_WIN32_PATH                                                       \
  "" /*Set the working directory. File/directory paths will be appended to     \
        it.*/
#define LV_FS_WIN32_CACHE_SIZE                                                 \
  0 /*>0 to cache this number of bytes in lv_fs_read()*/
#endif

/*API for FATFS (needs to be added separately). Uses f_open, f_read, etc*/
#define LV_USE_FS_FATFS 0
#if LV_USE_FS_FATFS
#define LV_FS_FATFS_LETTER                                                     \
  '\0' /*Set an upper cased letter on which the drive will accessible (e.g.    \
          'A')*/
#define LV_FS_FATFS_CACHE_SIZE                                                 \
  0 /*>0 to cache this number of bytes in lv_fs_read()*/
#endif

/*PNG decoder library*/
#define LV_USE_PNG 0

/*BMP decoder library*/
#define LV_USE_BMP 0

/* JPG + split JPG decoder library.
 * Split JPG is a custom format optimized for embedded systems. */
#define LV_USE_SJPG 0

/*GIF decoder library*/
#define LV_USE_GIF 0

/*QR code library*/
#define LV_USE_QRCODE 0

/*FreeType library*/
#define LV_USE_FREETYPE 0
#if LV_USE_FREETYPE
/*Memory used by FreeType to cache characters [bytes] (-1: no caching)*/
#define LV_FREETYPE_CACHE_SIZE (16 * 1024)

/*Let FreeType to use LVGL memory and file porting*/
#define LV_FREETYPE_USE_LVGL_PORT 0
#endif

/*Rlottie library*/
#define LV_USE_RLOTTIE 0

/*FFmpeg library for image decoding and playing videos
 *Supports all major image formats so do not enable other image decoder with
 * it*/
#define LV_USE_FFMPEG 0
#if LV_USE_FFMPEG
/*Dump input information to stderr*/
#define LV_FFMPEG_DUMP_FORMAT 0
#endif

/*==================
 * OTHERS
 *==================*/

/*1: Enable API to take snapshot for object*/
#define LV_USE_SNAPSHOT 0

/*1: Enable Monkey test*/
#define LV_USE_MONKEY 0

/*1: Enable grid navigation*/
#define LV_USE_GRIDNAV 0

/*1: Enable lv_obj fragment*/
#define LV_USE_FRAGMENT 0

/*1: Support using images as font in label or span widgets */
#define LV_USE_IMGFONT 0

/*1: Enable a published subscriber based messaging system */
#define LV_USE_MSG 0

/*1: Enable Pinyin input method*/
/*Requires: lv_keyboard*/
#define LV_USE_IME_PINYIN 0
#if LV_USE_IME_PINYIN
/*1: Use default thesaurus*/
/*If you do not use the default thesaurus, be sure to use `lv_ime_pinyin` after
 * setting the thesauruss*/
#define LV_IME_PINYIN_USE_DEFAULT_DICT 1
/*Set the maximum number of candidate panels that can be displayed*/
/*This needs to be adjusted according to the size of the screen*/
#define LV_IME_PINYIN_CAND_TEXT_NUM 6

/*Use 9 key input(k9)*/
#define LV_IME_PINYIN_USE_K9_MODE 1
#if LV_IME_PINYIN_USE_K9_MODE == 1
#define LV_IME_PINYIN_K9_CAND_TEXT_NUM 3
#endif /*LV_IME_PINYIN_USE_K9_MODE*/
#endif

/*==================
 * DEVICES
 *==================*/

/*Use SDL to open window on PC and handle mouse and keyboard*/
#define LV_USE_SDL 0
#if LV_USE_SDL
#define LV_SDL_INCLUDE_PATH "<SDL2/SDL.h>"
#define LV_SDL_RENDER_MODE                                                     \
  LV_DISPLAY_RENDER_MODE_DIRECT /*LV_DISPLAY_RENDER_MODE_DIRECT is recommended \
                                   for best performance*/
#define LV_SDL_BUF_COUNT 1      /*1 or 2*/
#define LV_SDL_FULLSCREEN 0     /*1: Make the window full screen by default*/
#define LV_SDL_DIRECT_EXIT                                                     \
  1 /*1: Exit the application when all SDL windows are closed*/
#endif

/*Use X11 to open window on PC and handle mouse and keyboard*/
#define LV_USE_X11 0
#if LV_USE_X11
#define LV_X11_DIRECT_EXIT                                                     \
  1 /*Exit application when all X11 windows have been closed*/
#define LV_X11_DOUBLE_BUFFER 1 /*Use double buffers for rendering*/
/*select only 1 of the following render modes (LV_X11_RENDER_MODE_PARTIAL
 * preferred!)*/
#define LV_X11_RENDER_MODE_PARTIAL 1 /*Partial render mode (preferred)*/
#define LV_X11_RENDER_MODE_DIRECT 0  /*direct render mode*/
#define LV_X11_RENDER_MODE_FULL 0    /*Full render mode*/
#endif

/*Driver for /dev/fb*/
#define LV_USE_LINUX_FBDEV 0
#if LV_USE_LINUX_FBDEV
#define LV_LINUX_FBDEV_RENDER_MODE LV_DISPLAY_RENDER_MODE_PARTIAL
#define LV_LINUX_FBDEV_BUFFER_COUNT 0
#define LV_LINUX_FBDEV_BUFFER_SIZE 60
#endif

/*Use Nuttx to open window and handle touchscreen*/
#define LV_USE_NUTTX 0

/*Use the VG-Lite GPU*/
#define LV_USE_VG_LITE 0

#if LV_USE_VG_LITE
/*Enable blit quality degradation to avoid image swamping*/
#define LV_VG_LITE_USE_BLIT_DEGRADATION 0

/*Enable the dump of the VG-Lite commands*/
#define LV_VG_LITE_USE_DEBUG_DUMP 0

/*Enable border to simulate clip corner, better performance but may cause
 * flicker when rotating*/
#define LV_VG_LITE_USE_BORDER 0
#endif

/*==================
 * LOGGING
 *==================*/

/*Enable the log module*/
#define LV_USE_LOG 1
#if LV_USE_LOG

/*How important log should be added:
 *LV_LOG_LEVEL_TRACE       A lot of logs to give detailed information
 *LV_LOG_LEVEL_INFO        Log important events
 *LV_LOG_LEVEL_WARN        Log if something unwanted happened but didn't cause a
 * problem LV_LOG_LEVEL_ERROR       Only critical issue, when the system may
 * fail LV_LOG_LEVEL_USER        Only logs added by the user LV_LOG_LEVEL_NONE
 *      Do not log anything*/
#define LV_LOG_LEVEL LV_LOG_LEVEL_WARN

/*1: Print the log with 'printf';
 *0: User need to register a callback with `lv_log_register_print_cb()`*/
#define LV_LOG_PRINTF 1

/*Enable/disable LV_LOG_TRACE in modules that produces a huge number of logs*/
#define LV_LOG_TRACE_MEM 0
#define LV_LOG_TRACE_TIMER 0
#define LV_LOG_TRACE_INDEV 0
#define LV_LOG_TRACE_DISP_REFR 0
#define LV_LOG_TRACE_EVENT 0
#define LV_LOG_TRACE_OBJ_CREATE 0
#define LV_LOG_TRACE_LAYOUT 0
#define LV_LOG_TRACE_ANIM 0
#define LV_LOG_TRACE_CACHE 0
#define LV_LOG_TRACE_DISPATCH 0
#define LV_LOG_TRACE_FONT 0
#define LV_LOG_TRACE_IMAGE 0
#define LV_LOG_TRACE_DRAW 0
#define LV_LOG_TRACE_DRAW_ARC 0
#define LV_LOG_TRACE_DRAW_LINE 0
#define LV_LOG_TRACE_DRAW_RECT 0
#define LV_LOG_TRACE_DRAW_LABEL 0
#define LV_LOG_TRACE_DRAW_IMAGE 0
#define LV_LOG_TRACE_DRAW_TASK 0
#define LV_LOG_TRACE_DRAW_FILL 0
#define LV_LOG_TRACE_DRAW_BORDER 0
#define LV_LOG_TRACE_DRAW_BOX_SHADOW 0
#define LV_LOG_TRACE_DRAW_GRADIENT 0
#define LV_LOG_TRACE_DRAW_MASK 0

/*Enable/disable LV_TRACE_... in draw/ directory*/
#define LV_USE_DRAW_TRACE 0
#endif /*LV_USE_LOG*/

/*==================
 * ASSERTS
 *==================*/

/*Enable asserts if an operation is failed or an invalid data is found.
 *If LV_USE_LOG is enabled an error message will be printed on failure*/
#define LV_USE_ASSERT_NULL                                                     \
  1 /*Check if the parameter is NULL. (Very fast, recommended)*/
#define LV_USE_ASSERT_MALLOC                                                   \
  1 /*Checks is the memory is successfully allocated or no. (Very fast,        \
       recommended)*/
#define LV_USE_ASSERT_STYLE                                                    \
  0 /*Check if the styles are properly initialized. (Very fast, recommended)*/
#define LV_USE_ASSERT_MEM_INTEGRITY                                            \
  0 /*Check the integrity of `lv_mem` after critical operations. (Slow)*/
#define LV_USE_ASSERT_OBJ                                                      \
  0 /*Check the object's type and existence (e.g. not deleted). (Slow)*/

/*Add a custom handler when assert happens e.g. to restart the MCU*/
#define LV_ASSERT_HANDLER_INCLUDE <stdint.h>
#define LV_ASSERT_HANDLER                                                      \
  while (1)                                                                    \
    ; /*Halt by default*/

/*==================
 *  SCENE MANAGER
 *==================*/

/*Use lv_scene_manager to manage multiple scenes*/
#define LV_USE_SCENE_MANAGER 0

/*==================
 * OTHERS
 *==================*/

/*Default cache size. Used to cache some data to increase drawing speed*/
#define LV_CACHE_DEFAULT_SIZE (32 * 1024)

/*Default number of image header cache entries. The cache is used to store the
 * headers of images*/
#define LV_IMAGE_HEADER_CACHE_DEF_CNT 8

/*Number of stops allowed per gradient. Increase this to allow more stops.
 *This adds (sizeof(lv_color_t) + 1) bytes per additional stop*/
#define LV_GRADIENT_MAX_STOPS 2

/*Adjust color mix functions rounding. GPUs might calculate color mix (blending)
 * differently. 0: round down, 64: round up from x.75, 128: round up from half,
 * 192: round up from x.25, 254: round up */
#define LV_COLOR_MIX_ROUND_OFS 0

/*Add 2x2 pixels overscan to the edges of the screen to avoid artifacts on edges
 * with rounded corners*/
#define LV_DISPLAY_OVERSCAN_LEFT 0
#define LV_DISPLAY_OVERSCAN_RIGHT 0
#define LV_DISPLAY_OVERSCAN_TOP 0
#define LV_DISPLAY_OVERSCAN_BOTTOM 0

/*Add the `user_data` field to `lv_obj_t` and `lv_obj_class_t`*/
#define LV_USE_USER_DATA 1

/*If "src" was added to CFLAGS, this macro prevents including it again*/
#ifndef LV_CONF_SKIP
#define LV_CONF_SKIP
#endif

/*Set a non-default name for the `lv_conf.h` include guard*/
#ifdef LV_CONF_INCLUDE_SIMPLE
#define LV_CONF_H_INCLUDE_SIMPLE
#endif

#endif /*LV_CONF_H*/