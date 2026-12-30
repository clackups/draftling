/* Markdown editing behaviour -- see editor_format.h. */

#include <cstring>
#include "editor_format.h"

static void md_scan_init(fmt_scan_t *sc)
{
    sc->in_code = false;
}

static void md_parse(fmt_scan_t *sc, const char *lt, size_t ll, md_line_info_t *mi)
{
    int line = sc->line++;
    if (!mi) {
        if (md_is_code_fence(lt, ll)) sc->in_code = !sc->in_code;
        return;
    }
    md_parse_line(lt, ll, mi, sc->in_code);
    if (mi->type == MD_LINE_CODE_FENCE) sc->in_code = !sc->in_code;

    /* A hard break at the end of a block (before an empty line, a
     * heading, a new list item, ... or the end of the document) breaks
     * nothing. Paragraph text continues a paragraph, a list item (as
     * its continuation line) or a blockquote; a quote line continues a
     * blockquote. */
    if (mi->type != MD_LINE_PARAGRAPH && mi->type != MD_LINE_BLOCKQUOTE &&
        mi->type != MD_LINE_BULLET && mi->type != MD_LINE_NUMBERED) return;
    if (line + 1 >= editor_get_line_count()) return;
    size_t nll;
    const char *nx = editor_get_line(line + 1, &nll);
    static md_line_info_t next;     /* too large for the LVGL task stack */
    md_parse_line(nx, nll, &next, sc->in_code);
    mi->next_continues = next.type == MD_LINE_PARAGRAPH ||
        (mi->type == MD_LINE_BLOCKQUOTE && next.type == MD_LINE_BLOCKQUOTE);
}

static void hide_range(fmt_marks_t *m, size_t from, size_t to)
{
    if (to > from) memset(m->hide + from, 1, to - from);
}

/* Raw byte offset, within the line, of the cell that shows a hard line
 * break at the end of content [off, end): an unescaped trailing
 * backslash, or the last of two or more trailing spaces after some
 * text. -1 if the content does not end with one. */
static long hard_break_cell(const char *lt, size_t off, size_t end)
{
    size_t bs = 0;
    while (end - bs > off && lt[end - 1 - bs] == '\\') bs++;
    if (bs & 1) return (long)end - 1;
    size_t sp = 0;
    while (end - sp > off && lt[end - 1 - sp] == ' ') sp++;
    if (sp >= 2 && end - sp > off) return (long)end - 1;
    return -1;
}

static void md_mark(const md_line_info_t *mi, bool reveal, fmt_marks_t *m)
{
    /* A hard line break -- the next line continues the same paragraph
     * on a new row -- is shown as a return arrow in place of its
     * marker, even on the cursor line (1:1, like the bullet). Not while
     * the cursor sits in the trailing run of spaces / backslashes,
     * though: there the user is still typing (or the line already had
     * an invisible trailing space and one more was just added before
     * it), and the break only means something once Enter takes the
     * cursor to the next line. The scan (md_parse) has already checked
     * the line type and that the next line continues the block. */
    if (mi->next_continues) {
        const char *lt = mi->content - m->content_off;
        long cell = hard_break_cell(lt, m->content_off, m->content_end);
        if (cell >= 0 && m->cursor >= 0) {
            size_t run = m->content_end;
            while (run > m->content_off &&
                   (lt[run - 1] == ' ' || lt[run - 1] == '\\')) run--;
            if ((size_t)m->cursor >= run) cell = -1;
        }
        if (cell >= 0) m->rflags[cell] |= DECO_BREAK;
    }

    switch (mi->type) {
    case MD_LINE_H1: case MD_LINE_H2: case MD_LINE_H3: case MD_LINE_H4:
        if (!reveal) hide_range(m, 0, m->content_off);
        for (size_t b = m->content_off; b < m->content_end; b++) m->rflags[b] |= DECO_BOLD;
        break;
    case MD_LINE_BLOCKQUOTE:
    case MD_LINE_CODE_FENCE:
        /* The quote bar / code box already mark these lines. */
        if (!reveal) hide_range(m, 0, m->content_off);
        break;
    case MD_LINE_BULLET:
        /* The "-" / "*" / "+" marker sits two bytes before the content;
         * it is replaced by a drawn bullet even on the cursor line (1:1,
         * so the mapping is unaffected). */
        if (m->content_off >= 2) m->rflags[m->content_off - 2] |= DECO_BULLET;
        m->bullet_level = (uint8_t)(mi->indent_level > 255 ? 255 : mi->indent_level);
        break;
    case MD_LINE_HR:
        if (!reveal) {
            hide_range(m, 0, m->ll);
            m->hr = true;
        }
        break;
    default:
        break;
    }
}

