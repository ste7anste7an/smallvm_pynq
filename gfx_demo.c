/*
 * gfx_demo.c
 *
 * Low-level "Arduino GFX-like" graphics for a raw BGR888 framebuffer mapped from /dev/mem.
 *
 * Features:
 *  - tft->begin
 *  - drawPixel, drawLine, drawRect, fillRect
 *  - drawCircle, fillCircle
 *  - drawTriangle, fillTriangle
 *  - drawRoundRect, fillRoundRect
 *  - draw16bitRGBBitmap (RGB565 input)
 *  - text: setCursor, setTextColor, setTextSize, setTextWrap, print
 *  - flush (msync hook)
 *
 * Adjust the USER SETTINGS below for your platform.
 */

#define _GNU_SOURCE
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <fcntl.h>
#include <math.h>
#include <sys/mman.h>
#include <errno.h>

/* ------------------- USER SETTINGS ------------------- */
#define FB_WIDTH           640
#define FB_HEIGHT          480
#define FB_STRIDE_BYTES    (FB_WIDTH * 3)       /* adjust if padded */
#define FB_BASE_PHYS       0x15a00000ULL        /* CHANGE THIS */
/* ----------------------------------------------------- */

/* ---------- Helpers: RGB565 -> 8-bit RGB ---------- */
static inline uint8_t rgb565_r(uint16_t c) { return (uint8_t)((((c >> 11) & 0x1F) * 255 + 15) / 31); }
static inline uint8_t rgb565_g(uint16_t c) { return (uint8_t)((((c >>  5) & 0x3F) * 255 + 31) / 63); }
static inline uint8_t rgb565_b(uint16_t c) { return (uint8_t)((((c >>  0) & 0x1F) * 255 + 15) / 31); }

/* ---------- Tiny 5x7 font (ASCII 0x20..0x7F) ----------
 * Data is in columns, 5 bytes per char, LSB at top.
 * Public-domain style dataset (commonly used in embedded).
 */
