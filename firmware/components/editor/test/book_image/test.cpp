/* Host test of book_image.cpp. See run.sh. */
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "lvgl.h"
#include "book_image.h"

/* The book: files of the current folder. */
extern "C" void *editor_book_read_file(const char *name, size_t *len)
{
    FILE *f = fopen(name, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    void *p = malloc((size_t)n);
    *len = fread(p, 1, (size_t)n, f);
    fclose(f);
    return p;
}
#include <cstdarg>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
static int s_delays;
extern "C" void vTaskDelay(TickType_t) { s_delays++; }
extern "C" TickType_t xTaskGetTickCount(void) { static TickType_t t; return t += 10; }
extern "C" { int linux_log_level = 0; }   /* quiet */
extern "C" void linux_log(int, const char *, const char *, ...) {}
extern "C" size_t heap_caps_get_largest_free_block(uint32_t) { return 64u << 20; }
extern "C" size_t heap_caps_get_free_size(uint32_t) { return 64u << 20; }
extern "C" size_t heap_caps_get_total_size(uint32_t) { return 64u << 20; }

static uint16_t px(const lv_image_dsc_t *d, int x, int y)
{
    return ((const uint16_t *)d->data)[(size_t)y * d->header.w + x];
}
static int r5(uint16_t c) { return c >> 11; }
static int b5(uint16_t c) { return c & 0x1F; }

int main(void)
{
    lv_init();

    /* Scaled to fit 400 x 300, colours kept, the box filter averaging. */
    book_image_t *a = book_image_acquire("book", "base.jpg", 400, 300, false);
    const lv_image_dsc_t *d = book_image_dsc(a);
    assert(d && d->header.w == 400 && d->header.h == 300);
    assert(d->header.cf == LV_COLOR_FORMAT_RGB565 && d->header.stride == 800);
    assert(r5(px(d, 50, 50)) > 28 && b5(px(d, 50, 50)) < 4);     /* red */
    assert(b5(px(d, 350, 50)) > 28 && r5(px(d, 350, 50)) < 4);   /* blue */
    assert(px(d, 200, 150) > 0xE000);                             /* white bar */

    /* A large one: decoded at 1/4 by TJpgDec, pausing for other tasks. */
    book_image_t *big = book_image_acquire("book", "big.jpg", 400, 300, false);
    d = book_image_dsc(big);
    assert(d && d->header.w == 400 && d->header.h == 300);
    assert(r5(px(d, 50, 50)) > 28 && b5(px(d, 50, 50)) < 4);
    assert(b5(px(d, 350, 50)) > 28 && r5(px(d, 350, 50)) < 4);
    assert(px(d, 200, 150) > 0xE000);
    assert(s_delays > 0);
    book_image_release(big);
    d = book_image_dsc(a);

    /* Descaled with the detail kept: the gradient's brightness follows
     * x everywhere (TJpgDec once cut full-size MCUs into the scaled
     * rectangles, giving short streaks). */
    for (const char *gname : { "grad.jpg", "gray.jpg" }) {
    book_image_t *gr = book_image_acquire("book", gname, 400, 300, false);
    d = book_image_dsc(gr);
    assert(d && d->header.w == 400 && d->header.h == 300);
    for (int y = 0; y < 300; y += 7)
        for (int x = 0; x < 400; x++) {
            int g6 = (px(d, x, y) >> 5) & 0x3F;
            int want = x * 63 / 399;
            if (g6 - want > 3 || want - g6 > 3) {
                fprintf(stderr, "%s at %d,%d: %d, want %d\n", gname, x, y, g6, want);
                assert(0);
            }
        }
    book_image_release(gr);
    }
    d = book_image_dsc(a);

    /* The same request comes from the cache; a different box decodes. */
    assert(book_image_acquire("book", "base.jpg", 400, 300, false) == a);
    book_image_t *n = book_image_acquire("book", "base.jpg", 100, 1000, false);
    assert(n && n != a && book_image_dsc(n)->header.w == 100 && book_image_dsc(n)->header.h == 75);

    /* Never enlarged. */
    book_image_t *s = book_image_acquire("book", "small.png", 400, 300, false);
    assert(s && book_image_dsc(s)->header.w == 40 && book_image_dsc(s)->header.h == 20);

    /* PNG transparency over white; mono: only black and white, dithered. */
    book_image_t *p = book_image_acquire("book", "alpha.png", 400, 300, true);
    d = book_image_dsc(p);
    assert(d && d->header.w == 100 && d->header.h == 50);
    assert(px(d, 10, 10) == 0x0000 && px(d, 90, 10) == 0xFFFF);
    book_image_t *g = book_image_acquire("book", "small.png", 400, 300, true);
    d = book_image_dsc(g);
    int black = 0;
    for (int y = 0; y < 20; y++)
        for (int x = 0; x < 40; x++) {
            uint16_t c = px(d, x, y);
            assert(c == 0 || c == 0xFFFF);
            black += c == 0;
        }
    assert(black > 300 && black < 500);   /* 50 % grey: about half */

    /* Not decodable: NULL, also from the cache the second time. */
    assert(!book_image_acquire("book", "prog.jpg", 400, 300, false));
    assert(!book_image_acquire("book", "prog.jpg", 400, 300, false));
    assert(!book_image_acquire("book", "not.gif", 400, 300, false));
    assert(!book_image_acquire("book", "missing.jpg", 400, 300, false));

    /* The cache drops unreferenced pictures when it is full; referenced
     * ones stay valid. */
    const lv_image_dsc_t *keep = book_image_dsc(a);
    book_image_release(n);
    for (int k = 0; k < 40; k++) {
        book_image_t *t = book_image_acquire("book", "base.jpg", 300 + k, 300, false);
        assert(t);
        book_image_release(t);
    }
    assert(book_image_dsc(a) == keep && px(keep, 50, 50) == px(keep, 50, 50));
    assert(r5(px(keep, 50, 50)) > 28);
    book_image_release(a);
    book_image_release(a);
    book_image_release(s);
    book_image_release(p);
    book_image_release(g);
    printf("book_image host test: OK\n");
    return 0;
}
