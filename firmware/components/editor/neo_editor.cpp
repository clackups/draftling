/* NEO chapter editing behaviour -- see editor_format.h and neo_html.h.
 *
 * A line is a paragraph (or its continuation after a line break), an
 * empty paragraph, a section break ("***", drawn as a rule) or a block
 * of other markup ("{=html}...", shown as code). Markers, escapes and
 * the paragraph's {attributes} are hidden except on the cursor line;
 * footnotes and placeholders stay visible in a box. */

#include <cctype>
#include <cstdlib>
#include <cstring>
#include <string>
#include "editor.h"
#include "editor_format.h"
#include "neo_editor.h"
#include "neo_html.h"
#include "neo_typing.h"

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

/* ---- NEO's editing gestures (app/typing.js, paragraphs.js and
 * typing-rules.js of NEO) ----
 *
 * Enter once: a new paragraph. Enter on an empty paragraph under text
 * (the second Enter at the end of the text, or the second of a run of
 * Enters inside it): a section break "***". Enter under a section break
 * (the third): the chapter splits there. Only in story chapters; on the
 * other pages (dedication, part, ...) Enter is a new paragraph.
 * Shift+Enter: a flush paragraph (no indent). Backspace or Delete next
 * to or on a section break removes it whole; Backspace at the start of
 * a poetry or flush paragraph makes it prose. Typed keys go through
 * neo_typing_rule(). */

static neo_editor_host_t s_host;

extern "C" void neo_editor_set_host(const neo_editor_host_t *host)
{
    if (host) s_host = *host;
    else memset(&s_host, 0, sizeof(s_host));
}

static std::string line_str(int line)
{
    size_t ll = 0;
    const char *p = editor_get_line(line, &ll);
    return p ? std::string(p, ll) : std::string();
}

static size_t line_off(int line)
{
    size_t ll = 0, off = 0;
    editor_get_line_off(line, &ll, &off);
    return off;
}

/* The line goes on from a line ending in a break: no prefix, and it is
 * not where its paragraph starts. */
static bool is_continuation(int line)
{
    if (line <= 0) return false;
    std::string p = line_str(line - 1);
    return neo_line_continues(p.data(), p.size());
}

static int para_first(int line)
{
    while (line > 0 && is_continuation(line)) line--;
    return line;
}

static bool line_is_break(int line)
{
    if (line < 0 || line >= editor_get_line_count() || is_continuation(line)) return false;
    std::string l = line_str(line);
    return neo_line_is_break(l.data(), l.size());
}

static bool blank_from(const std::string &s, size_t from)
{
    for (size_t i = from; i < s.size(); i++)
        if (!isspace((unsigned char)s[i])) return false;
    return true;
}

/* An empty paragraph: no text after its prefix, and no break going on. */
static bool line_is_empty_para(int line)
{
    if (is_continuation(line)) return false;
    std::string l = line_str(line);
    if (neo_line_is_raw(l.data(), l.size()) || neo_line_continues(l.data(), l.size())) return false;
    return blank_from(l, neo_line_body(l.data(), l.size()));
}

static std::string prefix_of(int line)
{
    std::string l = line_str(para_first(line));
    return l.substr(0, neo_line_body(l.data(), l.size()));
}

/* The class attribute's value inside a prefix's braces: its start, end;
 * npos when there is none. */
static size_t class_attr(const std::string &in, size_t *vs, size_t *ve)
{
    for (size_t i = 0; i + 7 <= in.size(); i++) {
        if ((i == 0 || in[i - 1] == ' ') && in.compare(i, 7, "class=\"") == 0) {
            size_t e = in.find('"', i + 7);
            if (e == std::string::npos) return std::string::npos;
            *vs = i + 7;
            *ve = e;
            return i;
        }
    }
    return std::string::npos;
}