static const uint8_t font5x7[] = {
    /* 0x20 ' ' */ 0x00,0x00,0x00,0x00,0x00,
    /* 0x21 '!' */ 0x00,0x00,0x5F,0x00,0x00,
    /* 0x22 '"' */ 0x00,0x07,0x00,0x07,0x00,
    /* 0x23 '#' */ 0x14,0x7F,0x14,0x7F,0x14,
    /* 0x24 '$' */ 0x24,0x2A,0x7F,0x2A,0x12,
    /* 0x25 '%' */ 0x23,0x13,0x08,0x64,0x62,
    /* 0x26 '&' */ 0x36,0x49,0x55,0x22,0x50,
    /* 0x27 ''' */ 0x00,0x05,0x03,0x00,0x00,
    /* 0x28 '(' */ 0x00,0x1C,0x22,0x41,0x00,
    /* 0x29 ')' */ 0x00,0x41,0x22,0x1C,0x00,
    /* 0x2A '*' */ 0x14,0x08,0x3E,0x08,0x14,
    /* 0x2B '+' */ 0x08,0x08,0x3E,0x08,0x08,
    /* 0x2C ',' */ 0x00,0x50,0x30,0x00,0x00,
    /* 0x2D '-' */ 0x08,0x08,0x08,0x08,0x08,
    /* 0x2E '.' */ 0x00,0x60,0x60,0x00,0x00,
    /* 0x2F '/' */ 0x20,0x10,0x08,0x04,0x02,

    /* 0x30 '0' */ 0x3E,0x51,0x49,0x45,0x3E,
    /* 0x31 '1' */ 0x00,0x42,0x7F,0x40,0x00,
    /* 0x32 '2' */ 0x42,0x61,0x51,0x49,0x46,
    /* 0x33 '3' */ 0x21,0x41,0x45,0x4B,0x31,
    /* 0x34 '4' */ 0x18,0x14,0x12,0x7F,0x10,
    /* 0x35 '5' */ 0x27,0x45,0x45,0x45,0x39,
    /* 0x36 '6' */ 0x3C,0x4A,0x49,0x49,0x30,
    /* 0x37 '7' */ 0x01,0x71,0x09,0x05,0x03,
    /* 0x38 '8' */ 0x36,0x49,0x49,0x49,0x36,
    /* 0x39 '9' */ 0x06,0x49,0x49,0x29,0x1E,
    /* 0x3A ':' */ 0x00,0x36,0x36,0x00,0x00,
    /* 0x3B ';' */ 0x00,0x56,0x36,0x00,0x00,
    /* 0x3C '<' */ 0x08,0x14,0x22,0x41,0x00,
    /* 0x3D '=' */ 0x14,0x14,0x14,0x14,0x14,
    /* 0x3E '>' */ 0x00,0x41,0x22,0x14,0x08,
    /* 0x3F '?' */ 0x02,0x01,0x51,0x09,0x06,

    /* 0x40 '@' */ 0x32,0x49,0x79,0x41,0x3E,
    /* 0x41 'A' */ 0x7E,0x11,0x11,0x11,0x7E,
    /* 0x42 'B' */ 0x7F,0x49,0x49,0x49,0x36,
    /* 0x43 'C' */ 0x3E,0x41,0x41,0x41,0x22,
    /* 0x44 'D' */ 0x7F,0x41,0x41,0x22,0x1C,
    /* 0x45 'E' */ 0x7F,0x49,0x49,0x49,0x41,
    /* 0x46 'F' */ 0x7F,0x09,0x09,0x09,0x01,
    /* 0x47 'G' */ 0x3E,0x41,0x49,0x49,0x7A,
    /* 0x48 'H' */ 0x7F,0x08,0x08,0x08,0x7F,
    /* 0x49 'I' */ 0x00,0x41,0x7F,0x41,0x00,
    /* 0x4A 'J' */ 0x20,0x40,0x41,0x3F,0x01,
    /* 0x4B 'K' */ 0x7F,0x08,0x14,0x22,0x41,
    /* 0x4C 'L' */ 0x7F,0x40,0x40,0x40,0x40,
    /* 0x4D 'M' */ 0x7F,0x02,0x0C,0x02,0x7F,
    /* 0x4E 'N' */ 0x7F,0x04,0x08,0x10,0x7F,
    /* 0x4F 'O' */ 0x3E,0x41,0x41,0x41,0x3E,

    /* 0x50 'P' */ 0x7F,0x09,0x09,0x09,0x06,
    /* 0x51 'Q' */ 0x3E,0x41,0x51,0x21,0x5E,
    /* 0x52 'R' */ 0x7F,0x09,0x19,0x29,0x46,
    /* 0x53 'S' */ 0x46,0x49,0x49,0x49,0x31,
    /* 0x54 'T' */ 0x01,0x01,0x7F,0x01,0x01,
    /* 0x55 'U' */ 0x3F,0x40,0x40,0x40,0x3F,
    /* 0x56 'V' */ 0x1F,0x20,0x40,0x20,0x1F,
    /* 0x57 'W' */ 0x3F,0x40,0x38,0x40,0x3F,
    /* 0x58 'X' */ 0x63,0x14,0x08,0x14,0x63,
    /* 0x59 'Y' */ 0x07,0x08,0x70,0x08,0x07,
    /* 0x5A 'Z' */ 0x61,0x51,0x49,0x45,0x43,

    /* 0x5B '[' */ 0x00,0x7F,0x41,0x41,0x00,
    /* 0x5C '\' */ 0x02,0x04,0x08,0x10,0x20,
    /* 0x5D ']' */ 0x00,0x41,0x41,0x7F,0x00,
    /* 0x5E '^' */ 0x04,0x02,0x01,0x02,0x04,
    /* 0x5F '_' */ 0x40,0x40,0x40,0x40,0x40,
    /* 0x60 '`' */ 0x00,0x01,0x02,0x04,0x00,

    /* 0x61 'a' */ 0x20,0x54,0x54,0x54,0x78,
    /* 0x62 'b' */ 0x7F,0x48,0x44,0x44,0x38,
    /* 0x63 'c' */ 0x38,0x44,0x44,0x44,0x20,
    /* 0x64 'd' */ 0x38,0x44,0x44,0x48,0x7F,
    /* 0x65 'e' */ 0x38,0x54,0x54,0x54,0x18,
    /* 0x66 'f' */ 0x08,0x7E,0x09,0x01,0x02,
    /* 0x67 'g' */ 0x0C,0x52,0x52,0x52,0x3E,
    /* 0x68 'h' */ 0x7F,0x08,0x04,0x04,0x78,
    /* 0x69 'i' */ 0x00,0x44,0x7D,0x40,0x00,
    /* 0x6A 'j' */ 0x20,0x40,0x44,0x3D,0x00,
    /* 0x6B 'k' */ 0x7F,0x10,0x28,0x44,0x00,
    /* 0x6C 'l' */ 0x00,0x41,0x7F,0x40,0x00,
    /* 0x6D 'm' */ 0x7C,0x04,0x18,0x04,0x78,
    /* 0x6E 'n' */ 0x7C,0x08,0x04,0x04,0x78,
    /* 0x6F 'o' */ 0x38,0x44,0x44,0x44,0x38,

    /* 0x70 'p' */ 0x7C,0x14,0x14,0x14,0x08,
    /* 0x71 'q' */ 0x08,0x14,0x14,0x18,0x7C,
    /* 0x72 'r' */ 0x7C,0x08,0x04,0x04,0x08,
    /* 0x73 's' */ 0x48,0x54,0x54,0x54,0x20,
    /* 0x74 't' */ 0x04,0x3F,0x44,0x40,0x20,
    /* 0x75 'u' */ 0x3C,0x40,0x40,0x20,0x7C,
    /* 0x76 'v' */ 0x1C,0x20,0x40,0x20,0x1C,
    /* 0x77 'w' */ 0x3C,0x40,0x30,0x40,0x3C,
    /* 0x78 'x' */ 0x44,0x28,0x10,0x28,0x44,
    /* 0x79 'y' */ 0x0C,0x50,0x50,0x50,0x3C,
    /* 0x7A 'z' */ 0x44,0x64,0x54,0x4C,0x44,

    /* 0x7B '{' */ 0x00,0x08,0x36,0x41,0x00,
    /* 0x7C '|' */ 0x00,0x00,0x7F,0x00,0x00,
    /* 0x7D '}' */ 0x00,0x41,0x36,0x08,0x00,
    /* 0x7E '~' */ 0x02,0x01,0x02,0x04,0x02,
    /* 0x7F DEL */ 0x00,0x00,0x00,0x00,0x00,
};

