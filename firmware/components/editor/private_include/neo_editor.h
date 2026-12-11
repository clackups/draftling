#pragma once

/* What the NEO chapter format (neo_editor.cpp) asks of the editor UI
 * for NEO's editing gestures. */

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    /* The chapter being edited is part of the story (NEO's chapter,
     * unnumbered, prologue and epilogue kinds): only there does Enter
     * make section breaks and new chapters. NULL: always. */
    bool (*is_story)(void);
    /* The third Enter: the text from line `line` on becomes a new
     * chapter after this one, and the section break on the line above
     * goes. Saves both and shows the new chapter. */
    void (*split)(int line);
    /* The book's writing language for quotation marks and dashes ("":
     * English). NULL: English. */
    const char *(*language)(void);
    /* The fonts can draw this code point (typing aids that would type
     * one they cannot are left out). NULL: all. */
    bool (*has_glyph)(uint32_t cp);
} neo_editor_host_t;

void neo_editor_set_host(const neo_editor_host_t *host);

/* NEO's style keys in a chapter: key 'b' bold, 'i' italic, 'u'
 * underline, 's' strikethrough. The selection, else the word at the
 * cursor, else a pair of markers with the cursor between them (or, on
 * an empty pair, the pair removed; before a closing marker, the cursor
 * moved past it). The style is removed when all of the text has it.
 * Returns a status message, or NULL. */
const char *neo_toggle_style(char key, bool append_only);

#ifdef __cplusplus
}
#endif