static bool has_class(const std::string &pre, const char *cls)
{
    if (pre.size() < 2) return false;
    std::string in = pre.substr(1, pre.size() - 2);
    size_t vs, ve;
    if (class_attr(in, &vs, &ve) == std::string::npos) return false;
    std::string v = " " + in.substr(vs, ve - vs) + " ";
    return v.find(std::string(" ") + cls + " ") != std::string::npos;
}

/* The prefix with class cls added or taken out ("" when nothing is left). */
static std::string set_class(const std::string &pre, const char *cls, bool on)
{
    std::string in = pre.size() >= 2 ? pre.substr(1, pre.size() - 2) : std::string();
    size_t vs, ve;
    size_t at = class_attr(in, &vs, &ve);
    if (at == std::string::npos) {
        if (!on) return pre;
        in += in.empty() ? "" : " ";
        in += std::string("class=\"") + cls + "\"";
    } else {
        std::string v = in.substr(vs, ve - vs), out;
        bool have = false;
        size_t i = 0;
        while (i < v.size()) {
            size_t j = v.find(' ', i);
            if (j == std::string::npos) j = v.size();
            std::string tok = v.substr(i, j - i);
            if (tok == cls) have = true;
            if (!tok.empty() && (on || tok != cls)) out += (out.empty() ? "" : " ") + tok;
            i = j + 1;
        }
        if (on && !have) out += (out.empty() ? "" : " ") + std::string(cls);
        if (out.empty()) {
            /* the attribute goes, and a space next to it */
            size_t e = ve + 1;
            if (e < in.size() && in[e] == ' ') e++;
            else if (at > 0) at--;
            in.erase(at, e - at);
        } else {
            in.replace(vs, ve - vs, out);
        }
    }
    return in.empty() ? std::string() : "{" + in + "}";
}

static bool replace_at(size_t s, size_t e, const std::string &with, size_t cursor)
{
    if (editor_replace_range(s, e, with.c_str()) != ESP_OK) return false;
    editor_set_cursor(cursor);
    return true;
}

/* NEO's typing aids on the key text (one code point, "" for the end of
 * the paragraph, Enter): true when the text was changed (and the key,
 * when there is one, typed). */
static bool apply_typing_rule(const char *key)
{
    int line = 0;
    editor_get_cursor_pos(&line, NULL);
    size_t cur = editor_get_cursor();
    size_t off = line_off(line);
    int first = para_first(line);
    std::string fl = line_str(first);
    if (neo_line_is_raw(fl.data(), fl.size())) return false;
    std::string cl = line_str(line);
    if (cur < off || cur - off > cl.size()) return false;
    if (first == line && neo_line_is_break(cl.data(), cl.size())) return false;
    std::string raw;
    for (int l = first; l < line; l++) raw += line_str(l) + "\n";
    raw += cl.substr(0, cur - off);
    std::string pre = fl.substr(0, neo_line_body(fl.data(), fl.size()));
    unsigned flags = (has_class(pre, "poetry") || has_class(pre, "litrpg")) ? NEO_TYPE_NO_CAPS : 0;

    size_t pl = 0;
    char *plain = neo_text_to_plain(raw.data(), raw.size(), "\n", NULL, &pl);
    if (!plain) return false;
    char *chapter = NULL;
    size_t chl = 0;
    if (!strcmp(key, "\"")) {
        size_t len = 0;
        const char *t = editor_text_begin(&len);
        chapter = t ? neo_text_to_plain(t, len, "\n", NULL, &chl) : NULL;
        editor_text_end();
    }
    const char *lang = s_host.language ? s_host.language() : "";
    neo_typed_t r;
    bool ok = neo_typing_rule(plain, pl, key, lang, chapter, chl, flags, &r);
    /* the part replaced must be the text typed, not markup the plain
     * text leaves out, and stay on this line */
    ok = ok && r.del <= pl && r.del <= cur - off && r.del <= raw.size() &&
         memcmp(raw.data() + raw.size() - r.del, plain + pl - r.del, r.del) == 0;
    free(plain);
    free(chapter);
    if (!ok) return false;
    for (const unsigned char *p = (const unsigned char *)r.out; *p;) {
        uint32_t cp = *p;
        int k = cp < 0x80 ? 0 : (cp >> 5) == 6 ? 1 : (cp >> 4) == 14 ? 2 : 3;
        cp &= k ? (0x3F >> k) : 0x7F;
        p++;
        for (int j = 0; j < k && (*p & 0xC0) == 0x80; j++) cp = (cp << 6) | (*p++ & 0x3F);
        if (cp >= 0x80 && s_host.has_glyph && !s_host.has_glyph(cp)) return false;
    }
    return editor_replace_before(r.del, r.out);
}