typedef struct {
    int width, height;
    int stride_bytes;
    uint64_t phys_base;

    /* mapped framebuffer */
    uint8_t *fb;         /* points to first pixel */
    void *map_base;      /* page-aligned base from mmap */
    size_t map_bytes;    /* mapped size */

    /* text state */
    int cursor_x, cursor_y;
    uint16_t text_fg;
    uint16_t text_bg;
    bool text_bg_enabled;
    int text_size;
    bool text_wrap;
} ArduinoGFX;

/* ---------- /dev/mem mapping ---------- */
static int map_fb(ArduinoGFX *tft)
{
    size_t fb_bytes = (size_t)tft->stride_bytes * (size_t)tft->height;

    int fd = open("/dev/mem", O_RDWR | O_SYNC);
    if(fd < 0) { perror("open(/dev/mem)"); return -1; }

    long page = sysconf(_SC_PAGESIZE);
    off_t phys = (off_t)tft->phys_base;
    off_t phys_page = phys & ~(off_t)(page - 1);
    off_t page_off  = phys - phys_page;

    tft->map_bytes = fb_bytes + (size_t)page_off;
    tft->map_base = mmap(NULL, tft->map_bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, phys_page);
    close(fd);

    if(tft->map_base == MAP_FAILED) {
        tft->map_base = NULL;
        perror("mmap");
        return -1;
    }

    tft->fb = (uint8_t*)tft->map_base + page_off;
    return 0;
}

