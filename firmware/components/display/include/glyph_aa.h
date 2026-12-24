#pragma once

/*
 * Anti-aliased text on color and grey screens (see lv_glyph_aa.c).
 *
 * Every Draftling font is 1 bit per pixel. With anti-aliasing on, the
 * LVGL software renderer gets each 1-bpp glyph smoothed into 17 levels
 * of coverage before it is blended, so diagonal and curved strokes get
 * soft edges on a color or grey panel. Off by default at this level;
 * the editor turns it on from its setting on those builds only (a 1-bpp panel
 * would threshold the grey edges away again).
 *
 * Glyph bitmaps are not cached, so a change shows on the next redraw:
 * invalidate what is on screen after calling glyph_aa_set_enabled().
 */

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

void glyph_aa_set_enabled(bool on);
bool glyph_aa_enabled(void);

#ifdef __cplusplus
}
#endif
