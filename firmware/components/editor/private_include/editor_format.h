#pragma once

/* Per-format editing behaviour, private to the editor component.
 *
 * A document is Markdown, Fountain or plain text (editor_get_format()).
 * editor_ui.cpp owns everything the formats share -- line labels,
 * cursor, selection, the WYSIWYG decoration painter -- and asks the
 * active document's editor_format_t for what differs: how a line is
 * classified (with any state carried from the lines above it), which
 * raw bytes are hidden markers and which get a line-wide decoration,
 * the per-element label layout, whether the e-paper typing fast path
 * may be used, and format-specific Enter / Tab behaviour.
 *
 * md_editor.cpp implements Markdown, fountain_editor.cpp Fountain,
 * text_editor.cpp plain text and neo_editor.cpp NEO chapters. */

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include "sdkconfig.h"
#include "lvgl.h"
#include "editor.h"
#include "md_parser.h"
#include "fountain_parser.h"

/* Per-character decoration flags painted over a line label. */
enum {
    DECO_BOLD   = 0x01,
    DECO_ITALIC = 0x02,
    DECO_STRIKE = 0x04,
    DECO_CODE   = 0x08,
    DECO_BULLET = 0x10,   /* list-marker cell: draw a bullet dot */
    DECO_UNDER  = 0x20,   /* Fountain _underline_ */
    DECO_BREAK  = 0x40,   /* hard line-break marker cell: draw a return arrow */
};

/* State threaded through a document's lines from the top. */
typedef struct {
    int         line;       /* index of the line parse_line() sees next */
    size_t      cursor;     /* cursor byte offset in the document */
    bool        in_code;    /* Markdown: inside a fenced code block */
    ftn_state_t ftn;        /* Fountain: element state */
    bool        neo_cont;   /* NEO: the line above ends in a line break */
} fmt_scan_t;

/* Line-wide marks a format sets for one classified line. hide and
 * rflags have one entry per raw byte (ll of them); content_off /
 * content_end delimit md_line_info_t::content within the line. */
typedef struct {
    uint8_t *hide;          /* 1 = marker byte not shown */
    uint8_t *rflags;        /* DECO_* per raw byte */
    size_t   ll;
    size_t   content_off;
    size_t   content_end;
    long     cursor;        /* cursor byte offset in the line when it is
                             * the focused cursor line (reveal), else -1 */
    bool     hr;            /* draw a horizontal rule */
    uint8_t  bullet_level;  /* list nesting, picks the bullet shape */
} fmt_marks_t;

/* One row of a format's cheat sheet on the help screen (Ctrl+H):
 * what to type and what it produces. */
typedef struct {
    const char *syntax;
    const char *meaning;
} fmt_help_row_t;

/* Completions offered in a drop-down list while the user types: the
 * typed text is doc[start, start + len) and ends at the cursor. */
#define FMT_SUGGEST_MAX 5
#define FMT_SUGGEST_LEN 64

typedef struct {
    size_t start;
    size_t len;
    int    count;
    char   names[FMT_SUGGEST_MAX][FMT_SUGGEST_LEN];
} fmt_suggest_t;

typedef struct {
    void (*scan_init)(fmt_scan_t *sc);
    /* Classify lt[0, ll) -- line sc->line of the active document --
     * and advance sc past it (sc->line++). mi may be NULL. Lines are
     * parsed in order; a format may look at the next line with
     * editor_get_line(sc->line + 1), which leaves lt valid. */
    void (*parse_line)(fmt_scan_t *sc, const char *lt, size_t ll,
                       md_line_info_t *mi);
    /* Hide the line's markers (unless reveal: the focused cursor line)
     * and set line-wide decorations. Inline spans are applied by the
     * caller. */
    void (*mark_line)(const md_line_info_t *mi, bool reveal, fmt_marks_t *m);
    /* Local styles on top of the line type's shared style; w is the
     * label width. */
    void (*apply_layout)(lv_obj_t *label, md_line_type_t type, int32_t w);
    /* The line displays as its raw text with no styling, so the
     * e-paper typing fast path's per-character math applies. */
    bool (*line_is_plain)(const char *lt, size_t ll);
    /* Key hooks for the focused document: return true when the key was
     * handled (the text may have changed). */
    bool (*handle_enter)(bool shift, bool append_only);
    bool (*handle_tab)(bool append_only);
    /* Help screen: section title and formatting cheat sheet, the rows
     * terminated by { NULL, NULL }. */
    const char           *help_title;
    const fmt_help_row_t *help;
    /* Fill s with completions for the text just typed before the
     * cursor; returns false (s->count 0) when there are none. NULL
     * when the format offers none. */
    bool (*suggest)(fmt_suggest_t *s);
    /* A letter typed at the cursor now would be part of a heading the
     * format writes in capitals (Fountain: a Scene Heading), so the
     * editor may type it as if Caps Lock were on. NULL when the
     * format has none. */
    bool (*caps_at_cursor)(void);
    /* Called after a character was typed: when it completed the start
     * of such a heading (Fountain: "int" + "." or space), put the
     * heading's tag before the cursor in capitals. Returns true when
     * it changed the text. NULL when the format has none. */
    bool (*caps_fix_tag)(void);
    /* Called with the text of a typed key before it goes in (no
     * selection; in append-only editing the cursor is at the end of the
     * document): return true when the format has put it in itself,
     * changed (NEO: dashes, quotation marks, capitals; Markdown: numero
     * signs to heading hashes). NULL when the format has none. */
    bool (*typed)(const char *text, bool append_only);
    /* Backspace (forward false) or Delete with no selection: return true
     * when the format handled it (NEO: a section break goes whole).
     * NULL when the format has none. */
    bool (*handle_delete)(bool forward, bool append_only);
} editor_format_t;

extern const editor_format_t md_editor_format;
extern const editor_format_t fountain_editor_format;
extern const editor_format_t text_editor_format;
/* only with the NEO feature pack (CONFIG_DRAFTLING_FEATURE_NEO) */
extern const editor_format_t neo_editor_format;

/* The format of the active document. */
static inline const editor_format_t *editor_format_active(void)
{
    switch (editor_get_format()) {
    case EDITOR_DOC_FOUNTAIN: return &fountain_editor_format;
    case EDITOR_DOC_TEXT:     return &text_editor_format;
#if defined(CONFIG_DRAFTLING_FEATURE_NEO)
    case EDITOR_DOC_NEO:      return &neo_editor_format;
#endif
    default:                  return &md_editor_format;
    }
}

/* Start a top-to-bottom scan of the active document. */
static inline void editor_format_scan_begin(const editor_format_t *f, fmt_scan_t *sc)
{
    sc->line = 0;
    sc->cursor = editor_get_cursor();
    f->scan_init(sc);
}
