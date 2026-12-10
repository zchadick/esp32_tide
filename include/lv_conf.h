// LVGL 8.4 settings, shared by the board and the desktop simulator.
// Anything not set here takes LVGL's default (see lv_conf_internal.h in the LVGL library).
#ifndef LV_CONF_H
#define LV_CONF_H

#include <stdint.h>

// RGB565, the panel's native format
#define LV_COLOR_DEPTH 16
#define LV_COLOR_16_SWAP 0

// Use the C library allocator (PSRAM-backed on the board) instead of LVGL's fixed pool
#define LV_MEM_CUSTOM 1
#define LV_MEM_CUSTOM_INCLUDE <stdlib.h>
#define LV_MEM_CUSTOM_ALLOC malloc
#define LV_MEM_CUSTOM_FREE free
#define LV_MEM_CUSTOM_REALLOC realloc

// The caller advances LVGL's tick (lv_tick_inc)
#define LV_TICK_CUSTOM 0

#define LV_DPI_DEF 130

// Fonts: the screen uses its own (src/ui/fonts, built by tools/fonts); this is only LVGL's fallback
#define LV_FONT_MONTSERRAT_14 1
#define LV_FONT_DEFAULT &lv_font_montserrat_14

#define LV_USE_LOG 0
#define LV_USE_PERF_MONITOR 0
#define LV_USE_MEM_MONITOR 0

#define LV_THEME_DEFAULT_DARK 1

#endif  // LV_CONF_H
