/*
 * Anti-aliased text on color screens.
 *
 * Every Draftling font -- the Greybeard and Hack sets, the CJK, Tamil
 * and Indic runtime fonts -- is 1 bit per pixel, which is right for the
 * reflective and e-paper panels but leaves hard stair steps on a color
 * LCD. Generating grey-level copies of the fonts would cost hundreds of
 * KB of flash per set (too much for the 4 MB boards) and would not
 * cover the runtime fonts, so the glyphs are smoothed when they are
 * drawn instead.
 *
 * LVGL's software renderer fetches every glyph through
 * lv_font_get_glyph_bitmap_internal() into an A8 draw buffer of the
 * glyph's box (the 1-bpp fonts expand their bits to 0 / 255 there).
 * The linker wraps that function (-Wl,--wrap, see CMakeLists.txt);
 * while anti-aliasing is on, the wrapper turns the 0 / 255 mask of a
 * 1-bpp glyph into coverage levels: the glyph is enlarged 4x with a
 * Scale2x (EPX) rule applied twice, which cuts the outer corners and
 * fills the inner corners of stair steps and leaves straight edges and
 * square corners alone, and each 4 x 4 block is then
 * averaged back into one pixel (17 levels). Stems stay sharp and solid;
 * diagonals and curves get grey edges. The result never leaves the
 * glyph's box: a pixel only gains ink when two of its orthogonal
 * neighbours have it.
 *
 * Smoothed glyphs are cached in PSRAM (lv_malloc is the PSRAM heap),
 * keyed by the 1-bpp pixels themselves -- box size plus the packed
 * mask, compared in full on a hit -- so the cache needs nothing from
 * the font and serves every font in the chain, the runtime ones
 * included. It is a direct-mapped table of AA_CACHE_SLOTS entries, an
 * entry replaced when another glyph hashes to its slot, holding at
 * most AA_CACHE_BYTES; a glyph that does not fit is smoothed every
 * time. A hit costs a hash and a copy.
 *
 * The working buffers grow to the largest glyph seen. LVGL draws on
 * one task (LV_USE_OS is NONE, one draw unit), so the buffers and the
 * cache need no lock.
 */

#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include "lvgl.h"
#include "include/glyph_aa.h"

const void *__real_lv_font_get_glyph_bitmap_internal(lv_font_glyph_dsc_t *g_dsc,
                                                     lv_draw_buf_t *draw_buf);

static volatile bool s_enabled;

#define AA_CACHE_SLOTS 1024
#define AA_CACHE_BYTES (256 * 1024)

typedef struct {
    uint32_t hash;
    uint16_t w, h;
    uint8_t *data;          /* packed 1-bpp mask, then w * h smoothed bytes */
} aa_entry_t;

static aa_entry_t *s_cache;     /* AA_CACHE_SLOTS entries, made on first use */
static size_t      s_cache_bytes;

static uint8_t *s_buf;
static size_t   s_cap;

static void cache_clear(void)
{
    if (!s_cache) return;
    for (int i = 0; i < AA_CACHE_SLOTS; i++) {
        lv_free(s_cache[i].data);
        s_cache[i].data = NULL;
    }
    s_cache_bytes = 0;
}

void glyph_aa_set_enabled(bool on)
{
    s_enabled = on;
    if (!on) cache_clear();
}

bool glyph_aa_enabled(void) { return s_enabled; }

/* One step of the 2x enlargement of pixel i of a bordered 0 / 1 grid
 * with row length s: the four sub-pixels, top-left, top-right,
 * bottom-left, bottom-right. The Scale2x (EPX) rule, with one change:
 * it also rounded the corners of plain rectangles (the ends of stems
 * and bars, the corners of T, H, E) and filled the inside corners of
 * L-shapes. A corner is cut only where a stair step goes on -- one of
 * the two diagonal neighbours beside the corner has ink -- and a notch
 * is filled only where the two strokes meeting there do not both go
 * on past it, so straight shapes keep their exact pixels. */
#define AA_CORNER(P, X, Y, d1, d2, e) do {                        \
        if ((X) == (Y)) {                                         \
            if ((P) && !(d1) && !(d2)) break; /* square corner */ \
            if (!(P) && (d1) && (d2)) break;  /* inside corner */ \
            e = (X);                                              \
        }                                                         \
    } while (0)

#define SCALE2X(g, i, s, e0, e1, e2, e3) do {                       \
        uint8_t P_ = (g)[i], A_ = (g)[(i) - (s)], B_ = (g)[(i) + 1], \
                C_ = (g)[(i) - 1], D_ = (g)[(i) + (s)];              \
        e0 = e1 = e2 = e3 = P_;                                      \
        if (A_ != D_ && C_ != B_) {                                  \
            uint8_t UL_ = (g)[(i) - (s) - 1], UR_ = (g)[(i) - (s) + 1], \
                    DL_ = (g)[(i) + (s) - 1], DR_ = (g)[(i) + (s) + 1]; \
            AA_CORNER(P_, C_, A_, UR_, DL_, e0);                     \
            AA_CORNER(P_, A_, B_, UL_, DR_, e1);                     \
            AA_CORNER(P_, D_, C_, UL_, DR_, e2);                     \
            AA_CORNER(P_, B_, D_, UR_, DL_, e3);                     \
        }                                                            \
    } while (0)