static void unmap_fb(ArduinoGFX *tft)
{
    if(tft->map_base) {
        munmap(tft->map_base, tft->map_bytes);
        tft->map_base = NULL;
        tft->fb = NULL;
        tft->map_bytes = 0;
    }
}

/* ---------- Low-level pixel write (BGR888 framebuffer) ---------- */
static inline void put_pixel_bgr888(ArduinoGFX *tft, int x, int y, uint8_t r, uint8_t g, uint8_t b)
{
    if((unsigned)x >= (unsigned)tft->width || (unsigned)y >= (unsigned)tft->height) return;
    uint8_t *p = tft->fb + (size_t)y * (size_t)tft->stride_bytes + (size_t)x * 3u;
    p[0] = b;
    p[1] = g;
    p[2] = r;
}

static inline void put_pixel565(ArduinoGFX *tft, int x, int y, uint16_t c565)
{
    put_pixel_bgr888(tft, x, y, rgb565_r(c565), rgb565_g(c565), rgb565_b(c565));
}

/* ---------- API: begin / flush ---------- */
static bool tft_begin(ArduinoGFX *tft)
{
    if(map_fb(tft) != 0) return false;
    /* default text settings */
    tft->cursor_x = 0;
    tft->cursor_y = 0;
    tft->text_fg = 0xFFFF;
    tft->text_bg = 0x0000;
    tft->text_bg_enabled = false;
    tft->text_size = 1;
    tft->text_wrap = true;
    return true;
}

static void tft_flush(ArduinoGFX *tft)
{
    /* Hook: some systems need cache flush / vsync / ioctl. */
    if(tft->map_base) {
        msync(tft->map_base, tft->map_bytes, MS_SYNC);
    }
}

/* ---------- API: primitives ---------- */
static void tft_drawPixel(ArduinoGFX *tft, int x, int y, uint16_t color)
{
    put_pixel565(tft, x, y, color);
}

