/*
 * main.c — LVGL running lv_demo_widgets() rendering into a DDR framebuffer
 * that is BGR888 (3 bytes/pixel), plus USB mouse via evdev and a visible cursor.
 *
 * Links against: liblvgl.a and liblvgl_demos.a
 *
 * YOU MUST SET:
 *   FB_WIDTH, FB_HEIGHT
 *   FB_STRIDE_BYTES   (bytes between scanline starts; often FB_WIDTH*3 but may be padded)
 *   FB_BASE_PHYS      (physical DDR base address of framebuffer)
 *   MOUSE_EVENT_DEV   (/dev/input/eventX for the USB mouse)
 *
 * lv_conf.h (in project root) should set:
 *   #define LV_COLOR_DEPTH 32
 *   #define LV_USE_IMAGE 1
 *
 * Build example:
 *   gcc -O2 -g -Wall -Wextra -pthread -I. -Ilvgl -DLV_CONF_INCLUDE_SIMPLE \
 *     main.c liblvgl.a liblvgl_demos.a -o demo
 *
 * Run:
 *   sudo ./demo
 */

#define _GNU_SOURCE
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <fcntl.h>
#include <pthread.h>
#include <sys/mman.h>
#include <time.h>
#include <errno.h>
#include <linux/input.h>

#include "lvgl/lvgl.h"

/* ---- Demos header (path differs across LVGL versions/builds) ---- */
#if __has_include("lvgl/demos/lv_demos.h")
  #include "lvgl/demos/lv_demos.h"
#elif __has_include("lv_demos/lv_demos.h")
  #include "lv_demos/lv_demos.h"
#elif __has_include("lv_demos.h")
  #include "lv_demos.h"
#else
  /* If this fails, adjust your include paths to where lv_demo_widgets is declared */
  #include "lv_demo_widgets.h"
#endif

/* ------------------- USER SETTINGS ------------------- */
#define FB_WIDTH           640
#define FB_HEIGHT          480
#define FB_STRIDE_BYTES    (FB_WIDTH * 3)       /* adjust if padded */
#define FB_BASE_PHYS       0x15a00000ULL        /* CHANGE THIS */
#define MOUSE_EVENT_DEV    "/dev/input/event0"  /* CHANGE THIS */
/* ----------------------------------------------------- */

static volatile bool g_running = true;

/* DDR framebuffer mapped as bytes: B,G,R per pixel */
static uint8_t *g_fb8 = NULL;
static void *g_map_base = NULL;
static size_t g_fb_map_bytes = 0;

/* LVGL draw buffer (we render XRGB8888 and convert to BGR888 in flush) */
static lv_color_t *g_draw_buf = NULL;

/* Mouse state */
static int g_mouse_fd = -1;
static int32_t g_mouse_x = FB_WIDTH / 2;
static int32_t g_mouse_y = FB_HEIGHT / 2;
static bool g_mouse_pressed = false;

/* --------- Tiny cursor image (A8 alpha-only) --------- */
static const uint8_t cursor_map_8x8[] = {
    255,0,0,0,0,0,0,0,
    255,255,0,0,0,0,0,0,
    255,255,255,0,0,0,0,0,
    255,255,255,255,0,0,0,0,
    255,255,255,255,255,0,0,0,
    255,255,255,255,255,255,0,0,
    255,255,255,255,255,255,255,0,
    255,255,255,255,255,255,255,255,
};

static const lv_image_dsc_t cursor_img_8x8 = {
    .header = {
        .cf = LV_COLOR_FORMAT_A8,
        .w = 8,
        .h = 8,
        .stride = 8,
    },
    .data_size = sizeof(cursor_map_8x8),
    .data = cursor_map_8x8,
};

/* --------- LVGL flush: XRGB8888 -> BGR888 --------- */
static void my_flush_cb(lv_display_t * disp, const lv_area_t * area, uint8_t * px_map)
{
    (void)disp;

    int32_t x1 = area->x1 < 0 ? 0 : area->x1;
    int32_t y1 = area->y1 < 0 ? 0 : area->y1;
    int32_t x2 = area->x2 >= FB_WIDTH  ? (FB_WIDTH - 1)  : area->x2;
    int32_t y2 = area->y2 >= FB_HEIGHT ? (FB_HEIGHT - 1) : area->y2;

    int32_t w = x2 - x1 + 1;
    int32_t h = y2 - y1 + 1;

    const uint32_t *src = (const uint32_t *)px_map; /* expected 0x00RRGGBB */

    for(int32_t row = 0; row < h; row++) {
        uint8_t *dst = g_fb8
            + (size_t)(y1 + row) * (size_t)FB_STRIDE_BYTES
            + (size_t)x1 * 3u;

        for(int32_t col = 0; col < w; col++) {
            uint32_t xrgb = src[(size_t)row * (size_t)w + (size_t)col];
            uint8_t r = (xrgb >> 16) & 0xFF;
            uint8_t g = (xrgb >>  8) & 0xFF;
            uint8_t b = (xrgb >>  0) & 0xFF;

            dst[(size_t)col * 3u + 0u] = b;
            dst[(size_t)col * 3u + 1u] = g;
            dst[(size_t)col * 3u + 2u] = r;
        }
    }

    lv_display_flush_ready(disp);
}

