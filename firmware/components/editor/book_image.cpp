/* book_image.cpp -- pictures of EPUB books. See private_include/book_image.h.
 *
 * JPEG goes through LVGL's TJpgDec, which hands out one MCU (8 or 16
 * pixels square) at a time in raster order; each source pixel is added
 * to the output pixel it falls on (a box filter), and the accumulators
 * cover only the few output rows the current MCU row can reach, so a
 * large photo needs no more memory than its scaled result. Baseline
 * JPEG only (TJpgDec has no progressive decoding). PNG goes through
 * LVGL's LodePNG, which decodes the whole picture (RGBA) first, so it
 * is limited in size; transparency is composed over white. Monochrome
 * displays get Floyd-Steinberg dithering to pure black and white, which
 * the display drivers' 1-bit conversion keeps as it is.
 *
 * Decoded pictures stay cached (LRU, BOOK_IMAGE_CACHE_BYTES), keyed by
 * book, path, box and mono; one is never freed while a reference to it
 * is held (an image line on screen). */
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <esp_heap_caps.h>

#include "lvgl.h"
#include "book_jpeg.h"      /* TJpgDec, not the ROM copy */
/* LVGL's lodepng.h adds C++ templates inside its extern "C" block when
 * included from C++: declare the one call used here instead. In LVGL's
 * copy *out is an lv_draw_buf_t (created ARGB8888, filled with RGBA
 * bytes; freed with lv_draw_buf_destroy()), not a plain buffer. */
extern "C" unsigned lodepng_decode32(unsigned char **out, unsigned *w, unsigned *h,
                                     const unsigned char *in, size_t insize);

#include "book_image.h"
#include "editor.h"

static const char *TAG = "BookImage";

#define BOOK_IMAGE_CACHE_BYTES (1536u * 1024u)  /* decoded pictures kept */
#define BOOK_IMAGE_MAX_ENTRIES 16
#define PNG_MAX_PIXELS         (4u * 1024u * 1024u)
#define JPEG_POOL_SIZE         8192   /* TJpgDec tables and work buffer */

struct book_image {
    std::string    key;
    lv_image_dsc_t dsc;
    uint16_t      *pixels;     /* RGB565; NULL for a failed decode */
    size_t         bytes;
    int            refs;
    uint32_t       last_use;
};

static book_image_t *s_cache[BOOK_IMAGE_MAX_ENTRIES];
static uint32_t      s_clock;

static void *ps_alloc(size_t n)
{
    void *p = heap_caps_malloc(n ? n : 1, MALLOC_CAP_SPIRAM);
    return p ? p : malloc(n ? n : 1);
}

