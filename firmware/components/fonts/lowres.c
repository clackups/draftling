/*
 * Low-res font set: runtime fallback router (Greybeard typeface).
 *
 * The base Greybeard fonts (lowres_NN.c) cover only Latin, Latin-1
 * Supplement, the Euro sign and the Numero sign. Coverage for
 * Cyrillic (lowres_cyrillic_NN.c) and Hebrew (lowres_hebrew_NN.c)
 * lives in optional subset font files that are compiled in only when
 * the corresponding keyboard layout is enabled in Kconfig. This keeps
 * the firmware small for users who do not need those scripts.
 *
 * Each base font is generated with `--lv-fallback lowres_NN_ext`,
 * so a glyph lookup that misses the base coverage automatically walks
 * into the runtime-mutable router struct defined below. lowres_init()
 * configures the .fallback pointer of each router at boot to chain in
 * whichever subset fonts are present, in this order:
 *
 *   base --> lowres_NN_ext (router)
 *        --> lowres_hebrew_NN   --> lowres_NN_he_next (router)   [Hebrew]
 *        --> lowres_latina_NN   --> lowres_NN_la_next (router)   [Latin Extended-A, Greek, BEPO]
 *        --> lowres_latinx_NN   --> lowres_NN_lx_next (router)   [Vietnamese / CJK / BEPO]
 *        --> CJK runtime font (cjk_font.c)                  [Korean / Japanese / Chinese]
 *        --> Tamil runtime font (tamil_font.c)              [Tamil]
 *        --> Indic runtime font (indic_font.c)              [Devanagari / Bengali / Telugu]
 *        --> lowres_cyrillic_NN                                [Ukrainian]
 *
 * Subsets that are not compiled in are skipped; the Cyrillic subset is
 * generated without a fallback, so it always ends the chain. The
 * Latin-extension subset (Vietnamese letters, curly quotes, dashes)
 * is compiled in with the Vietnamese layout or the CJK fonts; the
 * Latin Extended-A subset (Polish, Czech, Turkish, ... letters) with
 * any layout that needs it (CONFIG_DRAFTLING_HAS_LATIN_EXT_A).
 *
 * If no subset font is enabled the router's fallback stays NULL and
 * LVGL's glyph lookup terminates after the base font with the usual
 * "glyph not found" path.
 *
 * The router itself reports no glyphs of its own -- its get_glyph_dsc
 * always returns false, which causes lv_font_get_glyph_dsc() to walk
 * straight through to the .fallback pointer.
 *
 * Greybeard has no source above 22 px. The heading slots 26, 30 and 34
 * used to be Greybeard 22 px drawn at 1.18x (uneven strokes) and
 * Greybeard 15 / 17 px pixel-doubled (blocky), so they are the Hack
 * fonts of the hi-res set instead, whose line heights match: slot 26 is
 * hires_14 (line 26, cell 13), slot 30 hires_16 (30 / 15), slot 34
 * hires_18 (34 / 17), with the Hack subsets of the same size and the
 * hi-res Tamil / Indic blobs (made for exactly these metrics). Slot 41,
 * hires_22 (41 / 21), is the H1 heading of the 26 px base font size
 * (whose body is slot 26). lowres_26 / 30 / 34 / 41 are mutable copies of those fonts, made by
 * lowres_init(), so the editor keeps its slot names; the chain walks
 * the hi-res routers (hires_NN_ext, ...), which hires.c defines on
 * high-density builds and this file on the others.
 */

#include "lvgl.h"
#include "font_slots.h"
#include "sdkconfig.h"
#include "lowres.h"
#ifdef CONFIG_DRAFTLING_HAS_CJK
#include "cjk_font.h"
#endif
#ifdef CONFIG_DRAFTLING_HAS_TAMIL
#include "tamil_font.h"
#endif
#ifdef CONFIG_DRAFTLING_HAS_INDIC_SHAPING
#include "indic_font.h"
#endif
#ifdef CONFIG_DRAFTLING_TALL_LINES
#include "tall_lines.h"
#endif

#ifdef CONFIG_DRAFTLING_HAS_LATIN_EXT_X
#define HAS_LATINX 1
#endif