/* consecutive Enters: the state the last one left */
static const editor_doc_t *s_run_doc;
static uint32_t s_run_gen;
static size_t s_run_cur;
static int s_run;

static void run_note(void)
{
    editor_doc_t *doc = editor_get_active();
    s_run_doc = doc;
    s_run_gen = doc ? editor_doc_generation(doc) : 0;
    s_run_cur = editor_get_cursor();
}

static bool enter_gesture(void)
{
    apply_typing_rule("");   /* "Espere -" then Enter: the dash first */
    int line = 0;
    editor_get_cursor_pos(&line, NULL);
    size_t cur = editor_get_cursor();
    size_t off = line_off(line);
    std::string l = line_str(line);
    bool cont = is_continuation(line);
    size_t body = cont ? 0 : neo_line_body(l.data(), l.size());
    size_t pos = cur >= off ? cur - off : 0;
    if (!cont && neo_line_is_raw(l.data(), l.size())) return editor_insert_newline();
    if (s_host.is_story && !s_host.is_story()) return editor_insert_newline();
    if (!cont && neo_line_is_break(l.data(), l.size())) return true;   /* nothing */

    std::string pre = prefix_of(line);
    if (has_class(pre, "poetry") || has_class(pre, "flush")) {
        /* Enter steps back into prose: an empty line becomes an ordinary
         * paragraph, otherwise the new paragraph is plain */
        if (line_is_empty_para(line)) {
            std::string np = set_class(set_class(pre, "poetry", false), "flush", false);
            return replace_at(off, off + body, np, off + np.size());
        }
        return editor_insert_newline();
    }

    bool prev_break = line_is_break(line - 1);
    if (!line_is_empty_para(line)) {
        bool at_start = !cont && pos <= body;
        if (at_start && s_run >= 2 && line > 0) {
            if (prev_break) {
                if (s_host.split) s_host.split(line);
                return true;
            }
            /* a section break above the paragraph: the empty one there,
             * or a new line */
            if (line_is_empty_para(line - 1)) {
                size_t poff = line_off(line - 1);
                std::string pl = line_str(line - 1);
                long delta = 3 - (long)pl.size();
                return replace_at(poff, poff + pl.size(), "***", (size_t)((long)off + delta) + body);
            }
            return replace_at(off, off, "***\n", off + 4 + body);
        }
        return editor_insert_newline();
    }
    if (line > 0 && prev_break) {
        if (s_host.split) s_host.split(line);
        return true;
    }
    if (line > 0) return replace_at(off, off + l.size(), "***\n", off + 4);
    return editor_insert_newline();
}

/* Shift+Enter: a flush paragraph. In a flush or poetry paragraph,
 * another one like it; at the start of a paragraph (or in an empty one),
 * that paragraph goes flush; elsewhere the text after the cursor
 * becomes one. */
