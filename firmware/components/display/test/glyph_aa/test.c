/* Host test of lv_glyph_aa.c: draws text through LVGL with anti-aliasing
 * off and on, checks the result, and writes both to out/aa.pgm. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "lvgl.h"
#include "glyph_aa.h"

/* hires_22.c ends its glyph lookup in this router (fonts/hires.c). */
static bool none_dsc(const lv_font_t *f, lv_font_glyph_dsc_t *d, uint32_t a, uint32_t b)
{ (void)f; (void)d; (void)a; (void)b; return false; }
const lv_font_t hires_22_ext = { .get_glyph_dsc = none_dsc, .line_height = 41, .base_line = 8 };
extern const lv_font_t hires_22;

#define W 560
#define H 50
static uint8_t s_buf[W * H * 2];
static uint8_t s_disp[W * 10 * 2];
static int s_fail;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL: " __VA_ARGS__); printf("\n"); s_fail = 1; } } while (0)

static void flush(lv_display_t *d, const lv_area_t *a, uint8_t *p)
{ (void)a; (void)p; lv_display_flush_ready(d); }

/* Draws the text onto white, returns the grey levels (0..255) of the
 * frame in out[]. */
static void draw(lv_obj_t *canvas, const char *txt, uint8_t *out)
{
    lv_canvas_fill_bg(canvas, lv_color_white(), LV_OPA_COVER);
    lv_layer_t layer;
    lv_canvas_init_layer(canvas, &layer);
    lv_draw_label_dsc_t dsc;
    lv_draw_label_dsc_init(&dsc);
    dsc.font = &hires_22;
    dsc.color = lv_color_black();
    dsc.text = txt;
    lv_area_t a = { 4, 4, W - 1, H - 1 };
    lv_draw_label(&layer, &dsc, &a);
    lv_canvas_finish_layer(canvas, &layer);
    const uint16_t *px = (const uint16_t *)s_buf;
    for (int i = 0; i < W * H; i++) out[i] = (uint8_t)(((px[i] >> 5) & 0x3F) * 255 / 63);
}

static int levels(const uint8_t *g)
{
    int seen[256] = { 0 }, n = 0;
    for (int i = 0; i < W * H; i++) if (!seen[g[i]]++) n++;
    return n;
}

int main(void)
{
    lv_init();
    lv_display_t *d = lv_display_create(W, 10);
    lv_display_set_flush_cb(d, flush);
    lv_display_set_buffers(d, s_disp, NULL, sizeof(s_disp), LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_obj_t *canvas = lv_canvas_create(lv_screen_active());
    lv_canvas_set_buffer(canvas, s_buf, W, H, LV_COLOR_FORMAT_RGB565);

    static uint8_t off[W * H], on[W * H], on2[W * H], stem[W * H];
    const char *txt = "AVWXoge&@/ 2Sk";

    glyph_aa_set_enabled(false);
    draw(canvas, txt, off);
    CHECK(levels(off) == 2, "AA off: %d grey levels, want 2", levels(off));

    glyph_aa_set_enabled(true);
    draw(canvas, txt, on);
    CHECK(levels(on) > 8, "AA on: only %d grey levels", levels(on));
    long ink_off = 0, ink_on = 0;
    for (int i = 0; i < W * H; i++) { ink_off += 255 - off[i]; ink_on += 255 - on[i]; }
    CHECK(ink_on > ink_off * 8 / 10 && ink_on < ink_off * 12 / 10,
          "ink changed too much: %ld -> %ld", ink_off, ink_on);
    /* No ink outside what the 1-bpp glyphs cover, grown by one pixel. */
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            if (on[y * W + x] == 255) continue;
            int near = 0;
            for (int dy = -1; dy <= 1; dy++)
                for (int dx = -1; dx <= 1; dx++) {
                    int yy = y + dy, xx = x + dx;
                    if (yy >= 0 && yy < H && xx >= 0 && xx < W && off[yy * W + xx] != 255) near = 1;
                }
            CHECK(near, "ink at %d,%d away from the glyphs", x, y);
        }

    /* From the cache: the same frame again. */
    draw(canvas, txt, on2);
    CHECK(memcmp(on, on2, sizeof(on)) == 0, "second (cached) draw differs");

    /* Straight stems and bars stay solid and sharp. */
    draw(canvas, "|THIE-_", stem);
    glyph_aa_set_enabled(false);
    static uint8_t stem_off[W * H];
    draw(canvas, "|THIE-_", stem_off);
    int diff = 0;
    for (int i = 0; i < W * H; i++) diff += stem[i] != stem_off[i];
    CHECK(diff == 0, "straight glyphs changed in %d pixels", diff);

    FILE *f = fopen("aa.pgm", "wb");
    fprintf(f, "P5\n%d %d\n255\n", W, 2 * H);
    fwrite(off, 1, sizeof(off), f);
    fwrite(on, 1, sizeof(on), f);
    fclose(f);
    printf("levels off %d on %d, ink %ld -> %ld, straight-glyph diff %d\n",
           levels(off), levels(on), ink_off, ink_on, diff);
    if (!s_fail) printf("glyph_aa: all tests passed\n");
    return s_fail;
}