/* Always-false glyph descriptor -- forces LVGL to walk to .fallback. */
static bool router_get_glyph_dsc(const lv_font_t *font,
                                 lv_font_glyph_dsc_t *dsc,
                                 uint32_t letter,
                                 uint32_t letter_next)
{
    LV_UNUSED(font);
    LV_UNUSED(dsc);
    LV_UNUSED(letter);
    LV_UNUSED(letter_next);
    return false;
}

/* Never invoked (router never reports a glyph), but LVGL asserts
 * the pointer is non-NULL on some paths. */
static const void *router_get_glyph_bitmap(lv_font_glyph_dsc_t *dsc,
                                           lv_draw_buf_t *draw_buf)
{
    LV_UNUSED(dsc);
    LV_UNUSED(draw_buf);
    return NULL;
}

#define ROUTER(name, lh, bl)                                  \
    lv_font_t name = {                                        \
        .get_glyph_dsc    = router_get_glyph_dsc,             \
        .get_glyph_bitmap = router_get_glyph_bitmap,          \
        .line_height      = (lh),                             \
        .base_line        = (bl),                             \
        .subpx            = LV_FONT_SUBPX_NONE,               \
        .underline_position  = -1,                            \
        .underline_thickness = 1,                             \
        .dsc              = NULL,                             \
        .fallback         = NULL,                             \
        .user_data        = NULL,                             \
    }

/* Routers for the base-font fallback slot (one per size).
 * line_height / base_line match the corresponding base font so that
 * LVGL's row geometry stays consistent if it ever queries the router
 * directly. */
ROUTER(lowres_11_ext, 11, 2);
ROUTER(lowres_14_ext, 13, 2);
ROUTER(lowres_16_ext, 15, 3);
ROUTER(lowres_18_ext, 17, 3);
ROUTER(lowres_22_ext, 21, 4);

/* Routers chained after the Hebrew and Latin-extension subsets so they
 * can hand off to the next font in the chain. Defined unconditionally
 * because the subset .c files reference these symbols. */
ROUTER(lowres_11_he_next, 11, 2);
ROUTER(lowres_14_he_next, 13, 2);
ROUTER(lowres_16_he_next, 15, 3);
ROUTER(lowres_18_he_next, 17, 3);
ROUTER(lowres_22_he_next, 21, 4);

ROUTER(lowres_11_lx_next, 11, 2);
ROUTER(lowres_14_lx_next, 13, 2);
ROUTER(lowres_16_lx_next, 15, 3);
ROUTER(lowres_18_lx_next, 17, 3);
ROUTER(lowres_22_lx_next, 21, 4);

ROUTER(lowres_11_la_next, 11, 2);
ROUTER(lowres_14_la_next, 13, 2);
ROUTER(lowres_16_la_next, 15, 3);
ROUTER(lowres_18_la_next, 17, 3);
ROUTER(lowres_22_la_next, 21, 4);

#ifndef CONFIG_DRAFTLING_DISPLAY_HIDPI
/* The routers of the Hack heading fonts (hires.c has them on
 * high-density builds). */
ROUTER(hires_14_ext, 26, 6);
ROUTER(hires_16_ext, 30, 6);
ROUTER(hires_18_ext, 34, 7);
ROUTER(hires_22_ext, 41, 8);
ROUTER(hires_14_he_next, 26, 6);
ROUTER(hires_16_he_next, 30, 6);
ROUTER(hires_18_he_next, 34, 7);
ROUTER(hires_22_he_next, 41, 8);
ROUTER(hires_14_lx_next, 26, 6);
ROUTER(hires_16_lx_next, 30, 6);
ROUTER(hires_18_lx_next, 34, 7);
ROUTER(hires_22_lx_next, 41, 8);
ROUTER(hires_14_la_next, 26, 6);
ROUTER(hires_16_la_next, 30, 6);
ROUTER(hires_18_la_next, 34, 7);
ROUTER(hires_22_la_next, 41, 8);
#else
extern lv_font_t hires_14_ext, hires_16_ext, hires_18_ext, hires_22_ext;
extern lv_font_t hires_14_he_next, hires_16_he_next, hires_18_he_next,
                 hires_22_he_next;
extern lv_font_t hires_14_lx_next, hires_16_lx_next, hires_18_lx_next,
                 hires_22_lx_next;
