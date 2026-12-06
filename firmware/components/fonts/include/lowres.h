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
 *                            CONFIG_KB_LAYOUT_ENABLE_UA.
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
 *
 * Greybeard has no source above 22 px, so the slots 26, 30, 34 and 41
 * (the headings of the larger base font sizes and the 26 px body; see
 * body_font() / h1_font() in components/editor/editor_ui.cpp) are the
 * Hack fonts of the hi-res set, whose line heights match (lowres.c
 * makes the copies):
 *   26: hires_14 (Hack 21 px) -> char width 13, line_height 26
 *   30: hires_16 (Hack 25 px) -> char width 15, line_height 30
 *   34: hires_18 (Hack 28 px) -> char width 17, line_height 34
 *   41: hires_22 (Hack 34 px) -> char width 21, line_height 41
 * They were Greybeard 22 px drawn at 1.18x (uneven strokes) and
 * Greybeard 15 / 17 px pixel-doubled (blocky).
 *
 * The 18 and 22 px sizes (and their Cyrillic/Hebrew subsets) are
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
/* Slots 26 / 30 / 34 / 41: copies of hires_14 / 16 / 18 / 22 made by
 * lowres_init(). */
extern lv_font_t lowres_26;
extern lv_font_t lowres_30;
extern lv_font_t lowres_34;
extern lv_font_t lowres_41;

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
extern lv_font_t lowres_41_tall;
#endif

#ifdef CONFIG_KB_LAYOUT_ENABLE_UA
extern const lv_font_t lowres_cyrillic_11;
extern const lv_font_t lowres_cyrillic_14;
extern const lv_font_t lowres_cyrillic_16;
extern const lv_font_t lowres_cyrillic_18;
extern const lv_font_t lowres_cyrillic_22;
#endif

#ifdef CONFIG_KB_LAYOUT_ENABLE_HE
extern const lv_font_t lowres_hebrew_11;
extern const lv_font_t lowres_hebrew_14;
extern const lv_font_t lowres_hebrew_16;
extern const lv_font_t lowres_hebrew_18;
extern const lv_font_t lowres_hebrew_22;
#endif

/* Wire up the runtime fallback chain so the base fonts pick up
 * Cyrillic and/or Hebrew coverage when those layouts are enabled.
 * Safe to call once after lv_init(). */
void lowres_init(void);

#ifdef __cplusplus
}
#endif
