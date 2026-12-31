/*
 * Fix for right-aligned right-to-left text in LVGL 9 (still present in
 * LVGL master as of 9.6).
 *
 * lv_draw_label() and lv_label_get_letter_pos() / _get_letter_on()
 * right-align a row with lv_text_get_line_width(), which leaves out
 * the row's trailing ("hanging") spaces: the row is placed as if they
 * were not there. That suits left-to-right text, where those spaces
 * sit at the right end and may hang over the edge. In a right-to-left
 * row the bidi reordering puts them at the LEFT end, before the first
 * drawn glyph, so the whole row is pushed right by their width and its
 * last letters land past the right edge. In the editor this hit every
 * Hebrew line just after Space was typed, and every soft-wrapped row of
 * a Hebrew paragraph (the space at a wrap point stays on the row).
 *
 * The linker wraps lv_text_get_line_width() (-Wl,--wrap, see
 * CMakeLists.txt). For a row that reads right to left the wrapper
 * counts the trailing spaces as well, so the row is placed with its
 * last letter at the right edge and the spaces to its left. Calls from
 * inside lv_text.c itself (lv_text_get_size()) are not wrapped; they
 * only size content-width labels.
 *
 * The row's direction uses LVGL's own rule (lv_bidi_detect_base_dir():
 * right to left if any strong right-to-left character follows), applied
 * from the row's start to the end of the label text. A Latin-only row
 * after the last Hebrew word of a paragraph therefore still counts as
 * left to right; it keeps LVGL's behaviour, off by its trailing space.
 *
 * lv_bidi_detect_base_dir() itself is wrapped as well, to answer with
 * the byte scan below: a label asks it for every cursor position and
 * drawing, each time over the whole paragraph.
 */

#include "lvgl.h"
#if LVGL_VERSION_MAJOR != 9 || LVGL_VERSION_MINOR < 6
#error "Draftling needs LVGL 9.6 or later (lv_text_get_line_width()). This build has an older one: delete firmware/dependencies.lock and firmware/managed_components/, then build again."
#endif
#include "src/misc/lv_text_private.h"
#include "src/misc/lv_bidi_private.h"

#if LV_USE_BIDI
/* lv_bidi_detect_base_dir() == LV_BASE_DIR_RTL, without decoding: it
 * reports right to left when any character of LVGL's right-to-left set
 * (lv_bidi_letter_is_rtl(): U+0590..U+06FF, U+202E, U+FB1D..U+FDFF,
 * U+FE70..U+FEFF) occurs up to the end of the string. That function
 * decodes and classifies every character to the end, and this wrapper
 * runs for every row of a label that ends in a space -- every
 * soft-wrapped row -- so it walked the rest of the paragraph once per
 * row: on a paragraph of 20+ rows the label measurement got several
 * times slower, and typing in it lagged by tens of ms per key. This
 * byte scan is the same test at a fraction of the cost. */
static bool text_has_rtl(const char *txt)
{
    const unsigned char *s = (const unsigned char *)txt;
    for (; *s; s++) {
        unsigned char c = *s;
        if (c < 0xD6) continue;
        if (c <= 0xDB) {
            /* U+0580..U+06FF; U+0580..U+058F (Armenian) is not RTL. */
            if (c == 0xD6 && (s[1] < 0x90 || s[1] > 0xBF)) continue;
            return true;
        }
        if (c == 0xE2) {
            if (s[1] == 0x80 && s[2] == 0xAE) return true;  /* U+202E */
            continue;
        }
        if (c == 0xEF && s[1] >= 0x80 && s[2] >= 0x80 &&
            s[1] <= 0xBF && s[2] <= 0xBF) {
            uint32_t cp = 0xF000u | ((uint32_t)(s[1] & 0x3F) << 6) | (s[2] & 0x3F);
            if ((cp >= 0xFB1D && cp <= 0xFDFF) || (cp >= 0xFE70 && cp <= 0xFEFF))
                return true;
        }
    }
    return false;
}

lv_base_dir_t __real_lv_bidi_detect_base_dir(const char *txt);

lv_base_dir_t __wrap_lv_bidi_detect_base_dir(const char *txt)
{
    if (text_has_rtl(txt)) return LV_BASE_DIR_RTL;
    /* Without a right-to-left character LVGL falls back to its default
     * direction, which is left to right unless configured otherwise. */
    if (LV_BIDI_BASE_DIR_DEF == LV_BASE_DIR_RTL)
        return __real_lv_bidi_detect_base_dir(txt);
    return LV_BASE_DIR_LTR;
}

static bool reads_rtl(const char *txt)
{
    return __wrap_lv_bidi_detect_base_dir(txt) == LV_BASE_DIR_RTL;
}
#endif

int32_t __real_lv_text_get_line_width(const char *txt, uint32_t length,
                                      const lv_font_t *font,
                                      const lv_text_attributes_t *attributes);

int32_t __wrap_lv_text_get_line_width(const char *txt, uint32_t length,
                                      const lv_font_t *font,
                                      const lv_text_attributes_t *attributes)
{
#if LV_USE_BIDI
    if (txt && font) {
        uint32_t len = 0;
        while (len < length && txt[len] != '\0') len++;
        /* Only rows ending in a space differ; '\n' / '\r' are not drawn. */
        uint32_t end = len;
        while (end > 0 && (txt[end - 1] == '\n' || txt[end - 1] == '\r')) end--;
        if (end > 0 && txt[end - 1] == ' ' &&
            reads_rtl(txt)) {
            return lv_text_get_width(txt, end, font, attributes);
        }
    }
#endif
    return __real_lv_text_get_line_width(txt, length, font, attributes);
}