extern lv_font_t hires_14_la_next, hires_16_la_next, hires_18_la_next,
                 hires_22_la_next;
#endif

/* The heading slots: copies of the Hack fonts, made by lowres_init(). */
extern const lv_font_t hires_14;
extern const lv_font_t hires_16;
extern const lv_font_t hires_18;
extern const lv_font_t hires_22;
lv_font_t lowres_26;
lv_font_t lowres_30;
lv_font_t lowres_34;
lv_font_t lowres_41;

#ifdef CONFIG_KB_LAYOUT_ENABLE_UA
extern const lv_font_t lowres_cyrillic_11;
extern const lv_font_t lowres_cyrillic_14;
extern const lv_font_t lowres_cyrillic_16;
extern const lv_font_t lowres_cyrillic_18;
extern const lv_font_t lowres_cyrillic_22;
extern const lv_font_t hires_cyrillic_14;
extern const lv_font_t hires_cyrillic_16;
extern const lv_font_t hires_cyrillic_18;
extern const lv_font_t hires_cyrillic_22;
#endif

#ifdef CONFIG_KB_LAYOUT_ENABLE_HE
extern const lv_font_t lowres_hebrew_11;
extern const lv_font_t lowres_hebrew_14;
extern const lv_font_t lowres_hebrew_16;
extern const lv_font_t lowres_hebrew_18;
extern const lv_font_t lowres_hebrew_22;
extern const lv_font_t hires_hebrew_14;
extern const lv_font_t hires_hebrew_16;
extern const lv_font_t hires_hebrew_18;
extern const lv_font_t hires_hebrew_22;
#endif

#ifdef CONFIG_DRAFTLING_HAS_LATIN_EXT_A
extern const lv_font_t lowres_latina_11;
extern const lv_font_t lowres_latina_14;
extern const lv_font_t lowres_latina_16;
extern const lv_font_t lowres_latina_18;
extern const lv_font_t lowres_latina_22;
extern const lv_font_t hires_latina_14;
extern const lv_font_t hires_latina_16;
extern const lv_font_t hires_latina_18;
extern const lv_font_t hires_latina_22;
#endif

#ifdef HAS_LATINX
extern const lv_font_t lowres_latinx_11;
extern const lv_font_t lowres_latinx_14;
extern const lv_font_t lowres_latinx_16;
extern const lv_font_t lowres_latinx_18;
extern const lv_font_t lowres_latinx_22;
extern const lv_font_t hires_latinx_14;
extern const lv_font_t hires_latinx_16;
extern const lv_font_t hires_latinx_18;
extern const lv_font_t hires_latinx_22;
#endif

#ifdef CONFIG_DRAFTLING_TALL_LINES
/* Copies of the base fonts with taller lines (TALL_LINE_EXTRA), made
 * by lowres_init(): the Indic pack renders with them so that the
 * Tamil, Devanagari, Bengali and Telugu letters, which need much more room
 * above and below their body than Latin letters, can be drawn larger. */
#define TALL_DEF(n) lv_font_t lowres_##n##_tall;
#define TALL_DEF_HK(n, h) TALL_DEF(n)
DRAFTLING_LOWRES_SLOTS(TALL_DEF)
DRAFTLING_LOWRES_HK_SLOTS(TALL_DEF_HK)
#define TALL(n) &lowres_##n##_tall
#else
#define TALL(n) NULL
#endif

typedef struct {
    const lv_font_t *base;
    const lv_font_t *src;       /* heading slots: the Hack font base copies */
    lv_font_t *ext;
    lv_font_t *he_next;
    lv_font_t *la_next;
    lv_font_t *lx_next;
    const lv_font_t *hebrew;
    const lv_font_t *latina;
    const lv_font_t *latinx;
    const lv_font_t *cyrillic;
    lv_font_t *tall;            /* Indic pack: the base with taller lines */
} slot_chain_t;

