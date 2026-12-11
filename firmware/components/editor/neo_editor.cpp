/* NEO chapter editing behaviour -- see editor_format.h and neo_html.h.
 *
 * A line is a paragraph (or its continuation after a line break), an
 * empty paragraph, a section break ("***", drawn as a rule) or a block
 * of other markup ("{=html}...", shown as code). Markers, escapes and
 * the paragraph's {attributes} are hidden except on the cursor line;
 * footnotes and placeholders stay visible in a box. */

#include <cstring>
#include "editor_format.h"
#include "neo_html.h"

static void neo_scan_init(fmt_scan_t *sc)
{
    sc->neo_cont = false;
}

static void neo_parse(fmt_scan_t *sc, const char *lt, size_t ll, md_line_info_t *mi)
{
    sc->line++;
    bool cont = sc->neo_cont;
    sc->neo_cont = neo_line_continues(lt, ll);
    if (!mi) return;
    mi->content = lt;
    mi->content_len = ll;
    mi->span_count = 0;
    mi->next_continues = false;
    /* indent_level carries "continues the line above" to neo_mark() */
    mi->indent_level = cont ? 1 : 0;
    if (!cont && neo_line_is_raw(lt, ll))           mi->type = MD_LINE_CODE_CONTENT;
    else if (ll == 0)                               mi->type = MD_LINE_EMPTY;
    else if (!cont && ll == 3 && !memcmp(lt, "***", 3)) mi->type = MD_LINE_HR;
    else                                            mi->type = MD_LINE_PARAGRAPH;
}

static void neo_mark(const md_line_info_t *mi, bool reveal, fmt_marks_t *m)
{
    const char *lt = mi->content - m->content_off;
    size_t ll = m->ll;
    if (mi->type == MD_LINE_HR) {
        if (!reveal) {
            memset(m->hide, 1, ll);
            m->hr = true;
        }
        return;
    }
    if (mi->type == MD_LINE_CODE_CONTENT) {
        if (!reveal) memset(m->hide, 1, strlen("{=html}"));
        return;
    }
    if (mi->type != MD_LINE_PARAGRAPH) return;

    size_t body = mi->indent_level ? 0 : neo_line_body(lt, ll);
    if (!reveal && body) memset(m->hide, 1, body);
    uint8_t style = 0;
    size_t pos = body;
    neo_tok_t t;
    while (neo_next_tok(lt, ll, &pos, &t)) {
        bool marker = false;
        switch (t.k) {
        case NEO_TOK_BOLD:   style ^= DECO_BOLD;   marker = true; break;
        case NEO_TOK_ITALIC: style ^= DECO_ITALIC; marker = true; break;
        case NEO_TOK_UNDER:  style ^= DECO_UNDER;  marker = true; break;
        case NEO_TOK_STRIKE: style ^= DECO_STRIKE; marker = true; break;
        case NEO_TOK_TEXT:
            for (size_t b = t.off; b < t.off + t.len; b++) m->rflags[b] |= style;
            break;
        case NEO_TOK_ESC:
            if (!reveal) m->hide[t.off] = 1;
            m->rflags[t.off + 1] |= style;
            break;
        case NEO_TOK_BREAK:
            m->rflags[t.off] |= DECO_BREAK;
            break;
        case NEO_TOK_RAW:
            /* markup kept as it is: an entity shows, a tag does not */
            if (lt[t.off + 1] == '&') {
                for (size_t b = t.off; b < t.off + t.len; b++) m->rflags[b] |= style | DECO_CODE;
            } else if (!reveal) {
                memset(m->hide + t.off, 1, t.len);
            }
            break;
        case NEO_TOK_FN:
        case NEO_TOK_PH:
            for (size_t b = t.off; b < t.off + t.len; b++) m->rflags[b] |= DECO_CODE;
            break;
        }
        if (marker && !reveal) memset(m->hide + t.off, 1, t.len);
    }
}

static void neo_layout(lv_obj_t *label, md_line_type_t type, int32_t w)
{
    (void)label;
    (void)type;
    (void)w;
}

/* Text with none of the syntax's characters displays as typed. */
static bool neo_line_is_plain(const char *lt, size_t ll)
{
    if (ll == 3 && !memcmp(lt, "***", 3)) return false;
    for (size_t i = 0; i < ll; i++)
        if (strchr("\\*_~{\t", lt[i])) return false;
    return true;
}

/* Shift+Enter: a line break inside the paragraph (NEO's <br>). */
static bool neo_enter(bool shift)
{
    if (!shift) return false;
    return editor_insert_char('\\') && editor_insert_newline();
}

static bool neo_tab(bool append_only)
{
    (void)append_only;
    return false;
}

static const fmt_help_row_t neo_help[] = {
    { "*italic*",      "Italic" },
    { "**bold**",      "Bold" },
    { "_underline_",   "Underline" },
    { "~~text~~",      "Strikethrough" },
    { "***",           "Section break (a line of its own)" },
    { "Shift+Enter",   "Line break inside a paragraph (ends the line with \\)" },
    { "\\*",           "Backslash: type * _ ~ { \\ literally" },
    { "{^note}",       "Footnote" },
    { "{!s-...}",      "Placeholder flag" },
    { "{class=...}",   "Paragraph style from NEO (shown on the cursor line)" },
    { "{=html}",       "Markup NEO wrote that is kept as it is" },
    { "Ctrl+Shift+D",  "Move the selection to the book's Darlings" },
    { NULL, NULL },
};

extern const editor_format_t neo_editor_format = {
    neo_scan_init,
    neo_parse,
    neo_mark,
    neo_layout,
    neo_line_is_plain,
    neo_enter,
    neo_tab,
    "NEO chapter formatting",
    neo_help,
    NULL,
    NULL,
    NULL,
};
