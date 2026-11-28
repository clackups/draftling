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
 *        --> lowres_latina_NN   --> lowres_NN_la_next (router)   [Latin Extended-A]
 *        --> lowres_latinx_NN   --> lowres_NN_lx_next (router)   [Vietnamese / CJK]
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
 */

#include "lvgl.h"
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

#if defined(CONFIG_KB_LAYOUT_ENABLE_VI) || defined(CONFIG_DRAFTLING_HAS_CJK)
#define HAS_LATINX 1
#endif

/* Cyrillic subset: the Ukrainian and the Russian layout share it, and
 * each one turns it on in its own block. */
#ifdef CONFIG_KB_LAYOUT_ENABLE_UA
#define HAS_CYRILLIC 1
#endif
#ifdef CONFIG_KB_LAYOUT_ENABLE_RU
#define HAS_CYRILLIC 1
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
ROUTER(lowres_26_ext, 25, 5);
ROUTER(lowres_30_ext, 30, 6);
ROUTER(lowres_34_ext, 34, 6);

/* Routers chained after the Hebrew and Latin-extension subsets so they
 * can hand off to the next font in the chain. Defined unconditionally
 * because the subset .c files reference these symbols. */
ROUTER(lowres_11_he_next, 11, 2);
ROUTER(lowres_14_he_next, 13, 2);
ROUTER(lowres_16_he_next, 15, 3);
ROUTER(lowres_18_he_next, 17, 3);
ROUTER(lowres_22_he_next, 21, 4);
ROUTER(lowres_26_he_next, 25, 5);
ROUTER(lowres_30_he_next, 30, 6);
ROUTER(lowres_34_he_next, 34, 6);

ROUTER(lowres_11_lx_next, 11, 2);
ROUTER(lowres_14_lx_next, 13, 2);
ROUTER(lowres_16_lx_next, 15, 3);
ROUTER(lowres_18_lx_next, 17, 3);
ROUTER(lowres_22_lx_next, 21, 4);
ROUTER(lowres_26_lx_next, 25, 5);
ROUTER(lowres_30_lx_next, 30, 6);
ROUTER(lowres_34_lx_next, 34, 6);

ROUTER(lowres_11_la_next, 11, 2);
ROUTER(lowres_14_la_next, 13, 2);
ROUTER(lowres_16_la_next, 15, 3);
ROUTER(lowres_18_la_next, 17, 3);
ROUTER(lowres_22_la_next, 21, 4);
ROUTER(lowres_26_la_next, 25, 5);
ROUTER(lowres_30_la_next, 30, 6);
ROUTER(lowres_34_la_next, 34, 6);

#ifdef HAS_CYRILLIC
extern const lv_font_t lowres_cyrillic_11;
extern const lv_font_t lowres_cyrillic_14;
extern const lv_font_t lowres_cyrillic_16;
extern const lv_font_t lowres_cyrillic_18;
extern const lv_font_t lowres_cyrillic_22;
extern const lv_font_t lowres_cyrillic_26;
extern const lv_font_t lowres_cyrillic_30;
extern const lv_font_t lowres_cyrillic_34;
#endif

#ifdef CONFIG_KB_LAYOUT_ENABLE_HE
extern const lv_font_t lowres_hebrew_11;
extern const lv_font_t lowres_hebrew_14;
extern const lv_font_t lowres_hebrew_16;
extern const lv_font_t lowres_hebrew_18;
extern const lv_font_t lowres_hebrew_22;
extern const lv_font_t lowres_hebrew_26;
extern const lv_font_t lowres_hebrew_30;
extern const lv_font_t lowres_hebrew_34;
#endif

#ifdef CONFIG_DRAFTLING_HAS_LATIN_EXT_A
extern const lv_font_t lowres_latina_11;
extern const lv_font_t lowres_latina_14;
extern const lv_font_t lowres_latina_16;
extern const lv_font_t lowres_latina_18;
extern const lv_font_t lowres_latina_22;
extern const lv_font_t lowres_latina_26;
extern const lv_font_t lowres_latina_30;
extern const lv_font_t lowres_latina_34;
#endif

#ifdef HAS_LATINX
extern const lv_font_t lowres_latinx_11;
extern const lv_font_t lowres_latinx_14;
extern const lv_font_t lowres_latinx_16;
extern const lv_font_t lowres_latinx_18;
extern const lv_font_t lowres_latinx_22;
extern const lv_font_t lowres_latinx_26;
extern const lv_font_t lowres_latinx_30;
extern const lv_font_t lowres_latinx_34;
#endif

#ifdef CONFIG_DRAFTLING_TALL_LINES
/* Copies of the base fonts with taller lines (TALL_LINE_EXTRA), made
 * by lowres_init(): the Indic pack renders with them so that the
 * Tamil, Devanagari, Bengali and Telugu letters, which need much more room
 * above and below their body than Latin letters, can be drawn larger. */
lv_font_t lowres_11_tall;
lv_font_t lowres_14_tall;
lv_font_t lowres_16_tall;
lv_font_t lowres_18_tall;
lv_font_t lowres_22_tall;
lv_font_t lowres_26_tall;
lv_font_t lowres_30_tall;
lv_font_t lowres_34_tall;
#define TALL(n) &lowres_##n##_tall
#else
#define TALL(n) NULL
#endif

typedef struct {
    const lv_font_t *base;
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
#else
#define HE(n) NULL
#endif
#ifdef CONFIG_DRAFTLING_HAS_LATIN_EXT_A
#define LA(n) &lowres_latina_##n
#else
#define LA(n) NULL
#endif
#ifdef HAS_LATINX
#define LX(n) &lowres_latinx_##n
#else
#define LX(n) NULL
#endif
#ifdef HAS_CYRILLIC
#define CY(n) &lowres_cyrillic_##n
#else
#define CY(n) NULL
#endif

#define SLOT(n) { &lowres_##n, &lowres_##n##_ext, &lowres_##n##_he_next, &lowres_##n##_la_next, \
                  &lowres_##n##_lx_next, HE(n), LA(n), LX(n), CY(n), TALL(n) }

static const slot_chain_t s_slots[] = {
    SLOT(11),
    SLOT(14),
    SLOT(16),
    SLOT(18),
    SLOT(22),
    SLOT(26),
    SLOT(30),
    SLOT(34),
};

void lowres_init(void)
{
    for (size_t i = 0; i < sizeof(s_slots) / sizeof(s_slots[0]); i++) {
        const slot_chain_t *c = &s_slots[i];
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