#ifdef CONFIG_KB_LAYOUT_ENABLE_HE
#define HE(n) &lowres_hebrew_##n
#define HE_HK(n) &hires_hebrew_##n
#else
#define HE(n) NULL
#define HE_HK(n) NULL
#endif
#ifdef CONFIG_DRAFTLING_HAS_LATIN_EXT_A
#define LA(n) &lowres_latina_##n
#define LA_HK(n) &hires_latina_##n
#else
#define LA(n) NULL
#define LA_HK(n) NULL
#endif
#ifdef HAS_LATINX
#define LX(n) &lowres_latinx_##n
#define LX_HK(n) &hires_latinx_##n
#else
#define LX(n) NULL
#define LX_HK(n) NULL
#endif
#ifdef CONFIG_KB_LAYOUT_ENABLE_UA
#define CY(n) &lowres_cyrillic_##n
#define CY_HK(n) &hires_cyrillic_##n
#else
#define CY(n) NULL
#define CY_HK(n) NULL
#endif

#define SLOT(n) { &lowres_##n, NULL, &lowres_##n##_ext, &lowres_##n##_he_next, &lowres_##n##_la_next, \
                  &lowres_##n##_lx_next, HE(n), LA(n), LX(n), CY(n), TALL(n) }

/* A heading slot: lowres_<n> is a copy of hires_<h>, chained like it. */
#define SLOT_HK(n, h) { &lowres_##n, &hires_##h, &hires_##h##_ext, &hires_##h##_he_next, \
                        &hires_##h##_la_next, &hires_##h##_lx_next, HE_HK(h), LA_HK(h), \
                        LX_HK(h), CY_HK(h), TALL(n) }

/* The slots of the language pack's base font sizes (font_slots.h,
 * written by tools/font_slots.py). */
#define SLOT_ENTRY(n) SLOT(n),
#define SLOT_ENTRY_HK(n, h) SLOT_HK(n, h),
static const slot_chain_t s_slots[] = {
    DRAFTLING_LOWRES_SLOTS(SLOT_ENTRY)
    DRAFTLING_LOWRES_HK_SLOTS(SLOT_ENTRY_HK)
};

void lowres_init(void)
{
    for (size_t i = 0; i < sizeof(s_slots) / sizeof(s_slots[0]); i++) {
        const slot_chain_t *c = &s_slots[i];
        /* A heading slot's font is the Hack font: its glyphs, metrics
         * and fallback (the hires_<h>_ext router). */
        if (c->src) *(lv_font_t *)c->base = *c->src;
        /* `tail` is the router (or runtime font) whose .fallback
         * receives the next subset in the chain. */
        lv_font_t *tail = c->ext;
        if (c->hebrew) { tail->fallback = c->hebrew; tail = c->he_next; }
        if (c->latina) { tail->fallback = c->latina; tail = c->la_next; }
        if (c->latinx) { tail->fallback = c->latinx; tail = c->lx_next; }
#ifdef CONFIG_DRAFTLING_HAS_CJK
        lv_font_t *cjk = cjk_font_create(c->base->line_height,
                                         c->base->base_line,
                                         lv_font_get_glyph_width(c->base, 'M', 0));
        if (cjk) { tail->fallback = cjk; tail = cjk; }
#endif
#ifdef CONFIG_DRAFTLING_TALL_LINES
        /* The tall copy: the extra height goes partly below the
         * baseline, partly above the Latin letters. */
        int32_t lh = c->base->line_height;
        *c->tall = *c->base;
        c->tall->line_height = lh + TALL_LINE_EXTRA(lh);
        c->tall->base_line = c->base->base_line + TALL_BASE_EXTRA(lh);
        c->tall->user_data = (void *)c->base;   /* for the editor's decorations */
#endif
#ifdef CONFIG_DRAFTLING_HAS_TAMIL
        lv_font_t *ta = tamil_font_create(c->tall->line_height,
                                          lv_font_get_glyph_width(c->base, 'M', 0));
        if (ta) { tail->fallback = ta; tail = ta; }
#endif
#ifdef CONFIG_DRAFTLING_HAS_INDIC_SHAPING
        lv_font_t *dv = indic_font_create(c->tall->line_height,
                                          lv_font_get_glyph_width(c->base, 'M', 0));
        if (dv) { tail->fallback = dv; tail = dv; }
#endif
        /* The Cyrillic subsets are generated without a fallback, so
         * they end the chain. */
        if (c->cyrillic) tail->fallback = c->cyrillic;
    }
}