/* --------- 1ms tick thread --------- */
static void * tick_thread_fn(void *arg)
{
    (void)arg;
    struct timespec ts = { .tv_sec = 0, .tv_nsec = 1000000 };
    while(g_running) {
        nanosleep(&ts, NULL);
        lv_tick_inc(1);
    }
    return NULL;
}

/* --------- /dev/mem DDR mapping --------- */
static int map_ddr_fb(void)
{
    g_fb_map_bytes = (size_t)FB_STRIDE_BYTES * (size_t)FB_HEIGHT;

    int fd = open("/dev/mem", O_RDWR | O_SYNC);
    if(fd < 0) { perror("open(/dev/mem)"); return -1; }

    long page = sysconf(_SC_PAGESIZE);
    off_t phys = (off_t)FB_BASE_PHYS;
    off_t phys_page = phys & ~(off_t)(page - 1);
    off_t page_off  = phys - phys_page;

    g_map_base = mmap(NULL, g_fb_map_bytes + (size_t)page_off,
                      PROT_READ | PROT_WRITE, MAP_SHARED, fd, phys_page);
    close(fd);

    if(g_map_base == MAP_FAILED) { g_map_base = NULL; perror("mmap"); return -1; }

    g_fb8 = (uint8_t *)g_map_base + page_off;
    return 0;
}

/* --------- Mouse evdev --------- */
static int mouse_open(const char *devpath)
{
    g_mouse_fd = open(devpath, O_RDONLY | O_NONBLOCK);
    if(g_mouse_fd < 0) { perror("open mouse evdev"); return -1; }
    return 0;
}

static void mouse_read_cb(lv_indev_t * indev, lv_indev_data_t * data)
{
    (void)indev;

    struct input_event ev;
    while(1) {
        ssize_t n = read(g_mouse_fd, &ev, sizeof(ev));
        if(n == (ssize_t)sizeof(ev)) {
            if(ev.type == EV_REL) {
                if(ev.code == REL_X) g_mouse_x += ev.value;
                else if(ev.code == REL_Y) g_mouse_y += ev.value;
            } else if(ev.type == EV_KEY) {
                if(ev.code == BTN_LEFT) g_mouse_pressed = (ev.value != 0);
            }
        } else {
            if(n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) break;
            break;
        }
    }

    if(g_mouse_x < 0) g_mouse_x = 0;
    if(g_mouse_y < 0) g_mouse_y = 0;
    if(g_mouse_x >= FB_WIDTH)  g_mouse_x = FB_WIDTH - 1;
    if(g_mouse_y >= FB_HEIGHT) g_mouse_y = FB_HEIGHT - 1;

    data->point.x = g_mouse_x;
    data->point.y = g_mouse_y;
    data->state = g_mouse_pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
    data->continue_reading = 0;
}

int main(void)
{
    if(map_ddr_fb() != 0) {
        fprintf(stderr, "Failed to map DDR framebuffer. Check sudo, FB_BASE_PHYS, FB_STRIDE_BYTES.\n");
        return 1;
    }
    memset(g_fb8, 0x00, g_fb_map_bytes);

    lv_init();

    /* Draw buffer (partial rendering) */
    const uint32_t buf_lines = 40;
    g_draw_buf = (lv_color_t *)malloc((size_t)FB_WIDTH * buf_lines * sizeof(lv_color_t));
    if(!g_draw_buf) { fprintf(stderr, "draw buffer alloc failed\n"); return 1; }

    lv_display_t * disp = lv_display_create(FB_WIDTH, FB_HEIGHT);
    lv_display_set_color_format(disp, LV_COLOR_FORMAT_XRGB8888);
    lv_display_set_flush_cb(disp, my_flush_cb);
    lv_display_set_buffers(disp, g_draw_buf, NULL,
                           (size_t)FB_WIDTH * buf_lines * sizeof(lv_color_t),
                           LV_DISPLAY_RENDER_MODE_PARTIAL);

    /* Tick thread */
    pthread_t tick_thread;
    if(pthread_create(&tick_thread, NULL, tick_thread_fn, NULL) != 0) {
        perror("pthread_create");
        return 1;
    }

    /* Mouse indev + cursor */
    if(mouse_open(MOUSE_EVENT_DEV) == 0) {
        lv_indev_t * indev = lv_indev_create();
        lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
        lv_indev_set_read_cb(indev, mouse_read_cb);

        lv_obj_t * cursor = lv_image_create(lv_screen_active());
        lv_image_set_src(cursor, &cursor_img_8x8);
        lv_indev_set_cursor(indev, cursor);
    } else {
        fprintf(stderr, "Warning: could not open %s\n", MOUSE_EVENT_DEV);
    }

    /* Run the widgets demo (from liblvgl_demos.a) */
    lv_demo_widgets();

    while(1) {
        lv_timer_handler();
        usleep(5000);
    }

    return 0;
}