static bool shift_enter(void)
{
    int line = 0;
    editor_get_cursor_pos(&line, NULL);
    size_t cur = editor_get_cursor();
    size_t off = line_off(line);
    std::string l = line_str(line);
    bool cont = is_continuation(line);
    size_t body = cont ? 0 : neo_line_body(l.data(), l.size());
    size_t pos = cur >= off ? cur - off : 0;
    if (!cont && neo_line_is_raw(l.data(), l.size())) return editor_insert_newline();
    if (!cont && neo_line_is_break(l.data(), l.size())) return true;
    if (pos < body) {   /* not inside the hidden prefix */
        editor_set_cursor(off + body);
        pos = body;
        cur = off + body;
    }
    std::string pre = prefix_of(line);
    if (has_class(pre, "poetry") || has_class(pre, "flush"))
        return editor_insert_text(("\n" + pre).data(), pre.size() + 1);
    std::string np = set_class(pre, "flush", true);
    if (line_is_empty_para(line) || (!cont && pos == body))
        return replace_at(off, off + body, np, cur - body + np.size());
    return editor_insert_text(("\n" + np).data(), np.size() + 1);
}

static bool neo_enter(bool shift, bool append_only)
{
    if (append_only || editor_selection_active()) {
        s_run_doc = NULL;
        return false;
    }
    if (shift) {
        s_run_doc = NULL;
        return shift_enter();
    }
    editor_doc_t *doc = editor_get_active();
    bool again = doc && doc == s_run_doc && editor_doc_generation(doc) == s_run_gen &&
                 editor_get_cursor() == s_run_cur;
    s_run = again ? s_run + 1 : 1;
    bool done = enter_gesture();
    run_note();
    return done;
}

static bool neo_delete(bool forward, bool append_only)
{
    if (append_only || editor_selection_active()) return false;
    int line = 0;
    editor_get_cursor_pos(&line, NULL);
    int nlines = editor_get_line_count();
    size_t cur = editor_get_cursor();
    size_t off = line_off(line);
    std::string l = line_str(line);
    bool cont = is_continuation(line);
    size_t body = cont ? 0 : neo_line_body(l.data(), l.size());
    size_t pos = cur >= off ? cur - off : 0;

    if (line_is_break(line)) {
        /* the break goes whole; the cursor goes where the key was heading */
        bool above = line > 0, below = line + 1 < nlines;
        size_t end = off + l.size();
        if (!forward && above) return replace_at(off - 1, end, "", off - 1);
        if (below) return replace_at(off, end + 1, "", off);
        if (above) return replace_at(off - 1, end, "", off - 1);
        return replace_at(off, end, "", off);
    }
    if (!forward) {
        if (cont || pos > body) return false;
        std::string pre = l.substr(0, body);
        if (has_class(pre, "poetry") || has_class(pre, "flush")) {
            std::string np = set_class(set_class(pre, "poetry", false), "flush", false);
            return replace_at(off, off + body, np, off + np.size());
        }
        if (line_is_break(line - 1)) {
            size_t poff = line_off(line - 1);
            return replace_at(poff, off, "", poff + pos);
        }
        return false;
    }
    if (pos < l.size() || line + 1 >= nlines || !line_is_break(line + 1)) return false;
    std::string nl = line_str(line + 1);
    size_t end = off + l.size();
    return replace_at(end, end + 1 + nl.size(), "", end);
}

static bool neo_typed(const char *text)
{
    return apply_typing_rule(text);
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
    { "Enter twice",   "Section break (at the end, or at the start of a paragraph)" },
    { "Enter 3 times", "New chapter from here (in story chapters)" },
    { "Shift+Enter",   "Flush paragraph (no indent)" },
    { "text\\",        "Line break inside a paragraph (a \\ at the line's end)" },
    { "-- ... \" '",   "Dash, ellipsis, quotation marks of the book's language" },
    { "\\*",           "Backslash: type * _ ~ { \\ literally" },
    { "{^note}",       "Footnote" },
    { "{!s-...}",      "Placeholder flag" },
    { "{class=...}",   "Paragraph style from NEO (shown on the cursor line)" },
    { "{=html}",       "Markup NEO wrote that is kept as it is" },
    { "Ctrl+Shift+D",  "Move the selection to the book's Darlings" },
    { "Ctrl+Shift+N",  "Footnote at the cursor" },
    { "Ctrl+Alt+Down", "Next chapter (also Ctrl+PgDn; Up / PgUp: previous)" },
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
    neo_typed,
    neo_delete,
};
