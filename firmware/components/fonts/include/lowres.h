#pragma once

/*
 * Low-res font set for LVGL (standard-density boards).
 * The Latin and European-script fonts are generated from the Greybeard
 * typeface, TTF v1.0.0, via lv_font_conv; the files were named
 * greybeard_* before the set gained glyphs of other typefaces.
 *
 * The base fonts cover:
 *   0x0020-0x007F (Basic Latin)
 *   0x00A0-0x00FF (Latin-1 Supplement)
 *   0x20AC (Euro sign)
 *   0x2116 (Numero sign)
 *
 * Optional subset fonts add coverage for additional scripts and are
 * compiled into the firmware only when the corresponding keyboard
 * layout is enabled in Kconfig:
 *
 *   lowres_cyrillic_NN -- Cyrillic block (0x0400-0x04FF) + the
 *                            Hryvnia sign (0x20B4), gated on
 *                            CONFIG_KB_LAYOUT_ENABLE_UA or
 *                            CONFIG_KB_LAYOUT_ENABLE_RU.
 *   lowres_hebrew_NN   -- Hebrew block (0x0590-0x05FF), gated on
 *                            CONFIG_KB_LAYOUT_ENABLE_HE.
 *
 * The base font's lv_font_t.fallback pointer is chained at runtime
 * by lowres_init() so the right subset font(s) participate in the
 * LVGL glyph lookup. Callers should invoke lowres_init() once
 * during UI startup (after lv_init(), before any text is rendered).
 *
 * Greybeard is a monospaced bitmap font (vector port of UW ttyp0).
 * Each TTF file is designed for a single native pixel size, so
 * every size below renders pixel-perfect at 1 bpp with no scaling.
 *
 * Native sizes and metrics (advance widths in 1/16-px units):
 *   11 px: adv_w  96 -> char width  6, line_height 11
 *   14 px: adv_w 112 -> char width  7, line_height 13
 *   16 px: adv_w 128 -> char width  8, line_height 15
 *   18 px: adv_w 144 -> char width  9, line_height 17
 *   22 px: adv_w 176 -> char width 11, line_height 21
 *   26 px: adv_w 208 -> char width 13, line_height 25  (scaled from 22 px TTF)
 *   30 px: adv_w 256 -> char width 16, line_height 30  (clean 2x pixel-double of 15 px TTF)
 *   34 px: adv_w 288 -> char width 18, line_height 34  (clean 2x pixel-double of 17 px TTF)
 *
 * Slots 30 and 34 exist only to back the H1/H2 headings of the 18 px
 * and 22 px base font sizes (see FONT_SIZE_OPTIONS in
 * components/editor/editor_ui.cpp) -- there is no matching base
 * font size that large, since Greybeard's monospace cell would make
 * an 800x480-class panel show very little text at 30 px or 34 px body
 * text. Unlike slot 26 (scaled from the 22 px TTF at a non-integer
 * 1.18x ratio, which is an acceptable one-off since it is only ever
 * used as a heading), slots 30 and 34 are rendered from the native
 * 15 px and 17 px TTFs at exactly 2x: scaling 22 px by 1.36x/1.55x
 * produced visibly uneven diagonal stair-steps on letters like V and
 * X, since freetype's mono rasterizer has no clean pixel mapping at
 * a non-integer ratio.
 *
 * The 18, 22 and 26 px sizes (and their Cyrillic/Hebrew subsets) are
 * generated with `--autohint-off`. Without it, freetype's autohinter
 * drops scanlines out of some glyphs at those specific pixel sizes
 * (e.g. "O"/"Q" lose a row out of their ring, "V"/"X"/"2" lose a row
 * mid-stroke) -- see components/fonts/AGENTS notes and AGENTS.md for
 * details. 11/14/16 px are unaffected (autohinting is a no-op there)
 * and are generated without the flag.
 *
 * License: MIT
 * https://github.com/flowchartsman/greybeard
 */

#include "lvgl.h"
#include "sdkconfig.h"

#ifdef __cplusplus
extern "C" {
#endif

extern const lv_font_t lowres_11;
extern const lv_font_t lowres_14;
extern const lv_font_t lowres_16;
extern const lv_font_t lowres_18;
extern const lv_font_t lowres_22;
extern const lv_font_t lowres_26;
extern const lv_font_t lowres_30;
extern const lv_font_t lowres_34;

#ifdef CONFIG_DRAFTLING_TALL_LINES
/* Indic pack: the same fonts with taller lines (see lowres.c). */
extern lv_font_t lowres_11_tall;
extern lv_font_t lowres_14_tall;
extern lv_font_t lowres_16_tall;
extern lv_font_t lowres_18_tall;
extern lv_font_t lowres_22_tall;
extern lv_font_t lowres_26_tall;
extern lv_font_t lowres_30_tall;
extern lv_font_t lowres_34_tall;
#endif

/* Cyrillic subset: the Ukrainian and the Russian layout each enable it
 * in its own block. */
#ifdef CONFIG_KB_LAYOUT_ENABLE_UA
#define LOWRES_HAS_CYRILLIC 1
#endif
#ifdef CONFIG_KB_LAYOUT_ENABLE_RU
#define LOWRES_HAS_CYRILLIC 1
#endif
#ifdef LOWRES_HAS_CYRILLIC
extern const lv_font_t lowres_cyrillic_11;
extern const lv_font_t lowres_cyrillic_14;
extern const lv_font_t lowres_cyrillic_16;
extern const lv_font_t lowres_cyrillic_18;
extern const lv_font_t lowres_cyrillic_22;
extern const lv_font_t lowres_cyrillic_26;
extern const lv_font_t lowres_cyrillic_30;
extern const lv_font_t lowres_cyrillic_34;
#endif
#undef LOWRES_HAS_CYRILLIC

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

/* Wire up the runtime fallback chain so the base fonts pick up
 * Cyrillic and/or Hebrew coverage when those layouts are enabled.
 * Safe to call once after lv_init(). */
void lowres_init(void);

#ifdef __cplusplus
}
#endif