static inline uint16_t rgb565(int r, int g, int b)
{
    return (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
}

/* Fit w x h into max_w x max_h, never enlarging. */
static void fit(int w, int h, int max_w, int max_h, int *ow, int *oh)
{
    if (max_w < 1) max_w = 1;
    if (max_h < 1) max_h = 1;
    if (w <= max_w && h <= max_h) { *ow = w; *oh = h; return; }
    if ((int64_t)w * max_h > (int64_t)h * max_w) {      /* width limits */
        *ow = max_w;
        *oh = (int)((int64_t)h * max_w / w);
    } else {
        *oh = max_h;
        *ow = (int)((int64_t)w * max_h / h);
    }
    if (*ow < 1) *ow = 1;
    if (*oh < 1) *oh = 1;
}

/* ---- JPEG ---- */

struct jpeg_ctx {
    const uint8_t *data;
    size_t         len, pos;
    int            src_w, src_h, out_w, out_h;
    uint32_t      *acc;        /* acc_rows x out_w x {r, g, b, n} */
    int            acc_y0, acc_rows;
    int            cur_top;
    uint16_t      *out;
    TickType_t     yielded;    /* tick of the last pause */
};

static size_t jpeg_in(JDEC *jd, uint8_t *buf, size_t n)
{
    jpeg_ctx *c = (jpeg_ctx *)jd->device;
    size_t left = c->len - c->pos;
    if (n > left) n = left;
    if (buf) memcpy(buf, c->data + c->pos, n);
    c->pos += n;
    return n;
}

/* Write output rows [acc_y0, upto) and move the window down. */
static void jpeg_flush(jpeg_ctx *c, int upto)
{
    if (upto > c->out_h) upto = c->out_h;
    while (c->acc_y0 < upto) {
        uint32_t *a = c->acc;
        uint16_t *o = c->out + (size_t)c->acc_y0 * c->out_w;
        for (int x = 0; x < c->out_w; x++, a += 4) {
            uint32_t n = a[3] ? a[3] : 1;
            o[x] = rgb565((int)(a[0] / n), (int)(a[1] / n), (int)(a[2] / n));
        }
        memmove(c->acc, c->acc + (size_t)c->out_w * 4,
                (size_t)(c->acc_rows - 1) * c->out_w * 4 * sizeof(uint32_t));
        memset(c->acc + (size_t)(c->acc_rows - 1) * c->out_w * 4, 0,
               (size_t)c->out_w * 4 * sizeof(uint32_t));
        c->acc_y0++;
    }
}

static int jpeg_out(JDEC *jd, void *bitmap, JRECT *r)
{
    jpeg_ctx *c = (jpeg_ctx *)jd->device;
    if (r->top != c->cur_top) {
        /* A new MCU row: every output row fed only by rows above it is
         * complete. */
        c->cur_top = r->top;
        jpeg_flush(c, (int)((int64_t)r->top * c->out_h / c->src_h));
        /* A large photo takes seconds on a slow chip (the ESP32-C61):
         * let the lower-priority tasks run, or the task watchdog fires
         * on IDLE. */
        TickType_t now = xTaskGetTickCount();
        if (now - c->yielded >= pdMS_TO_TICKS(50)) {
            vTaskDelay(1);
            c->yielded = xTaskGetTickCount();
        }
    }
    /* JD_FORMAT 0: 24-bit pixels, stored B, G, R. */
    const uint8_t *p = (const uint8_t *)bitmap;
    for (int y = r->top; y <= r->bottom; y++) {
        int oy = (int)((int64_t)y * c->out_h / c->src_h) - c->acc_y0;
        if (oy < 0) oy = 0;
        if (oy >= c->acc_rows) oy = c->acc_rows - 1;
        uint32_t *row = c->acc + (size_t)oy * c->out_w * 4;
        for (int x = r->left; x <= r->right; x++, p += 3) {
            int ox = (int)((int64_t)x * c->out_w / c->src_w);
            if (ox >= c->out_w) ox = c->out_w - 1;
            uint32_t *a = row + (size_t)ox * 4;
            a[0] += p[2]; a[1] += p[1]; a[2] += p[0]; a[3]++;
        }
    }
    return 1;
}

static uint16_t *decode_jpeg(const uint8_t *data, size_t len, int max_w, int max_h,
                             int *ow, int *oh)
{
    void *pool = heap_caps_malloc(JPEG_POOL_SIZE, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!pool) pool = ps_alloc(JPEG_POOL_SIZE);
    JDEC *jd = (JDEC *)ps_alloc(sizeof(JDEC));
    jpeg_ctx c = {};
    c.data = data;
    c.len = len;
    uint16_t *res = NULL;
    if (pool && jd && jd_prepare(jd, jpeg_in, pool, JPEG_POOL_SIZE, &c) == JDR_OK) {
        fit(jd->width, jd->height, max_w, max_h, &c.out_w, &c.out_h);
        /* Let TJpgDec descale (1/2, 1/4: much less work) as far as the
         * result stays at least the size wanted; the box filter does the
         * rest. Not 1/8: LVGL's copy of TJpgDec (tjpgd/) lacks the
         * output code of that scale. */
        uint8_t scale = 0;
        while (scale < 2 && (jd->width >> (scale + 1)) >= c.out_w &&
               (jd->height >> (scale + 1)) >= c.out_h) scale++;
        c.src_w = (jd->width + (1 << scale) - 1) >> scale;
        c.src_h = (jd->height + (1 << scale) - 1) >> scale;
        int mcu_h = (jd->msy * 8) >> scale;
        if (mcu_h < 1) mcu_h = 1;
        c.acc_rows = (int)((int64_t)mcu_h * c.out_h / c.src_h) + 3;
        c.acc = (uint32_t *)ps_alloc((size_t)c.acc_rows * c.out_w * 4 * sizeof(uint32_t));
        c.out = (uint16_t *)ps_alloc((size_t)c.out_w * c.out_h * 2);
        c.cur_top = 0;
        c.yielded = xTaskGetTickCount();
        if (c.acc && c.out) {
            memset(c.acc, 0, (size_t)c.acc_rows * c.out_w * 4 * sizeof(uint32_t));
            JRESULT jr = jd_decomp(jd, jpeg_out, scale);
            if (jr == JDR_OK) {
                jpeg_flush(&c, c.out_h);
                res = c.out;
                c.out = NULL;
                *ow = c.out_w;
                *oh = c.out_h;
            } else {
                ESP_LOGW(TAG, "JPEG decode failed (%d)", (int)jr);
            }
        }
        heap_caps_free(c.acc);
        heap_caps_free(c.out);
    } else {
        ESP_LOGW(TAG, "JPEG not supported (progressive, CMYK or damaged)");
    }
    heap_caps_free(jd);
    heap_caps_free(pool);
    return res;
}

/* ---- PNG ---- */

static uint16_t *decode_png(const uint8_t *data, size_t len, int max_w, int max_h,
                            int *ow, int *oh)
{
    if (len < 24) return NULL;
    uint32_t w = (uint32_t)data[16] << 24 | (uint32_t)data[17] << 16 | data[18] << 8 | data[19];
    uint32_t h = (uint32_t)data[20] << 24 | (uint32_t)data[21] << 16 | data[22] << 8 | data[23];
    /* LodePNG holds the whole picture as RGBA, next to its scanlines. */
    size_t room = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM);
    if (!w || !h || (uint64_t)w * h > PNG_MAX_PIXELS ||
        (uint64_t)w * h * 4 + 256 * 1024 > room) {
        ESP_LOGW(TAG, "PNG too large (%ux%u)", (unsigned)w, (unsigned)h);
        return NULL;
    }
    unsigned char *res = NULL;
    unsigned dw = 0, dh = 0;
    unsigned err = lodepng_decode32(&res, &dw, &dh, data, len);
    lv_draw_buf_t *buf = (lv_draw_buf_t *)res;
    if (err || !buf || !buf->data || buf->header.w != dw || buf->header.h != dh) {
        ESP_LOGW(TAG, "PNG decode failed (%u)", err);
        if (buf) lv_draw_buf_destroy(buf);
        return NULL;
    }
    const unsigned char *rgba = buf->data;
    size_t stride = buf->header.stride;
    int out_w, out_h;
    fit((int)dw, (int)dh, max_w, max_h, &out_w, &out_h);
    uint16_t *out = (uint16_t *)ps_alloc((size_t)out_w * out_h * 2);
    if (out) {
        for (int oy = 0; oy < out_h; oy++) {
            int y0 = (int)((int64_t)oy * dh / out_h), y1 = (int)((int64_t)(oy + 1) * dh / out_h);
            if (y1 <= y0) y1 = y0 + 1;
            for (int ox = 0; ox < out_w; ox++) {
                int x0 = (int)((int64_t)ox * dw / out_w), x1 = (int)((int64_t)(ox + 1) * dw / out_w);
                if (x1 <= x0) x1 = x0 + 1;
                uint32_t sr = 0, sg = 0, sb = 0, n = 0;
                for (int y = y0; y < y1; y++) {
                    const unsigned char *p = rgba + (size_t)y * stride + (size_t)x0 * 4;
                    for (int x = x0; x < x1; x++, p += 4) {
                        /* over white */
                        uint32_t a = p[3];
                        sr += (p[0] * a + 255 * (255 - a)) / 255;
                        sg += (p[1] * a + 255 * (255 - a)) / 255;
                        sb += (p[2] * a + 255 * (255 - a)) / 255;
                        n++;
                    }
                }
                out[(size_t)oy * out_w + ox] = rgb565((int)(sr / n), (int)(sg / n), (int)(sb / n));
            }
        }
        *ow = out_w;
        *oh = out_h;
    }
    lv_draw_buf_destroy(buf);
    return out;
}