static void tft_drawLine(ArduinoGFX *tft, int x0, int y0, int x1, int y1, uint16_t color)
{
    /* Bresenham */
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;

    while(1) {
        tft_drawPixel(tft, x0, y0, color);
        if(x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if(e2 >= dy) { err += dy; x0 += sx; }
        if(e2 <= dx) { err += dx; y0 += sy; }
    }
}

static void tft_drawRect(ArduinoGFX *tft, int x, int y, int w, int h, uint16_t color)
{
    if(w <= 0 || h <= 0) return;
    tft_drawLine(tft, x, y, x + w - 1, y, color);
    tft_drawLine(tft, x, y + h - 1, x + w - 1, y + h - 1, color);
    tft_drawLine(tft, x, y, x, y + h - 1, color);
    tft_drawLine(tft, x + w - 1, y, x + w - 1, y + h - 1, color);
}

static void tft_fillRect(ArduinoGFX *tft, int x, int y, int w, int h, uint16_t color)
{
    if(w <= 0 || h <= 0) return;

    int x0 = x, y0 = y, x1 = x + w - 1, y1 = y + h - 1;
    if(x0 < 0) x0 = 0;
    if(y0 < 0) y0 = 0;
    if(x1 >= tft->width)  x1 = tft->width - 1;
    if(y1 >= tft->height) y1 = tft->height - 1;

    for(int yy = y0; yy <= y1; yy++) {
        uint8_t r = rgb565_r(color), g = rgb565_g(color), b = rgb565_b(color);
        uint8_t *row = tft->fb + (size_t)yy * (size_t)tft->stride_bytes + (size_t)x0 * 3u;
        for(int xx = x0; xx <= x1; xx++) {
            row[0] = b; row[1] = g; row[2] = r;
            row += 3;
        }
    }
}

static void tft_fillScreen(ArduinoGFX *tft, uint16_t color)
{
    tft_fillRect(tft, 0, 0, tft->width, tft->height, color);
}

static void tft_drawCircle(ArduinoGFX *tft, int x0, int y0, int r, uint16_t color)
{
    int x = 0;
    int y = r;
    int d = 1 - r;

    while(y >= x) {
        tft_drawPixel(tft, x0 + x, y0 + y, color);
        tft_drawPixel(tft, x0 + y, y0 + x, color);
        tft_drawPixel(tft, x0 - x, y0 + y, color);
        tft_drawPixel(tft, x0 - y, y0 + x, color);
        tft_drawPixel(tft, x0 + x, y0 - y, color);
        tft_drawPixel(tft, x0 + y, y0 - x, color);
        tft_drawPixel(tft, x0 - x, y0 - y, color);
        tft_drawPixel(tft, x0 - y, y0 - x, color);

        x++;
        if(d < 0) d += 2 * x + 1;
        else { y--; d += 2 * (x - y) + 1; }
    }
}

static void tft_fillCircle(ArduinoGFX *tft, int x0, int y0, int r, uint16_t color)
{
    /* draw horizontal spans */
    int x = 0;
    int y = r;
    int d = 1 - r;

    while(y >= x) {
        tft_drawLine(tft, x0 - y, y0 + x, x0 + y, y0 + x, color);
        tft_drawLine(tft, x0 - y, y0 - x, x0 + y, y0 - x, color);
        tft_drawLine(tft, x0 - x, y0 + y, x0 + x, y0 + y, color);
        tft_drawLine(tft, x0 - x, y0 - y, x0 + x, y0 - y, color);

        x++;
        if(d < 0) d += 2 * x + 1;
        else { y--; d += 2 * (x - y) + 1; }
    }
}

/* Triangle helpers */
static void tft_drawTriangle(ArduinoGFX *tft, int x0,int y0,int x1,int y1,int x2,int y2, uint16_t color)
{
    tft_drawLine(tft, x0,y0, x1,y1, color);
    tft_drawLine(tft, x1,y1, x2,y2, color);
    tft_drawLine(tft, x2,y2, x0,y0, color);
}

static void swap_int(int *a, int *b) { int t=*a; *a=*b; *b=t; }

static void tft_fillTriangle(ArduinoGFX *tft, int x0,int y0,int x1,int y1,int x2,int y2, uint16_t color)
{
    /* Sort by y */
    if(y0 > y1) { swap_int(&y0,&y1); swap_int(&x0,&x1); }
    if(y1 > y2) { swap_int(&y1,&y2); swap_int(&x1,&x2); }
    if(y0 > y1) { swap_int(&y0,&y1); swap_int(&x0,&x1); }

    if(y0 == y2) {
        /* all on same line */
        int minx = x0, maxx = x0;
        if(x1 < minx) minx = x1; if(x1 > maxx) maxx = x1;
        if(x2 < minx) minx = x2; if(x2 > maxx) maxx = x2;
        tft_drawLine(tft, minx, y0, maxx, y0, color);
        return;
    }

    int total_h = y2 - y0;

    for(int y = y0; y <= y2; y++) {
        bool second_half = y > y1 || y1 == y0;
        int segment_h = second_half ? (y2 - y1) : (y1 - y0);
        float alpha = (float)(y - y0) / (float)total_h;
        float beta  = (float)(y - (second_half ? y1 : y0)) / (float)segment_h;

        int ax = x0 + (int)roundf((x2 - x0) * alpha);
        int bx = second_half
            ? x1 + (int)roundf((x2 - x1) * beta)
            : x0 + (int)roundf((x1 - x0) * beta);

        if(ax > bx) swap_int(&ax, &bx);
        tft_drawLine(tft, ax, y, bx, y, color);
    }
}

/* Round rect helpers: quarter circle using midpoint, plus fills */
static void tft_drawRoundRect(ArduinoGFX *tft, int x, int y, int w, int h, int r, uint16_t color)
{
    if(w <= 0 || h <= 0) return;
    if(r < 0) r = 0;
    if(r > w/2) r = w/2;
    if(r > h/2) r = h/2;

    /* edges */
    tft_drawLine(tft, x + r, y, x + w - r - 1, y, color);
    tft_drawLine(tft, x + r, y + h - 1, x + w - r - 1, y + h - 1, color);
    tft_drawLine(tft, x, y + r, x, y + h - r - 1, color);
    tft_drawLine(tft, x + w - 1, y + r, x + w - 1, y + h - r - 1, color);

    /* corners: draw 4 quarter-circles */
    int cx, cy;
    int xx = 0, yy = r;
    int d = 1 - r;

    while(yy >= xx) {
        /* top-left */
        cx = x + r; cy = y + r;
        tft_drawPixel(tft, cx - yy, cy - xx, color);
        tft_drawPixel(tft, cx - xx, cy - yy, color);

        /* top-right */
        cx = x + w - r - 1; cy = y + r;
        tft_drawPixel(tft, cx + yy, cy - xx, color);
        tft_drawPixel(tft, cx + xx, cy - yy, color);

        /* bottom-left */
        cx = x + r; cy = y + h - r - 1;
        tft_drawPixel(tft, cx - yy, cy + xx, color);
        tft_drawPixel(tft, cx - xx, cy + yy, color);

        /* bottom-right */
        cx = x + w - r - 1; cy = y + h - r - 1;
        tft_drawPixel(tft, cx + yy, cy + xx, color);
        tft_drawPixel(tft, cx + xx, cy + yy, color);

        xx++;
        if(d < 0) d += 2 * xx + 1;
        else { yy--; d += 2 * (xx - yy) + 1; }
    }
}

static void tft_fillRoundRect(ArduinoGFX *tft, int x, int y, int w, int h, int r, uint16_t color)
{
    if(w <= 0 || h <= 0) return;
    if(r < 0) r = 0;
    if(r > w/2) r = w/2;
    if(r > h/2) r = h/2;

    /* middle rect */
    tft_fillRect(tft, x + r, y, w - 2*r, h, color);

    /* left & right rect strips */
    tft_fillRect(tft, x, y + r, r, h - 2*r, color);
    tft_fillRect(tft, x + w - r, y + r, r, h - 2*r, color);

    /* fill 4 quarter-circles by horizontal spans */
    int xx = 0, yy = r;
    int d = 1 - r;

    while(yy >= xx) {
        /* top spans */
        tft_drawLine(tft, x + r - yy, y + r - xx, x + w - r - 1 + yy, y + r - xx, color);
        tft_drawLine(tft, x + r - xx, y + r - yy, x + w - r - 1 + xx, y + r - yy, color);

        /* bottom spans */
        tft_drawLine(tft, x + r - yy, y + h - r - 1 + xx, x + w - r - 1 + yy, y + h - r - 1 + xx, color);
        tft_drawLine(tft, x + r - xx, y + h - r - 1 + yy, x + w - r - 1 + xx, y + h - r - 1 + yy, color);

        xx++;
        if(d < 0) d += 2 * xx + 1;
        else { yy--; d += 2 * (xx - yy) + 1; }
    }
}

/* ---------- Bitmap blit: RGB565 source ---------- */
static void tft_draw16bitRGBBitmap(ArduinoGFX *tft, int x, int y, const uint16_t *bitmap, int w, int h)
{
    if(!bitmap || w <= 0 || h <= 0) return;

    int x0 = x, y0 = y, x1 = x + w - 1, y1 = y + h - 1;
    if(x1 < 0 || y1 < 0 || x0 >= tft->width || y0 >= tft->height) return;

    int sx0 = 0, sy0 = 0;
    if(x0 < 0) { sx0 = -x0; x0 = 0; }
    if(y0 < 0) { sy0 = -y0; y0 = 0; }
    if(x1 >= tft->width)  x1 = tft->width - 1;
    if(y1 >= tft->height) y1 = tft->height - 1;

    int dw = x1 - x0 + 1;
    int dh = y1 - y0 + 1;

    for(int row = 0; row < dh; row++) {
        const uint16_t *src = bitmap + (size_t)(sy0 + row) * (size_t)w + (size_t)sx0;
        uint8_t *dst = tft->fb + (size_t)(y0 + row) * (size_t)tft->stride_bytes + (size_t)x0 * 3u;
        for(int col = 0; col < dw; col++) {
            uint16_t c = src[col];
            dst[0] = rgb565_b(c);
            dst[1] = rgb565_g(c);
            dst[2] = rgb565_r(c);
            dst += 3;
        }
    }
}

/* ---------- Text ---------- */
static void tft_setCursor(ArduinoGFX *tft, int x, int y) { tft->cursor_x = x; tft->cursor_y = y; }

static void tft_setTextColor(ArduinoGFX *tft, uint16_t fg, uint16_t bg)
{
    tft->text_fg = fg;
    tft->text_bg = bg;
    tft->text_bg_enabled = true;
}

static void tft_setTextColorNoBG(ArduinoGFX *tft, uint16_t fg)
{
    tft->text_fg = fg;
    tft->text_bg_enabled = false;
}

static void tft_setTextSize(ArduinoGFX *tft, int s) { tft->text_size = (s < 1) ? 1 : s; }

static void tft_setTextWrap(ArduinoGFX *tft, bool wrap) { tft->text_wrap = wrap; }

static void draw_char(ArduinoGFX *tft, int x, int y, char c)
{
    if((unsigned char)c < 0x20 || (unsigned char)c > 0x7F) c = '?';
    int idx = ((int)(unsigned char)c - 0x20) * 5;

    int size = tft->text_size;
    int char_w = 6 * size; /* 5 columns + 1 space */
    int char_h = 8 * size; /* 7 rows + 1 row spacing */

    /* background fill for char cell (optional) */
    if(tft->text_bg_enabled) {
        tft_fillRect(tft, x, y, char_w, char_h, tft->text_bg);
    }

    for(int col = 0; col < 5; col++) {
        uint8_t line = font5x7[idx + col];
        for(int row = 0; row < 7; row++) {
            if(line & (1u << row)) {
                if(size == 1) {
                    tft_drawPixel(tft, x + col, y + row, tft->text_fg);
                } else {
                    tft_fillRect(tft, x + col*size, y + row*size, size, size, tft->text_fg);
                }
            }
        }
    }
}

static void tft_print(ArduinoGFX *tft, const char *s)
{
    if(!s) return;

    int size = tft->text_size;
    int char_w = 6 * size;
    int char_h = 8 * size;

    while(*s) {
        char c = *s++;
        if(c == '\n') {
            tft->cursor_x = 0;
            tft->cursor_y += char_h;
            continue;
        }
        if(c == '\r') continue;

        if(tft->text_wrap && (tft->cursor_x + char_w > tft->width)) {
            tft->cursor_x = 0;
            tft->cursor_y += char_h;
        }

        draw_char(tft, tft->cursor_x, tft->cursor_y, c);
        tft->cursor_x += char_w;
    }
}

/* ---------- Demo content ---------- */
static uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b)
{
    return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | ((b & 0xF8) >> 3));
}