static void md_layout(lv_obj_t *label, md_line_type_t type, int32_t w)
{
    (void)label;
    (void)type;
    (void)w;
}

/* Single-line classification (no surrounding code-fence context):
 * only plain paragraphs and empty lines without inline spans, tabs or
 * a hard line break display their raw text verbatim. */
static bool md_line_is_plain(const char *lt, size_t ll)
{
    md_line_info_t mi;
    md_parse_line(lt, ll, &mi, false);
    if (mi.type != MD_LINE_PARAGRAPH && mi.type != MD_LINE_EMPTY) return false;
    if (mi.span_count > 0) return false;
    if (mi.type == MD_LINE_PARAGRAPH &&
        hard_break_cell(lt, (size_t)(mi.content - lt), ll) >= 0) return false;
    return memchr(lt, '\t', ll) == NULL;
}

static bool md_enter(bool shift, bool append_only)
{
    (void)append_only;
    (void)shift;
    return false;
}

static bool md_tab(bool append_only)
{
    (void)append_only;
    return false;
}

/* Some keyboard layouts (Ukrainian) have no "#" but a numero sign
 * (U+2116): a space typed after one to four of them at the start of a
 * line turns them into the hashes of a heading. */
#define NUMERO     "\xE2\x84\x96"
#define NUMERO_LEN (sizeof(NUMERO) - 1)

static bool md_typed(const char *text, bool append_only)
{
    (void)append_only;      /* the marker just typed, not older text */
    if (strcmp(text, " ") != 0) return false;

    char before[64];
    size_t n = editor_peek_before(before, sizeof(before));
    if (n == sizeof(before)) return false;      /* maybe not the line's start */
    size_t i = 0;
    while (i < n && (before[i] == ' ' || before[i] == '\t')) i++;
    size_t marks = (n - i) / NUMERO_LEN;
    if (marks < 1 || marks > 4 || (n - i) % NUMERO_LEN != 0) return false;
    for (size_t k = i; k < n; k += NUMERO_LEN)
        if (memcmp(before + k, NUMERO, NUMERO_LEN) != 0) return false;

    /* Not in a code block, where "#" is no heading either. */
    int line, col;
    editor_get_cursor_pos(&line, &col);
    bool in_code = false;
    for (int l = 0; l < line; l++) {
        size_t ll;
        const char *lt = editor_get_line(l, &ll);
        if (md_is_code_fence(lt, ll)) in_code = !in_code;
    }
    if (in_code) return false;

    if (!editor_insert_text(" ", 1)) return false;
    /* An undo action of its own: Ctrl+Z gives the numero signs back. */
    editor_undo_seal();
    static const char hashes[] = "#### ";
    editor_replace_before(marks * NUMERO_LEN + 1, hashes + 4 - marks);
    editor_undo_seal();
    return true;
}

static const fmt_help_row_t md_help[] = {
    { "# Title",      "Heading 1" },
    { "## .. ####",   "Headings 2 to 4" },
    { "",             "Without # on the keyboard: type " NUMERO " (up to four) "
                      "and a space" },
    { "**bold**",     "Bold (also __bold__)" },
    { "*italic*",     "Italic (also _italic_)" },
    { "***both***",   "Bold italic" },
    { "~~text~~",     "Strikethrough" },
    { "`code`",       "Inline code" },
    { "- item",       "Bullet list (also * or +); indent to nest" },
    { "1. item",      "Numbered list" },
    { "> text",       "Blockquote" },
    { "```",          "Start / end a code block" },
    { "---",          "Horizontal rule" },
    { "\\*",          "Backslash: type a marker literally" },
    { "text\\",       "Line break (also two spaces at the end)" },
    { NULL, NULL },
};

extern const editor_format_t md_editor_format = {
    md_scan_init,
    md_parse,
    md_mark,
    md_layout,
    md_line_is_plain,
    md_enter,
    md_tab,
    "Markdown formatting",
    md_help,
    NULL,
    NULL,
    NULL,
    md_typed,
    NULL,
};