/* ---- Black and white ---- */

static void dither_mono(uint16_t *px, int w, int h)
{
    int16_t *err = (int16_t *)ps_alloc((size_t)(w + 2) * 2 * sizeof(int16_t));
    if (!err) return;
    int16_t *cur = err, *nxt = err + w + 2;
    memset(err, 0, (size_t)(w + 2) * 2 * sizeof(int16_t));
    for (int y = 0; y < h; y++) {
        memset(nxt, 0, (size_t)(w + 2) * sizeof(int16_t));
        for (int x = 0; x < w; x++) {
            uint16_t c = px[(size_t)y * w + x];
            int r = (c >> 11) << 3, g = ((c >> 5) & 0x3F) << 2, b = (c & 0x1F) << 3;
            int v = (r * 77 + g * 150 + b * 29) / 256 + cur[x + 1] / 16;
            int o = v < 128 ? 0 : 255;
            int e = v - o;
            px[(size_t)y * w + x] = o ? 0xFFFF : 0x0000;
            cur[x + 2] += (int16_t)(e * 7);
            nxt[x]     += (int16_t)(e * 3);
            nxt[x + 1] += (int16_t)(e * 5);
            nxt[x + 2] += (int16_t)(e * 1);
        }
        int16_t *t = cur; cur = nxt; nxt = t;
    }
    heap_caps_free(err);
}