static void smooth(uint8_t *data, uint32_t stride, int w, int h)
{
    const int s1 = w + 2;                  /* the glyph, with a blank border */
    const int s2 = 2 * w + 2;              /* its 2x enlargement, bordered */
    const size_t nbits = ((size_t)w * h + 7) / 8;
    const size_t n1 = (size_t)s1 * (h + 2);
    const size_t n2 = (size_t)s2 * (2 * h + 2);
    if (nbits + n1 + n2 > s_cap) {
        uint8_t *nb = lv_realloc(s_buf, nbits + n1 + n2);
        if (!nb) return;                   /* draw it as it is */
        s_buf = nb;
        s_cap = nbits + n1 + n2;
    }
    uint8_t *bits = s_buf;
    uint8_t *g1 = s_buf + nbits;
    uint8_t *g2 = g1 + n1;

    /* The mask, packed (the cache key) and bordered. */
    memset(bits, 0, nbits);
    memset(g1, 0, n1);
    uint32_t hash = 2166136261u ^ ((uint32_t)w << 16 | (uint32_t)h);
    size_t k = 0;
    for (int y = 0; y < h; y++) {
        const uint8_t *row = data + (size_t)y * stride;
        uint8_t *d = g1 + (size_t)(y + 1) * s1 + 1;
        for (int x = 0; x < w; x++, k++) {
            uint8_t v = row[x] >= 0x80;
            d[x] = v;
            bits[k >> 3] |= (uint8_t)(v << (k & 7));
        }
    }
    for (size_t i = 0; i < nbits; i++) hash = (hash ^ bits[i]) * 16777619u;

    if (!s_cache) s_cache = lv_zalloc(AA_CACHE_SLOTS * sizeof(aa_entry_t));
    aa_entry_t *e = s_cache ? &s_cache[hash % AA_CACHE_SLOTS] : NULL;
    if (e && e->data && e->hash == hash && e->w == w && e->h == h &&
        memcmp(e->data, bits, nbits) == 0) {
        const uint8_t *src = e->data + nbits;
        for (int y = 0; y < h; y++)
            memcpy(data + (size_t)y * stride, src + (size_t)y * w, w);
        return;
    }

    memset(g2, 0, n2);
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            int i = (y + 1) * s1 + x + 1;
            uint8_t e0, e1, e2, e3;
            SCALE2X(g1, i, s1, e0, e1, e2, e3);
            uint8_t *d = g2 + (size_t)(2 * y + 1) * s2 + 2 * x + 1;
            d[0] = e0; d[1] = e1; d[s2] = e2; d[s2 + 1] = e3;
        }
    }

    /* Second step, straight into the 4 x 4 block sums. */
    for (int y = 0; y < h; y++) {
        uint8_t *out = data + (size_t)y * stride;
        for (int x = 0; x < w; x++) {
            int cnt = 0;
            for (int dy = 0; dy < 2; dy++) {
                for (int dx = 0; dx < 2; dx++) {
                    int i = (2 * y + dy + 1) * s2 + 2 * x + dx + 1;
                    uint8_t e0, e1, e2, e3;
                    SCALE2X(g2, i, s2, e0, e1, e2, e3);
                    cnt += e0 + e1 + e2 + e3;
                }
            }
            out[x] = (uint8_t)(cnt >= 16 ? 0xFF : cnt * 16);
        }
    }

    /* Into the cache, replacing what hashed to the slot before. */
    if (!e) return;
    size_t need = nbits + (size_t)w * h;
    size_t old = e->data ? ((size_t)e->w * e->h + ((size_t)e->w * e->h + 7) / 8) : 0;
    if (s_cache_bytes - old + need > AA_CACHE_BYTES) return;
    uint8_t *nd = lv_realloc(e->data, need);
    if (!nd) return;
    memcpy(nd, bits, nbits);
    for (int y = 0; y < h; y++)
        memcpy(nd + nbits + (size_t)y * w, data + (size_t)y * stride, w);
    s_cache_bytes = s_cache_bytes - old + need;
    e->data = nd;
    e->hash = hash;
    e->w = (uint16_t)w;
    e->h = (uint16_t)h;
}

const void *__wrap_lv_font_get_glyph_bitmap_internal(lv_font_glyph_dsc_t *g_dsc,
                                                     lv_draw_buf_t *draw_buf)
{
    const void *res = __real_lv_font_get_glyph_bitmap_internal(g_dsc, draw_buf);
    if (!s_enabled || !res || res != draw_buf || !g_dsc) return res;
    if (g_dsc->format != LV_FONT_GLYPH_FORMAT_A1) return res;
    if (draw_buf->header.cf != LV_COLOR_FORMAT_A8) return res;
    int w = g_dsc->box_w, h = g_dsc->box_h;
    if (w < 2 || h < 2 || w > 0xFFFF || h > 0xFFFF || w > (int)draw_buf->header.w || h > (int)draw_buf->header.h)
        return res;
    smooth(draw_buf->data, draw_buf->header.stride, w, h);
    lv_draw_buf_flush_cache(draw_buf, NULL);
    return res;
}
