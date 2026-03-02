#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <unistd.h>
#include <time.h>
#include <math.h>

#include "arduino_gfx.h"

/* ------------------- USER SETTINGS ------------------- */
#define FB_WIDTH           640
#define FB_HEIGHT          480
#define FB_STRIDE_BYTES    (FB_WIDTH * 3)       /* adjust if padded */
#define FB_BASE_PHYS       0x15a00000ULL        /* CHANGE THIS */
/* ----------------------------------------------------- */

#define BENCH_FLUSH_EACH_CASE 1

static inline double now_s(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

/* quick RNG */
static uint32_t rng_state = 0x12345678u;
static inline uint32_t xorshift32(void)
{
    uint32_t x = rng_state;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    rng_state = x;
    return x;
}
static inline int irand(int max_excl){ return (int)(xorshift32() % (uint32_t)max_excl); }

static void demo(ArduinoGFX *tft)
{
    uint16_t BLACK = 0x0000, WHITE = 0xFFFF;
    uint16_t RED = ArduinoGFX_rgb565(255,0,0);
    uint16_t GREEN = ArduinoGFX_rgb565(0,255,0);
    uint16_t BLUE = ArduinoGFX_rgb565(0,0,255);
    uint16_t CYAN = ArduinoGFX_rgb565(0,255,255);
    uint16_t MAG = ArduinoGFX_rgb565(255,0,255);
    uint16_t YELL = ArduinoGFX_rgb565(255,255,0);
    uint16_t GRAY = ArduinoGFX_rgb565(80,80,80);

    tft->fillScreen(tft, BLACK);

    tft->setCursor(tft, 10, 10);
    tft->setTextSize(tft, 2);
    tft->setTextColor(tft, WHITE, BLACK);
    tft->print(tft, "ArduinoGFX C Object Demo\n");

    tft->setTextSize(tft, 1);
    tft->setTextColorNoBG(tft, CYAN);
    tft->setCursor(tft, 10, 40);
    tft->print(tft, "pixels/lines/rect/circle/triangle/roundrect/bitmap/text");

    for(int i=0;i<200;i++) tft->drawPixel(tft, 10+i, 60+(i%10), (i&1)?YELL:MAG);

    tft->drawLine(tft, 20, 90, 300, 120, RED);
    tft->drawLine(tft, 20, 120, 300, 90, GREEN);
    tft->drawLine(tft, 20, 105, 300, 105, BLUE);

    tft->drawRect(tft, 330, 80, 120, 80, WHITE);
    tft->fillRect(tft, 460, 80, 150, 80, GRAY);
    tft->drawRect(tft, 460, 80, 150, 80, YELL);

    tft->drawCircle(tft, 110, 210, 45, CYAN);
    tft->fillCircle(tft, 230, 210, 45, BLUE);
    tft->drawCircle(tft, 230, 210, 45, WHITE);

    tft->drawRoundRect(tft, 330, 180, 120, 70, 12, MAG);
    tft->fillRoundRect(tft, 470, 180, 140, 70, 18, GREEN);
    tft->drawRoundRect(tft, 470, 180, 140, 70, 18, WHITE);

    tft->drawTriangle(tft, 60, 330, 10, 420, 160, 420, YELL);
    tft->fillTriangle(tft, 240, 330, 190, 420, 340, 420, RED);
    tft->drawTriangle(tft, 240, 330, 190, 420, 340, 420, WHITE);

    /* bitmap (RGB565) */
    const int bw=80, bh=60;
    uint16_t *bmp = (uint16_t*)malloc((size_t)bw*(size_t)bh*sizeof(uint16_t));
    for(int y=0;y<bh;y++) for(int x=0;x<bw;x++) {
        uint8_t r=(uint8_t)(x*255/(bw-1));
        uint8_t g=(uint8_t)(y*255/(bh-1));
        uint8_t b=(uint8_t)(255 - r/2);
        bmp[y*bw+x]=ArduinoGFX_rgb565(r,g,b);
    }
    tft->draw16bitRGBBitmap(tft, 520, 300, bmp, bw, bh);
    tft->drawRect(tft, 520, 300, bw, bh, WHITE);
    free(bmp);

    tft->setCursor(tft, 10, 440);
    tft->setTextSize(tft, 1);
    tft->setTextWrap(tft, true);
    tft->setTextColor(tft, WHITE, BLACK);
    tft->print(tft, "Wrap ON: This line should wrap near the right edge. 1234567890 ABCDEFGHIJ");

    tft->flush(tft);
}

static void report_ops(const char *name, double sec, double ops)
{
    double ops_s = (sec > 0) ? (ops / sec) : 0;
    printf("%-22s  %8.3f s   %12.2f ops/s\n", name, sec, ops_s);
}
static void report_mpix(const char *name, double sec, double pixels)
{
    double mpix_s = (sec > 0) ? (pixels / sec) / 1e6 : 0;
    printf("%-22s  %8.3f s   %12.2f MPix/s\n", name, sec, mpix_s);
}

static void benchmarks(ArduinoGFX *tft)
{
    uint16_t BLACK=0x0000, WHITE=0xFFFF;
    uint16_t RED=ArduinoGFX_rgb565(255,0,0);
    uint16_t GREEN=ArduinoGFX_rgb565(0,255,0);
    uint16_t BLUE=ArduinoGFX_rgb565(0,0,255);
    uint16_t CYAN=ArduinoGFX_rgb565(0,255,255);
    uint16_t MAG=ArduinoGFX_rgb565(255,0,255);
    uint16_t YELL=ArduinoGFX_rgb565(255,255,0);

    printf("\n=== GFX Speed Test ===\n");
    printf("Framebuffer: %dx%d stride=%d B (BGR888)\n", FB_WIDTH, FB_HEIGHT, FB_STRIDE_BYTES);
#if BENCH_FLUSH_EACH_CASE
    printf("Bench flush: ON\n");
#else
    printf("Bench flush: OFF\n");
#endif
    printf("----------------------\n");

    /* fillScreen throughput */
    {
        const int iters=50;
        double t0=now_s();
        for(int i=0;i<iters;i++) tft->fillScreen(tft, (i&1)?BLACK:BLUE);
#if BENCH_FLUSH_EACH_CASE
        tft->flush(tft);
#endif
        double t1=now_s();
        report_mpix("fillScreen", t1-t0, (double)FB_WIDTH*(double)FB_HEIGHT*(double)iters);
    }

    /* drawPixel */
    {
        const int n=300000;
        double t0=now_s();
        for(int i=0;i<n;i++) tft->drawPixel(tft, irand(FB_WIDTH), irand(FB_HEIGHT), (uint16_t)xorshift32());
#if BENCH_FLUSH_EACH_CASE
        tft->flush(tft);
#endif
        double t1=now_s();
        report_ops("drawPixel (rand)", t1-t0, (double)n);
    }

    /* drawLine */
    {
        const int n=20000;
        double t0=now_s();
        for(int i=0;i<n;i++) tft->drawLine(tft, irand(FB_WIDTH), irand(FB_HEIGHT), irand(FB_WIDTH), irand(FB_HEIGHT), (i&1)?RED:GREEN);
#if BENCH_FLUSH_EACH_CASE
        tft->flush(tft);
#endif
        double t1=now_s();
        report_ops("drawLine (rand)", t1-t0, (double)n);
    }

    /* drawRect / fillRect */
    {
        const int n=20000;
        double t0=now_s();
        for(int i=0;i<n;i++) {
            int w=5+irand(120), h=5+irand(120);
            tft->drawRect(tft, irand(FB_WIDTH), irand(FB_HEIGHT), w, h, WHITE);
        }
#if BENCH_FLUSH_EACH_CASE
        tft->flush(tft);
#endif
        double t1=now_s();
        report_ops("drawRect (rand)", t1-t0, (double)n);
    }
    {
        const int n=8000;
        double t0=now_s();
        for(int i=0;i<n;i++) {
            int w=10+irand(200), h=10+irand(200);
            tft->fillRect(tft, irand(FB_WIDTH), irand(FB_HEIGHT), w, h, (i&1)?MAG:CYAN);
        }
#if BENCH_FLUSH_EACH_CASE
        tft->flush(tft);
#endif
        double t1=now_s();
        report_ops("fillRect (rand)", t1-t0, (double)n);
    }

    /* circles */
    {
        const int n=12000;
        double t0=now_s();
        for(int i=0;i<n;i++) tft->drawCircle(tft, irand(FB_WIDTH), irand(FB_HEIGHT), 2+irand(60), YELL);
#if BENCH_FLUSH_EACH_CASE
        tft->flush(tft);
#endif
        double t1=now_s();
        report_ops("drawCircle (rand)", t1-t0, (double)n);
    }
    {
        const int n=4000;
        double t0=now_s();
        for(int i=0;i<n;i++) tft->fillCircle(tft, irand(FB_WIDTH), irand(FB_HEIGHT), 3+irand(80), (i&1)?GREEN:BLUE);
#if BENCH_FLUSH_EACH_CASE
        tft->flush(tft);
#endif
        double t1=now_s();
        report_ops("fillCircle (rand)", t1-t0, (double)n);
    }

    /* round rects */
    {
        const int n=9000;
        double t0=now_s();
        for(int i=0;i<n;i++) {
            int w=10+irand(200), h=10+irand(160), r=2+irand(30);
            tft->drawRoundRect(tft, irand(FB_WIDTH), irand(FB_HEIGHT), w, h, r, WHITE);
        }
#if BENCH_FLUSH_EACH_CASE
        tft->flush(tft);
#endif
        double t1=now_s();
        report_ops("drawRoundRect", t1-t0, (double)n);
    }
    {
        const int n=3500;
        double t0=now_s();
        for(int i=0;i<n;i++) {
            int w=20+irand(260), h=20+irand(200), r=3+irand(40);
            tft->fillRoundRect(tft, irand(FB_WIDTH), irand(FB_HEIGHT), w, h, r, (i&1)?CYAN:MAG);
        }
#if BENCH_FLUSH_EACH_CASE
        tft->flush(tft);
#endif
        double t1=now_s();
        report_ops("fillRoundRect", t1-t0, (double)n);
    }

    /* triangles */
    {
        const int n=15000;
        double t0=now_s();
        for(int i=0;i<n;i++) {
            tft->drawTriangle(tft, irand(FB_WIDTH), irand(FB_HEIGHT),
                                   irand(FB_WIDTH), irand(FB_HEIGHT),
                                   irand(FB_WIDTH), irand(FB_HEIGHT), WHITE);
        }
#if BENCH_FLUSH_EACH_CASE
        tft->flush(tft);
#endif
        double t1=now_s();
        report_ops("drawTriangle", t1-t0, (double)n);
    }
    {
        const int n=5000;
        double t0=now_s();
        for(int i=0;i<n;i++) {
            tft->fillTriangle(tft, irand(FB_WIDTH), irand(FB_HEIGHT),
                                   irand(FB_WIDTH), irand(FB_HEIGHT),
                                   irand(FB_WIDTH), irand(FB_HEIGHT), (i&1)?RED:GREEN);
        }
#if BENCH_FLUSH_EACH_CASE
        tft->flush(tft);
#endif
        double t1=now_s();
        report_ops("fillTriangle", t1-t0, (double)n);
    }

    /* bitmap blit */
    {
        const int bw=160, bh=120;
        uint16_t *bmp = (uint16_t*)malloc((size_t)bw*(size_t)bh*sizeof(uint16_t));
        for(int y=0;y<bh;y++) for(int x=0;x<bw;x++)
            bmp[y*bw+x] = ArduinoGFX_rgb565((uint8_t)(x*255/(bw-1)), (uint8_t)(y*255/(bh-1)), 200);

        const int n=300;
        double t0=now_s();
        for(int i=0;i<n;i++) tft->draw16bitRGBBitmap(tft, irand(FB_WIDTH)-bw/2, irand(FB_HEIGHT)-bh/2, bmp, bw, bh);
#if BENCH_FLUSH_EACH_CASE
        tft->flush(tft);
#endif
        double t1=now_s();
        report_mpix("drawRGB565Bitmap", t1-t0, (double)bw*(double)bh*(double)n);

        free(bmp);
    }

    /* print */
    {
        tft->fillScreen(tft, BLACK);
        tft->setTextWrap(tft, true);
        tft->setTextSize(tft, 1);
        tft->setTextColor(tft, WHITE, BLACK);

        char block[2048];
        size_t pos=0;
        for(int i=0;i<60;i++) {
            pos += (size_t)snprintf(block+pos, sizeof(block)-pos,
                                    "Line %02d: The quick brown fox jumps over the lazy dog 1234567890\n", i);
            if(pos >= sizeof(block)-1) break;
        }

        const int n=60;
        double t0=now_s();
        for(int i=0;i<n;i++) {
            tft->setCursor(tft, 0, 0);
            tft->print(tft, block);
        }
#if BENCH_FLUSH_EACH_CASE
        tft->flush(tft);
#endif
        double t1=now_s();
        report_ops("print (text block)", t1-t0, (double)n);
    }

    printf("----------------------\nDone.\n\n");
}

int main(void)
{
    ArduinoGFX *tft = ArduinoGFX_create(FB_WIDTH, FB_HEIGHT, FB_STRIDE_BYTES, FB_BASE_PHYS);
    if(!tft) {
        fprintf(stderr, "ArduinoGFX_create failed\n");
        return 1;
    }

    if(!tft->begin(tft)) {
        fprintf(stderr, "tft->begin failed. Check sudo, FB_BASE_PHYS, FB_STRIDE_BYTES.\n");
        ArduinoGFX_destroy(tft);
        return 1;
    }

    demo(tft);
    sleep(1);
//    benchmarks(tft);

    /* keep display */
    for(;;) sleep(1);

    /* not reached */
    tft->end(tft);
    ArduinoGFX_destroy(tft);
    return 0;
}