/* ---- Cache ---- */

static size_t cache_bytes(void)
{
    size_t n = 0;
    for (book_image_t *e : s_cache) if (e) n += e->bytes;
    return n;
}

static void entry_free(int i)
{
    heap_caps_free(s_cache[i]->pixels);
    delete s_cache[i];
    s_cache[i] = NULL;
}

/* Make room for `need` more bytes and one entry, dropping the least
 * recently used pictures nobody holds. */
static int cache_make_room(size_t need)
{
    for (;;) {
        int free_slot = -1, lru = -1;
        for (int i = 0; i < BOOK_IMAGE_MAX_ENTRIES; i++) {
            if (!s_cache[i]) { if (free_slot < 0) free_slot = i; continue; }
            if (s_cache[i]->refs == 0 &&
                (lru < 0 || s_cache[i]->last_use < s_cache[lru]->last_use)) lru = i;
        }
        /* At most a third of the largest free PSRAM block, so the
         * pictures never crowd out the rest of the editor. */
        size_t budget = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM) / 3;
        if (budget > BOOK_IMAGE_CACHE_BYTES) budget = BOOK_IMAGE_CACHE_BYTES;
        if (free_slot >= 0 && cache_bytes() + need <= budget) return free_slot;
        if (lru < 0) return free_slot;   /* everything held: over budget */
        entry_free(lru);
    }
}

extern "C" book_image_t *book_image_acquire(const char *book_path, const char *name,
                                            int max_w, int max_h, bool mono)
{
    if (!book_path || !name || !name[0]) return NULL;
    char dims[32];
    snprintf(dims, sizeof(dims), "|%d|%d|%d|", max_w, max_h, mono ? 1 : 0);
    std::string key = std::string(book_path) + dims + name;
    for (book_image_t *e : s_cache) {
        if (e && e->key == key) {
            e->last_use = ++s_clock;
            if (!e->pixels) return NULL;          /* failed before */
            e->refs++;
            return e;
        }
    }

    size_t len = 0;
    uint8_t *data = (uint8_t *)editor_book_read_file(name, &len);
    uint16_t *px = NULL;
    int w = 0, h = 0;
    if (data && len >= 4) {
        if (data[0] == 0xFF && data[1] == 0xD8)
            px = decode_jpeg(data, len, max_w, max_h, &w, &h);
        else if (data[0] == 0x89 && data[1] == 'P' && data[2] == 'N' && data[3] == 'G')
            px = decode_png(data, len, max_w, max_h, &w, &h);
        else
            ESP_LOGW(TAG, "%s: not a JPEG or PNG", name);
    } else {
        ESP_LOGW(TAG, "%s: cannot read it from the book", name);
    }
    heap_caps_free(data);
    if (px && mono) dither_mono(px, w, h);

    size_t bytes = px ? (size_t)w * h * 2 : 0;
    int slot = cache_make_room(bytes);
    if (slot < 0) {
        /* Sixteen pictures held at once: give this one up. */
        heap_caps_free(px);
        return NULL;
    }
    book_image_t *e = new book_image_t();
    e->key = key;
    e->pixels = px;
    e->bytes = bytes;
    e->last_use = ++s_clock;
    memset(&e->dsc, 0, sizeof(e->dsc));
    if (px) {
        e->dsc.header.magic  = LV_IMAGE_HEADER_MAGIC;
        e->dsc.header.cf     = LV_COLOR_FORMAT_RGB565;
        e->dsc.header.w      = (uint32_t)w;
        e->dsc.header.h      = (uint32_t)h;
        e->dsc.header.stride = (uint32_t)w * 2;
        e->dsc.data_size     = (uint32_t)bytes;
        e->dsc.data          = (const uint8_t *)px;
        e->refs = 1;
        ESP_LOGI(TAG, "%s: %dx%d", name, w, h);
    }
    s_cache[slot] = e;
    return px ? e : NULL;
}

extern "C" void book_image_release(book_image_t *img)
{
    if (img && img->refs > 0) img->refs--;
}

extern "C" const lv_image_dsc_t *book_image_dsc(const book_image_t *img)
{
    return (img && img->pixels) ? &img->dsc : NULL;
}
