/* lv_conf.h - minimal config for a Linux userspace framebuffer app */
#ifndef LV_CONF_H
#define LV_CONF_H

/* 1 = enable LVGL, required */
#define LV_USE_USER_DATA 1

/* --- Color depth ---
 * If your framebuffer is RGB565: set 16.
 * If your framebuffer is XRGB8888: set 32 and adjust flush code accordingly.
 */
#define LV_COLOR_DEPTH 32

/* Use SW rendering */
#define LV_USE_DRAW_SW 1

/* Reduce memory usage; tune as needed */
#define LV_MEM_SIZE (8U * 1024U * 1024U)

/* Enable a few widgets */
#define LV_USE_LABEL  1
#define LV_USE_BTN    1
#define LV_USE_SLIDER 1
#define LV_USE_ARC    1

/* Fonts */
#define LV_FONT_MONTSERRAT_14 1
#define LV_FONT_MONTSERRAT_20 1

/* Logging optional (set to 1 if you want LVGL logs) */
#define LV_USE_LOG 0

#define LV_USE_DEMOS 1
#define LV_USE_DEMO_WIDGETS 1

/* Optional: enable assertions for debugging */
#define LV_USE_ASSERT_NULL 1
#define LV_USE_ASSERT_MALLOC 1

#endif /* LV_CONF_H */