static void demo(ArduinoGFX *tft)
{
    /* Colors */
    uint16_t BLACK = 0x0000;
    uint16_t WHITE = 0xFFFF;
    uint16_t RED   = rgb565(255,0,0);
    uint16_t GREEN = rgb565(0,255,0);
    uint16_t BLUE  = rgb565(0,0,255);
    uint16_t YELL  = rgb565(255,255,0);
    uint16_t CYAN  = rgb565(0,255,255);
    uint16_t MAG   = rgb565(255,0,255);
    uint16_t GRAY  = rgb565(80,80,80);

    tft_fillScreen(tft, BLACK);

    /* Title text */
    tft_setCursor(tft, 10, 10);
    tft_setTextSize(tft, 2);
    tft_setTextColor(tft, WHITE, BLACK);
    tft_print(tft, "ArduinoGFX-like Demo\n");

    tft_setTextSize(tft, 1);
    tft_setCursor(tft, 10, 40);
    tft_setTextColorNoBG(tft, CYAN);
    tft_print(tft, "pixels/lines/rect/circle/triangle/roundrect/bitmap/text");

    /* Pixel test */
    for(int i=0;i<200;i++) {
        tft_drawPixel(tft, 10 + i, 60 + (i%10), (i&1)?YELL:MAG);
    }

    /* Lines */
    tft_drawLine(tft, 20, 90, 300, 120, RED);
    tft_drawLine(tft, 20, 120, 300, 90, GREEN);
    tft_drawLine(tft, 20, 105, 300, 105, BLUE);

    /* Rects */
    tft_drawRect(tft, 330, 80, 120, 80, WHITE);
    tft_fillRect(tft, 460, 80, 150, 80, GRAY);
    tft_drawRect(tft, 460, 80, 150, 80, YELL);

    /* Circles */
    tft_drawCircle(tft, 110, 210, 45, CYAN);
    tft_fillCircle(tft, 230, 210, 45, BLUE);
    tft_drawCircle(tft, 230, 210, 45, WHITE);

    /* Round rects */
    tft_drawRoundRect(tft, 330, 180, 120, 70, 12, MAG);
    tft_fillRoundRect(tft, 470, 180, 140, 70, 18, GREEN);
    tft_drawRoundRect(tft, 470, 180, 140, 70, 18, WHITE);

    /* Triangles */
    tft_drawTriangle(tft, 60, 330, 10, 420, 160, 420, YELL);
    tft_fillTriangle(tft, 240, 330, 190, 420, 340, 420, RED);
    tft_drawTriangle(tft, 240, 330, 190, 420, 340, 420, WHITE);

    /* Bitmap demo (RGB565) - make a tiny gradient tile and blit */
    const int bw = 80, bh = 60;
    uint16_t *bmp = (uint16_t*)malloc((size_t)bw * (size_t)bh * sizeof(uint16_t));
    for(int y=0;y<bh;y++) {
        for(int x=0;x<bw;x++) {
            uint8_t r = (uint8_t)(x * 255 / (bw-1));
            uint8_t g = (uint8_t)(y * 255 / (bh-1));
            uint8_t b = (uint8_t)(255 - r/2);
            bmp[y*bw + x] = rgb565(r,g,b);
        }
    }
    tft_draw16bitRGBBitmap(tft, 520, 300, bmp, bw, bh);
    tft_drawRect(tft, 520, 300, bw, bh, WHITE);
    free(bmp);

    /* Text wrap & sizes */
    tft_setCursor(tft, 10, 440);
    tft_setTextSize(tft, 1);
    tft_setTextWrap(tft, true);
    tft_setTextColor(tft, WHITE, BLACK);
    tft_print(tft, "Wrap ON: This line should wrap near the right edge. 1234567890 ABCDEFGHIJ");

    tft_flush(tft);
}

/* ---------- Main ---------- */
int main(void)
{
    ArduinoGFX tft = {
        .width = FB_WIDTH,
        .height = FB_HEIGHT,
        .stride_bytes = FB_STRIDE_BYTES,
        .phys_base = FB_BASE_PHYS,
        .fb = NULL,
        .map_base = NULL,
        .map_bytes = 0
    };

    if(!tft_begin(&tft)) {
        fprintf(stderr, "Failed to init framebuffer mapping. Check sudo, FB_BASE_PHYS, FB_STRIDE_BYTES.\n");
        return 1;
    }

    demo(&tft);

    /* Keep image on screen */
    for(;;) sleep(1);

    unmap_fb(&tft);
    return 0;
}
