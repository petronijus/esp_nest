/*
 * LVGL 9.6 configuration for the host UI renderer.
 *
 * Mirrors what decides pixels in the firmware's Kconfig set (LVGL_SDKCONFIG
 * in esphome/esp-nest-components/esp_nest/__init__.py): RGB565, the
 * software renderer with complex drawing, RGB565 + A8 support, Montserrat
 * 12, arc / label / image widgets, the default theme, the 15 ms refresh
 * period. What only matters on the device (FreeRTOS draw threads, the
 * PSRAM allocator) is replaced by the host equivalents; it does not change
 * a pixel.
 */
#ifndef LV_CONF_H
#define LV_CONF_H

#define LV_COLOR_DEPTH 16

#define LV_USE_STDLIB_MALLOC LV_STDLIB_CLIB
#define LV_USE_STDLIB_STRING LV_STDLIB_CLIB
#define LV_USE_STDLIB_SPRINTF LV_STDLIB_CLIB

#define LV_USE_OS LV_OS_NONE

#define LV_USE_DRAW_SW 1
#define LV_DRAW_SW_DRAW_UNIT_CNT 1
#define LV_DRAW_SW_COMPLEX 1
#define LV_DRAW_SW_SUPPORT_RGB565 1
#define LV_DRAW_SW_SUPPORT_A8 1

#define LV_OBJ_STYLE_CACHE 1

/* The firmware's refresh period (CONFIG_LV_DEF_REFR_PERIOD). */
#define LV_DEF_REFR_PERIOD 15

#define LV_USE_LOG 1
#define LV_LOG_LEVEL LV_LOG_LEVEL_WARN
#define LV_LOG_PRINTF 1

#define LV_USE_ASSERT_NULL 1
#define LV_USE_ASSERT_MALLOC 1

#define LV_ASSERT_HANDLER __builtin_trap();

#define LV_FONT_MONTSERRAT_12 1
#define LV_FONT_MONTSERRAT_14 1
#define LV_FONT_DEFAULT &lv_font_montserrat_14

#define LV_USE_ARC 1
#define LV_USE_LABEL 1
#define LV_USE_IMAGE 1

#define LV_USE_THEME_DEFAULT 1

#endif /* LV_CONF_H */
