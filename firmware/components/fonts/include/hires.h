#pragma once

/*
 * Hi-res font set for LVGL (high-density boards, the files were named
 * hack_* before the set gained glyphs of other typefaces).
 * Generated from the Hack typeface v3.003 (Regular) via lv_font_conv, with the
 * Hebrew subset rendered from the Greybeard TTFs (Hack has no Hebrew
 * coverage). See components/fonts/AGENTS notes and AGENTS.md for the
 * exact command lines.
 *
 * Hack is used on the high-density boards that previously rendered
 * Greybeard through a 2x nearest-neighbor upscale (the boards that
 * used to set DRAFTLING_DISPLAY_SCALE = 2). Instead of scaling the
 * framebuffer, those boards now render 1:1 and pick a larger native
 * font whose row height approximately matches what the user saw with
 * Greybeard at 2x. Six of the sizes below mirror the six Greybeard
 * "slots" (11/14/16/18/22/26) so the editor can swap font families
 * without changing its slot logic; the number in each symbol is the
 * Greybeard slot it replaces, NOT the Hack pixel size.
 *
 * Four slots are Hack-only (no Greybeard counterpart, since Greybeard's
 * smallest size is 11 and largest is 22):
 *   - Slot 30 exists so the HIDPI-only 20 px base font size can render
 *     an H1 heading larger than its H2 (which uses slot 26). Its
 *     number follows the Greybeard slot progression
 *     (11/14/16/18/22/26/30) even though no Greybeard 30 px font is
 *     generated.
 *   - Slots 34 and 38 are the H2 / H1 headings of the 26 px base font
 *     size (body slot 26, H3 slot 30), continuing the same
 *     progression.
 *   - Slot 9 is smaller than the smallest Greybeard-mirrored slot
 *     (11): an extra-compact body font size offered only on
 *     high-density boards, for users who want to fit more text on a
 *     large, dense panel. Its Hebrew subset is rendered from
 *     Greybeard-11px.ttf (the smallest Greybeard source available)
 *     at a reduced target size rather than a clean 2x pixel-double,
 *     since there is no smaller Greybeard source to double from.
 *
 * Slot -> Hack pixel size -> line_height -> monospace cell width:
 *   hires_9:  16 px, line_height 19, cell 10
 *   hires_11: 19 px, line_height 23, cell 11
 *   hires_14: 21 px, line_height 26, cell 13
 *   hires_16: 25 px, line_height 30, cell 15
 *   hires_18: 28 px, line_height 34, cell 17
 *   hires_22: 34 px, line_height 41, cell 21
 *   hires_26: 41 px, line_height 50, cell 25
 *   hires_30: 47 px, line_height 58, cell 28
 *   hires_34: 54 px, line_height 66, cell 33
 *   hires_38: 61 px, line_height 73, cell 37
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
 *   hires_cyrillic_NN -- Cyrillic block (0x0400-0x04FF) + the Hryvnia
 *                       sign (0x20B4), gated on CONFIG_KB_LAYOUT_ENABLE_UA.
 *   hires_hebrew_NN   -- Hebrew block (0x0590-0x05FF), rendered from the
 *                       Greybeard TTFs pixel-doubled to match the Hack
 *                       row height, gated on CONFIG_KB_LAYOUT_ENABLE_HE.
 *
 * The base font's lv_font_t.fallback pointer is chained at runtime by
 * hires_init() so the right subset font(s) participate in the LVGL
 * glyph lookup. Callers should invoke hires_init() once during UI
 * startup (after lv_init(), before any text is rendered).
 *
 * Hack license: MIT (https://github.com/source-foundry/Hack)
 * Greybeard license: MIT (https://github.com/flowchartsman/greybeard)
 */

#include "lvgl.h"
#include "sdkconfig.h"

#ifdef __cplusplus
extern "C" {
#endif

extern const lv_font_t hires_9;
extern const lv_font_t hires_11;
extern const lv_font_t hires_14;
extern const lv_font_t hires_16;
extern const lv_font_t hires_18;
extern const lv_font_t hires_22;
extern const lv_font_t hires_26;
extern const lv_font_t hires_30;
extern const lv_font_t hires_34;
extern const lv_font_t hires_38;

#ifdef CONFIG_DRAFTLING_TALL_LINES
/* Indic pack: the same fonts with taller lines (see hires.c). */
extern lv_font_t hires_9_tall;
extern lv_font_t hires_11_tall;
extern lv_font_t hires_14_tall;
extern lv_font_t hires_16_tall;
extern lv_font_t hires_18_tall;
extern lv_font_t hires_22_tall;
extern lv_font_t hires_26_tall;
extern lv_font_t hires_30_tall;
extern lv_font_t hires_34_tall;
extern lv_font_t hires_38_tall;
#endif

#ifdef CONFIG_KB_LAYOUT_ENABLE_UA
extern const lv_font_t hires_cyrillic_9;
extern const lv_font_t hires_cyrillic_11;
extern const lv_font_t hires_cyrillic_14;
extern const lv_font_t hires_cyrillic_16;
extern const lv_font_t hires_cyrillic_18;
extern const lv_font_t hires_cyrillic_22;
extern const lv_font_t hires_cyrillic_26;
extern const lv_font_t hires_cyrillic_30;
extern const lv_font_t hires_cyrillic_34;
extern const lv_font_t hires_cyrillic_38;
#endif

#ifdef CONFIG_KB_LAYOUT_ENABLE_HE
extern const lv_font_t hires_hebrew_9;
extern const lv_font_t hires_hebrew_11;
extern const lv_font_t hires_hebrew_14;
extern const lv_font_t hires_hebrew_16;
extern const lv_font_t hires_hebrew_18;
extern const lv_font_t hires_hebrew_22;
extern const lv_font_t hires_hebrew_26;
extern const lv_font_t hires_hebrew_30;
extern const lv_font_t hires_hebrew_34;
extern const lv_font_t hires_hebrew_38;
#endif

/* Wire up the runtime fallback chain so the base fonts pick up
 * Cyrillic and/or Hebrew coverage when those layouts are enabled.
 * Safe to call once after lv_init(). */
void hires_init(void);

#ifdef __cplusplus
}
#endif
