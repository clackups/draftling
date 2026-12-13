/* NEO chapter HTML <-> editor text -- see neo_html.h. */

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <cctype>
#include "neo_html.h"

/* ---- growable buffer ---------------------------------------------- */

typedef struct { char *d; size_t n, cap; bool oom; } sb_t;

static void sb_add(sb_t *b, const char *s, size_t n)
{
    if (b->oom) return;
    if (b->n + n + 1 > b->cap) {
        size_t cap = b->cap ? b->cap : 256;
        while (cap < b->n + n + 1) cap *= 2;
        char *d = (char *)realloc(b->d, cap);
        if (!d) { b->oom = true; return; }
        b->d = d;
        b->cap = cap;
    }
    if (n) memcpy(b->d + b->n, s, n);
    b->n += n;
    b->d[b->n] = '\0';
}
static void sb_s(sb_t *b, const char *s) { sb_add(b, s, strlen(s)); }
static void sb_c(sb_t *b, char c) { sb_add(b, &c, 1); }

static char *sb_done(sb_t *b, size_t *out_len)
{
    sb_add(b, "", 0);
    if (b->oom) { free(b->d); return NULL; }
    if (out_len) *out_len = b->n;
    return b->d;
}

static void put_cp(sb_t *b, uint32_t cp)
{
    char u[4];
    if (cp == 0 || cp > 0x10FFFF || (cp >= 0xD800 && cp < 0xE000)) cp = 0xFFFD;
    if (cp < 0x80) { u[0] = (char)cp; sb_add(b, u, 1); }
    else if (cp < 0x800) {
        u[0] = (char)(0xC0 | (cp >> 6)); u[1] = (char)(0x80 | (cp & 0x3F));
        sb_add(b, u, 2);
    } else if (cp < 0x10000) {
        u[0] = (char)(0xE0 | (cp >> 12)); u[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        u[2] = (char)(0x80 | (cp & 0x3F));
        sb_add(b, u, 3);
    } else {
        u[0] = (char)(0xF0 | (cp >> 18)); u[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
        u[2] = (char)(0x80 | ((cp >> 6) & 0x3F)); u[3] = (char)(0x80 | (cp & 0x3F));
        sb_add(b, u, 4);
    }
}

#define NBSP "\xC2\xA0"
#define FN_CHAR "\xE2\x80\x8B"      /* U+200B, the text of a footnote mark */
#define PH_CHAR "\xE2\x9A\x91"      /* U+2691, the text of a placeholder */
#define RAW_LINE "{=html}"

/* ---- entities ------------------------------------------------------- */

/* Decode the entity at s[0] == '&'; returns its length and appends the
 * character, or 0 when it is not one this decodes. */
static size_t decode_entity(const char *s, size_t n, sb_t *out)
{
    static const struct { const char *name; const char *val; } named[] = {
        { "amp", "&" }, { "lt", "<" }, { "gt", ">" }, { "quot", "\"" },
        { "apos", "'" }, { "nbsp", NBSP },
    };
    size_t semi = 1;
    while (semi < n && semi < 12 && s[semi] != ';') semi++;
    if (semi >= n || s[semi] != ';' || semi < 2) return 0;
    if (s[1] == '#') {
        uint32_t cp = 0;
        size_t i = 2;
        bool hex = i < semi && (s[i] == 'x' || s[i] == 'X');
        if (hex) i++;
        if (i >= semi) return 0;
        for (; i < semi; i++) {
            int d = isdigit((unsigned char)s[i]) ? s[i] - '0'
                  : (hex && isxdigit((unsigned char)s[i])) ? (tolower((unsigned char)s[i]) - 'a' + 10) : -1;
            if (d < 0 || cp > 0x10FFFF) return 0;
            cp = cp * (hex ? 16 : 10) + (uint32_t)d;
        }
        put_cp(out, cp);
        return semi + 1;
    }
    for (auto &e : named) {
        if (strlen(e.name) == semi - 1 && memcmp(s + 1, e.name, semi - 1) == 0) {
            sb_s(out, e.val);
            return semi + 1;
        }
    }
    return 0;
}

/* Text as HTML text (in_attr: inside a double-quoted attribute). */
static void html_escape(sb_t *o, const char *s, size_t n, bool in_attr)
{
    for (size_t i = 0; i < n; i++) {
        char c = s[i];
        if (c == '&') sb_s(o, "&amp;");
        else if (c == '<' && !in_attr) sb_s(o, "&lt;");
        else if (c == '>' && !in_attr) sb_s(o, "&gt;");
        else if (c == '"' && in_attr) sb_s(o, "&quot;");
        else if (c == '\xC2' && i + 1 < n && s[i + 1] == '\xA0') { sb_s(o, "&nbsp;"); i++; }
        else sb_c(o, c);
    }
}

/* ---- HTML tags ------------------------------------------------------ */

typedef struct {
    size_t start, end;         /* the tag s[start, end), '<' .. '>' */
    bool   close, selfclose;
    char   name[16];           /* lower case, cut */
    size_t attr_off, attr_end; /* attributes, trimmed */
} tag_t;

/* Parse the tag at s[i] == '<'. False when it is not a tag (a lone
 * '<'), or unterminated. Comments and doctypes come back with an empty
 * name. */
static bool parse_tag(const char *s, size_t n, size_t i, tag_t *t)
{
    memset(t, 0, sizeof(*t));
    t->start = i;
    if (i + 1 >= n) return false;
    if (n - i >= 4 && memcmp(s + i, "<!--", 4) == 0) {
        for (size_t j = i + 4; j + 3 <= n; j++)
            if (memcmp(s + j, "-->", 3) == 0) { t->end = j + 3; return true; }
        return false;
    }
    size_t j = i + 1;
    if (s[j] == '/') { t->close = true; j++; }
    if (j >= n) return false;
    if (s[j] == '!' || s[j] == '?') {
        const char *gt = (const char *)memchr(s + j, '>', n - j);
        if (!gt) return false;
        t->end = (size_t)(gt - s) + 1;
        return true;
    }
    if (!isalpha((unsigned char)s[j])) return false;
    size_t k = 0;
    while (j < n && (isalnum((unsigned char)s[j]) || s[j] == '-')) {
        if (k + 1 < sizeof(t->name)) t->name[k++] = (char)tolower((unsigned char)s[j]);
        j++;
    }
    t->name[k] = '\0';
    size_t a = j;
    char q = 0;
    for (; j < n; j++) {
        if (q) { if (s[j] == q) q = 0; continue; }
        if (s[j] == '"' || s[j] == '\'') q = s[j];
        else if (s[j] == '>') break;
    }
    if (j >= n) return false;
    t->end = j + 1;
    size_t e = j;
    if (e > a && s[e - 1] == '/') { t->selfclose = true; e--; }
    while (a < e && isspace((unsigned char)s[a])) a++;
    while (e > a && isspace((unsigned char)s[e - 1])) e--;
    t->attr_off = a;
    t->attr_end = e;
    return true;
}

static bool is_void(const char *name)
{
    static const char *v[] = { "br", "img", "hr", "input", "meta", "link", "wbr", "col",
                               "area", "source", "embed", "track", "param", "base" };
    for (auto x : v) if (strcmp(name, x) == 0) return true;
    return false;
}

/* The value of attribute `want` in a[0, n), entities decoded, into out
 * (cleared first); false when it is absent. */
static bool attr_value(const char *a, size_t n, const char *want, sb_t *out)
{
    out->n = 0;
    sb_add(out, "", 0);
    size_t i = 0, wl = strlen(want);
    while (i < n) {
        while (i < n && isspace((unsigned char)a[i])) i++;
        size_t ns = i;
        while (i < n && !isspace((unsigned char)a[i]) && a[i] != '=') i++;
        size_t nl = i - ns;
        while (i < n && isspace((unsigned char)a[i])) i++;
        size_t vs = i, ve = i;
        if (i < n && a[i] == '=') {
            i++;
            while (i < n && isspace((unsigned char)a[i])) i++;
            if (i < n && (a[i] == '"' || a[i] == '\'')) {
                char q = a[i++];
                vs = i;
                while (i < n && a[i] != q) i++;
                ve = i;
                if (i < n) i++;
            } else {
                vs = i;
                while (i < n && !isspace((unsigned char)a[i])) i++;
                ve = i;
            }
        }
        if (nl == wl && strncasecmp(a + ns, want, wl) == 0) {
            for (size_t k = vs; k < ve;) {
                size_t el = a[k] == '&' ? decode_entity(a + k, ve - k, out) : 0;
                if (el) k += el; else sb_c(out, a[k++]);
            }
            return !out->oom;
        }
        if (nl == 0 && i < n) i++;    /* stray character */
    }
    return false;
}

/* class attribute contains the word w */
static bool has_class(const char *a, size_t n, const char *w, sb_t *tmp)
{
    if (!attr_value(a, n, "class", tmp)) return false;
    size_t wl = strlen(w);
    for (const char *p = tmp->d; p && *p;) {
        while (*p == ' ' || *p == '\t') p++;
        const char *q = p;
        while (*q && *q != ' ' && *q != '\t') q++;
        if ((size_t)(q - p) == wl && memcmp(p, w, wl) == 0) return true;
        p = q;
    }
    return false;
}

/* ---- HTML -> text --------------------------------------------------- */

enum { ST_B = 1, ST_I = 2, ST_U = 4, ST_S = 8 };

static int style_of(const char *name)
{
    if (!strcmp(name, "b") || !strcmp(name, "strong")) return ST_B;
    if (!strcmp(name, "i") || !strcmp(name, "em")) return ST_I;
    if (!strcmp(name, "u") || !strcmp(name, "ins")) return ST_U;
    if (!strcmp(name, "s") || !strcmp(name, "strike") || !strcmp(name, "del")) return ST_S;
    return 0;
}
static const char *marker_of(int st)
{
    switch (st) {
    case ST_B: return "**";
    case ST_I: return "*";
    case ST_U: return "_";
    default:   return "~~";
    }
}
static const char *tagname_of(int st)
{
    switch (st) {
    case ST_B: return "b";
    case ST_I: return "i";
    case ST_U: return "u";
    default:   return "s";
    }
}

/* Raw source as a {...} token: } and \ escaped, a line break as &#10;
 * (outside a tag) or a space (inside one). */
static void put_braced(sb_t *o, char lead, const char *s, size_t n, bool is_tag)
{
    sb_c(o, '{');
    if (lead) sb_c(o, lead);
    for (size_t i = 0; i < n; i++) {
        char c = s[i];
        if (c == '}' || c == '\\') { sb_c(o, '\\'); sb_c(o, c); }
        else if (c == '\r') continue;
        else if (c == '\n') sb_s(o, is_tag ? " " : "&#10;");
        else sb_c(o, c);
    }
    sb_c(o, '}');
}

/* Decoded text, escaped for the editor. */
static void put_lit(sb_t *o, const char *s, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        char c = s[i];
        if (c == '\r') continue;
        if (c == '\n') { sb_s(o, "{&#10;}"); continue; }
        if (c == '\\' || c == '*' || c == '_' || c == '~' || c == '{') sb_c(o, '\\');
        sb_c(o, c);
    }
}

/* A text run of HTML, decoded and escaped. */
static void put_text(sb_t *o, const char *s, size_t n, sb_t *tmp)
{
    for (size_t i = 0; i < n;) {
        char c = s[i];
        if (c == '&') {
            tmp->n = 0;
            sb_add(tmp, "", 0);
            size_t el = decode_entity(s + i, n - i, tmp);
            if (!el) {
                /* an entity this does not know: kept as markup */
                size_t semi = i + 1;
                while (semi < n && semi - i < 32 && (isalnum((unsigned char)s[semi]) || s[semi] == '#')) semi++;
                if (semi < n && s[semi] == ';' && semi > i + 1) {
                    put_braced(o, 0, s + i, semi + 1 - i, false);
                    i = semi + 1;
                } else {
                    sb_c(o, '&');
                    i++;
                }
                continue;
            }
            /* the decoded character, escaped like any other */
            if (!tmp->oom) put_lit(o, tmp->d, tmp->n);
            i += el;
            continue;
        }
        size_t j = i;
        while (j < n && s[j] != '&') j++;
        put_lit(o, s + i, j - i);
        i = j;
    }
}

typedef struct {
    sb_t *o;
    sb_t  tmp, tmp2;
    int   count[16];      /* open elements per style bit */
} h2t_t;

static void style_toggle(h2t_t *h, int st, bool open)
{
    int b = st == ST_B ? 0 : st == ST_I ? 1 : st == ST_U ? 2 : 3;
    if (open) {
        if (h->count[b]++ == 0) sb_s(h->o, marker_of(st));
    } else if (h->count[b] > 0) {
        if (--h->count[b] == 0) sb_s(h->o, marker_of(st));
    }
}

/* The content of a paragraph s[i, end) onto one logical line: <br> is
 * "\" + newline. Returns the end of what was converted. */
static void para_content(h2t_t *h, const char *s, size_t i, size_t end)
{
    /* open inline elements: style bit, or 0 for one kept as markup */
    int stack[32];
    char names[32][16];
    int depth = 0;
    memset(h->count, 0, sizeof(h->count));
    while (i < end) {
        if (s[i] != '<') {
            size_t j = i;
            while (j < end && s[j] != '<') j++;
            put_text(h->o, s + i, j - i, &h->tmp);
            i = j;
            continue;
        }
        tag_t t;
        if (!parse_tag(s, end, i, &t)) {
            put_text(h->o, "<", 1, &h->tmp);
            i++;
            continue;
        }
        if (!t.name[0]) {                       /* comment */
            put_braced(h->o, 0, s + t.start, t.end - t.start, true);
            i = t.end;
            continue;
        }
        if (!t.close && strcmp(t.name, "br") == 0) {
            sb_s(h->o, "\\\n");
            i = t.end;
            continue;
        }
        if (!t.close && strcmp(t.name, "span") == 0) {
            const char *a = s + t.attr_off;
            size_t an = t.attr_end - t.attr_off;
            bool fn = has_class(a, an, "fn", &h->tmp);
            bool ph = !fn && has_class(a, an, "ph-mark", &h->tmp);
            if (fn || ph) {
                /* the mark and its content (one character) as a token */
                size_t j = t.end;
                int nest = 1;
                size_t close_end = end;
                while (j < end) {
                    tag_t u;
                    const char *lt = (const char *)memchr(s + j, '<', end - j);
                    if (!lt) break;
                    j = (size_t)(lt - s);
                    if (!parse_tag(s, end, j, &u)) { j++; continue; }
                    if (strcmp(u.name, "span") == 0 && !u.selfclose) nest += u.close ? -1 : 1;
                    j = u.end;
                    if (nest == 0) { close_end = u.end; break; }
                }
                attr_value(a, an, fn ? "data-note" : "data-sid", &h->tmp2);
                put_braced(h->o, fn ? '^' : '!', h->tmp2.d ? h->tmp2.d : "",
                           h->tmp2.d ? h->tmp2.n : 0, false);
                i = close_end;
                continue;
            }
        }
        int st = style_of(t.name);
        bool plain = st && t.attr_off == t.attr_end && !t.selfclose;
        if (!t.close) {
            if (plain) style_toggle(h, st, true);
            else put_braced(h->o, 0, s + t.start, t.end - t.start, true);
            if (!is_void(t.name) && !t.selfclose && depth < 32) {
                stack[depth] = plain ? st : 0;
                snprintf(names[depth], sizeof(names[0]), "%s", t.name);
                depth++;
            }
        } else {
            int k = depth - 1;
            while (k >= 0 && strcmp(names[k], t.name) != 0) k--;
            if (k >= 0 && stack[k]) {
                style_toggle(h, stack[k], false);
            } else {
                put_braced(h->o, 0, s + t.start, t.end - t.start, true);
            }
            if (k >= 0) {
                memmove(stack + k, stack + k + 1, (size_t)(depth - k - 1) * sizeof(int));
                memmove(names + k, names + k + 1, (size_t)(depth - k - 1) * sizeof(names[0]));
                depth--;
            }
        }
        i = t.end;
    }
    /* close what the paragraph left open (the file's markup does not
     * change: these only end the editor's styles) */
    for (int st = ST_B; st <= ST_S; st <<= 1) {
        int b = st == ST_B ? 0 : st == ST_I ? 1 : st == ST_U ? 2 : 3;
        if (h->count[b] > 0) { h->count[b] = 1; style_toggle(h, st, false); }
    }
}

/* s[i, end) is exactly "<br>" */
static bool only_br(const char *s, size_t i, size_t end)
{
    tag_t t;
    while (i < end && isspace((unsigned char)s[i])) i++;
    if (i >= end) return true;
    if (!parse_tag(s, end, i, &t) || t.close || strcmp(t.name, "br") != 0) return false;
    i = t.end;
    while (i < end && isspace((unsigned char)s[i])) i++;
    return i == end;
}

/* The end of the element whose start tag is t: past its matching close
 * tag (same name, nesting counted), or len when unclosed. */
static size_t element_end(const char *s, size_t len, const tag_t *t)
{
    if (is_void(t->name) || t->selfclose || !t->name[0]) return t->end;
    int nest = 1;
    size_t j = t->end;
    while (j < len) {
        const char *lt = (const char *)memchr(s + j, '<', len - j);
        if (!lt) break;
        j = (size_t)(lt - s);
        tag_t u;
        if (!parse_tag(s, len, j, &u)) { j++; continue; }
        if (strcmp(u.name, t->name) == 0 && !u.selfclose) nest += u.close ? -1 : 1;
        j = u.end;
        if (nest == 0) return j;
    }
    return len;
}

extern "C" char *neo_html_to_text(const char *s, size_t len, bool inline_frag, size_t *out_len)
{
    sb_t o = {};
    sb_add(&o, "", 0);
    h2t_t h = {};
    h.o = &o;
    if (len >= 3 && memcmp(s, "\xEF\xBB\xBF", 3) == 0) { s += 3; len -= 3; }

    if (inline_frag) {
        para_content(&h, s, 0, len);
    } else {
        bool first = true;
        size_t i = 0;
        while (i < len) {
            while (i < len && isspace((unsigned char)s[i])) i++;
            if (i >= len) break;
            tag_t t;
            bool is_tag = s[i] == '<' && parse_tag(s, len, i, &t);
            if (!first) sb_c(&o, '\n');
            first = false;
            if (is_tag && !t.close && strcmp(t.name, "p") == 0) {
                /* a paragraph ends at its </p>, or at the next <p> */
                size_t j = t.end, cend = len, pend = len;
                while (j < len) {
                    const char *lt = (const char *)memchr(s + j, '<', len - j);
                    if (!lt) break;
                    j = (size_t)(lt - s);
                    tag_t u;
                    if (!parse_tag(s, len, j, &u)) { j++; continue; }
                    if (strcmp(u.name, "p") == 0) {
                        cend = j;
                        pend = u.close ? u.end : j;
                        break;
                    }
                    j = u.end;
                }
                const char *a = s + t.attr_off;
                size_t an = t.attr_end - t.attr_off;
                /* the decoded text of a paragraph that is only text */
                bool text_only = memchr(s + t.end, '<', cend - t.end) == NULL;
                bool stars = false;
                if (text_only) {
                    sb_t txt = {};
                    sb_add(&txt, "", 0);
                    for (size_t k = t.end; k < cend;) {
                        size_t el = s[k] == '&' ? decode_entity(s + k, cend - k, &txt) : 0;
                        if (el) k += el; else sb_c(&txt, s[k++]);
                    }
                    stars = !txt.oom && strcmp(txt.d, "***") == 0;
                    free(txt.d);
                }
                if (stars && an == strlen("class=\"scene-break\"") &&
                    memcmp(a, "class=\"scene-break\"", an) == 0) {
                    sb_s(&o, "***");
                } else {
                    if (an) put_braced(&o, 0, a, an, true);
                    if (stars && an) sb_s(&o, "***");
                    else if (!only_br(s, t.end, cend)) para_content(&h, s, t.end, cend);
                }
                i = pend;
                continue;
            }
            /* anything else up to the next paragraph, kept whole */
            size_t j = i;
            while (j < len) {
                while (j < len && isspace((unsigned char)s[j])) j++;
                if (j >= len) break;
                tag_t u;
                if (s[j] == '<' && parse_tag(s, len, j, &u)) {
                    if (!u.close && strcmp(u.name, "p") == 0) break;
                    j = u.close ? u.end : element_end(s, len, &u);
                } else {
                    const char *lt = (const char *)memchr(s + j + 1, '<', len - j - 1);
                    j = lt ? (size_t)(lt - s) : len;
                }
            }
            size_t e = j;
            while (e > i && isspace((unsigned char)s[e - 1])) e--;
            sb_s(&o, RAW_LINE);
            /* as one line: } and \ are not escaped here (the line is
             * written back verbatim), newlines outside tags as &#10; */
            bool in_tag = false;
            for (size_t k = i; k < e; k++) {
                char c = s[k];
                if (c == '<') in_tag = true;
                else if (c == '>') in_tag = false;
                if (c == '\r') continue;
                if (c == '\n') sb_s(&o, in_tag ? " " : "&#10;");
                else sb_c(&o, c);
            }
            i = j;
        }
    }
    free(h.tmp.d);
    free(h.tmp2.d);
    return sb_done(&o, out_len);
}

/* ---- text tokens ---------------------------------------------------- */

/* The end of a {...} token starting at s[i] == '{' (past its '}'), or 0
 * when unterminated. */
static size_t brace_end(const char *s, size_t n, size_t i)
{
    for (size_t j = i + 1; j < n; j++) {
        if (s[j] == '\\' && j + 1 < n) { j++; continue; }
        if (s[j] == '}') return j + 1;
    }
    return 0;
}

extern "C" bool neo_next_tok(const char *s, size_t n, size_t *pos, neo_tok_t *t)
{
    size_t i = *pos;
    if (i >= n) return false;
    t->off = i;
    char c = s[i];
    if (c == '\\') {
        if (i + 1 >= n) { t->k = NEO_TOK_BREAK; t->len = 1; }
        else if (strchr("\\*_~{}", s[i + 1])) { t->k = NEO_TOK_ESC; t->len = 2; }
        else { t->k = NEO_TOK_TEXT; t->len = 1; }
    } else if (c == '*') {
        bool two = i + 1 < n && s[i + 1] == '*';
        t->k = two ? NEO_TOK_BOLD : NEO_TOK_ITALIC;
        t->len = two ? 2 : 1;
    } else if (c == '_') {
        t->k = NEO_TOK_UNDER; t->len = 1;
    } else if (c == '~' && i + 1 < n && s[i + 1] == '~') {
        t->k = NEO_TOK_STRIKE; t->len = 2;
    } else if (c == '{' && i + 1 < n && strchr("<&^!", s[i + 1]) && brace_end(s, n, i)) {
        t->k = s[i + 1] == '^' ? NEO_TOK_FN : s[i + 1] == '!' ? NEO_TOK_PH : NEO_TOK_RAW;
        t->len = brace_end(s, n, i) - i;
    } else {
        size_t j = i + 1;
        while (j < n && !strchr("\\*_~{", s[j])) j++;
        t->k = NEO_TOK_TEXT;
        t->len = j - i;
    }
    *pos = i + t->len;
    return true;
}

/* The content of a {...} token, unescaped. */
static void tok_inner(const char *s, const neo_tok_t *t, size_t skip, sb_t *out)
{
    out->n = 0;
    sb_add(out, "", 0);
    size_t e = t->off + t->len - 1;      /* the closing '}' */
    for (size_t j = t->off + 1 + skip; j < e; j++) {
        if (s[j] == '\\' && j + 1 < e) j++;
        sb_c(out, s[j]);
    }
}

extern "C" size_t neo_line_body(const char *s, size_t n)
{
    if (n < 2 || s[0] != '{' || !isalpha((unsigned char)s[1])) return 0;
    char q = 0;
    for (size_t j = 1; j < n; j++) {
        if (q) { if (s[j] == q) q = 0; continue; }
        if (s[j] == '"' || s[j] == '\'') q = s[j];
        else if (s[j] == '\\' && j + 1 < n) j++;
        else if (s[j] == '}') return j + 1;
    }
    return 0;
}

extern "C" bool neo_line_is_raw(const char *s, size_t n)
{
    size_t l = strlen(RAW_LINE);
    return n >= l && memcmp(s, RAW_LINE, l) == 0;
}

extern "C" bool neo_line_continues(const char *s, size_t n)
{
    if (neo_line_is_raw(s, n)) return false;
    size_t bs = 0;
    while (bs < n && s[n - 1 - bs] == '\\') bs++;
    return bs & 1;
}

extern "C" bool neo_line_is_break(const char *s, size_t n)
{
    size_t b = neo_line_body(s, n);
    return n - b == 3 && memcmp(s + b, "***", 3) == 0;
}

/* ---- text -> HTML --------------------------------------------------- */

typedef struct {
    sb_t   *o;
    uint8_t order[4];    /* wanted styles, in the order they were turned on */
    int     norder;
    uint8_t open[4];     /* elements written and not closed */
    int     nopen;
} em_t;

static void em_toggle(em_t *m, int st)
{
    for (int k = 0; k < m->norder; k++) {
        if (m->order[k] == st) {
            memmove(m->order + k, m->order + k + 1, (size_t)(m->norder - k - 1));
            m->norder--;
            return;
        }
    }
    if (m->norder < 4) m->order[m->norder++] = (uint8_t)st;
}

/* Write the tags that make the open elements what is wanted. */
static void em_sync(em_t *m)
{
    int k = 0;
    while (k < m->nopen && k < m->norder && m->open[k] == m->order[k]) k++;
    while (m->nopen > k) {
        sb_s(m->o, "</");
        sb_s(m->o, tagname_of(m->open[--m->nopen]));
        sb_c(m->o, '>');
    }
    while (m->nopen < m->norder) {
        int st = m->order[m->nopen];
        sb_c(m->o, '<');
        sb_s(m->o, tagname_of(st));
        sb_c(m->o, '>');
        m->open[m->nopen++] = (uint8_t)st;
    }
}

static void em_close_all(em_t *m)
{
    m->norder = 0;
    em_sync(m);
}

/* The content of one line s[from, to) onto m. */
static void line_content(em_t *m, const char *s, size_t from, size_t to, sb_t *tmp)
{
    size_t pos = from;
    neo_tok_t t;
    while (neo_next_tok(s, to, &pos, &t)) {
        switch (t.k) {
        case NEO_TOK_BOLD:   em_toggle(m, ST_B); break;
        case NEO_TOK_ITALIC: em_toggle(m, ST_I); break;
        case NEO_TOK_UNDER:  em_toggle(m, ST_U); break;
        case NEO_TOK_STRIKE: em_toggle(m, ST_S); break;
        case NEO_TOK_BREAK:  em_sync(m); sb_s(m->o, "<br>"); break;
        case NEO_TOK_TEXT:   em_sync(m); html_escape(m->o, s + t.off, t.len, false); break;
        case NEO_TOK_ESC:    em_sync(m); html_escape(m->o, s + t.off + 1, 1, false); break;
        case NEO_TOK_RAW:
            em_sync(m);
            tok_inner(s, &t, 0, tmp);
            sb_add(m->o, tmp->d, tmp->n);
            break;
        case NEO_TOK_FN:
            em_sync(m);
            tok_inner(s, &t, 1, tmp);
            sb_s(m->o, "<span class=\"fn\" contenteditable=\"false\" data-note=\"");
            html_escape(m->o, tmp->d, tmp->n, true);
            sb_s(m->o, "\">" FN_CHAR "</span>");
            break;
        case NEO_TOK_PH:
            em_sync(m);
            tok_inner(s, &t, 1, tmp);
            sb_s(m->o, "<span class=\"ph-mark\" data-sid=\"");
            html_escape(m->o, tmp->d, tmp->n, true);
            sb_s(m->o, "\" contenteditable=\"false\">" PH_CHAR "</span>");
            break;
        }
    }
}

/* Lines from t[s, e): paragraphs, each with its continuation lines.
 * first_style: the styles in force at s (a fragment). frag_inline: the
 * range is one paragraph's piece, written without <p>. */
static void lines_to_html(sb_t *o, const char *t, size_t s, size_t e,
                          const uint8_t *first_order, int first_n, bool frag_inline, sb_t *tmp)
{
    if (frag_inline && s == e) return;
    size_t i = s;
    bool first = true;
    for (;;) {
        const char *nl = (const char *)memchr(t + i, '\n', e - i);
        size_t le = nl ? (size_t)(nl - t) : e;
        bool at_line_start = i == 0 || t[i - 1] == '\n';
        if (!frag_inline && at_line_start && neo_line_is_raw(t + i, le - i)) {
            sb_add(o, t + i + strlen(RAW_LINE), le - i - strlen(RAW_LINE));
        } else {
            em_t m = { o, {0}, 0, {0}, 0 };
            if (first && first_order) {
                memcpy(m.order, first_order, (size_t)first_n);
                m.norder = first_n;
            }
            size_t body = i + (at_line_start ? neo_line_body(t + i, le - i) : 0);
            bool stars = le - body == 3 && memcmp(t + body, "***", 3) == 0;
            if (!frag_inline && stars && body == i) {
                sb_s(o, "<p class=\"scene-break\">***</p>");
            } else if (!frag_inline && stars) {
                sb_s(o, "<p ");
                /* the prefix without its braces, unescaped */
                for (size_t k = i + 1; k + 1 < body; k++) {
                    if (t[k] == '\\' && k + 2 < body) k++;
                    sb_c(o, t[k]);
                }
                sb_s(o, ">***</p>");
            } else {
                if (!frag_inline) {
                    sb_s(o, "<p");
                    if (body > i) {
                        sb_c(o, ' ');
                        for (size_t k = i + 1; k + 1 < body; k++) {
                            if (t[k] == '\\' && k + 2 < body) k++;
                            sb_c(o, t[k]);
                        }
                    }
                    sb_c(o, '>');
                }
                /* the paragraph: this line and the ones its breaks
                 * continue into */
                bool empty = true;
                size_t from = body;
                for (;;) {
                    if (le > from) empty = false;
                    line_content(&m, t, from, le, tmp);
                    if (!nl || !neo_line_continues(t + from, le - from)) break;
                    empty = false;
                    i = le + 1;
                    nl = (const char *)memchr(t + i, '\n', e - i);
                    le = nl ? (size_t)(nl - t) : e;
                    from = i;
                }
                em_close_all(&m);
                if (!frag_inline) {
                    if (empty) sb_s(o, "<br>");
                    sb_s(o, "</p>");
                }
            }
        }
        first = false;
        if (!nl) break;
        i = le + 1;
    }
}

extern "C" char *neo_text_to_html(const char *t, size_t len, size_t *out_len)
{
    sb_t o = {}, tmp = {};
    sb_add(&o, "", 0);
    lines_to_html(&o, t, 0, len, NULL, 0, false, &tmp);
    free(tmp.d);
    return sb_done(&o, out_len);
}

/* The start of the paragraph that holds offset off (a line that does
 * not continue the one before it). */
static size_t para_start(const char *t, size_t off)
{
    size_t ls = off;
    while (ls > 0 && t[ls - 1] != '\n') ls--;
    while (ls > 0) {
        size_t ps = ls - 1;
        while (ps > 0 && t[ps - 1] != '\n') ps--;
        if (!neo_line_continues(t + ps, ls - 1 - ps)) break;
        ls = ps;
    }
    return ls;
}

/* The styles in force at off, in the order they were turned on, from
 * its paragraph's start. Moves *off outward to a token boundary
 * (backward when back, else forward). */
static int styles_at(const char *t, size_t len, size_t *off, bool back, uint8_t order[4])
{
    size_t ps = para_start(t, *off);
    em_t m = { NULL, {0}, 0, {0}, 0 };
    size_t pos = ps;
    bool firstline = true;
    while (pos < len) {
        const char *nl = (const char *)memchr(t + pos, '\n', len - pos);
        size_t le = nl ? (size_t)(nl - t) : len;
        if (neo_line_is_raw(t + pos, le - pos)) {
            /* inside a raw line: no tokens; to its edge */
            if (*off > pos && *off < le) *off = back ? pos : le;
            break;
        }
        size_t p = pos + (firstline ? neo_line_body(t + pos, le - pos) : 0);
        if (*off < p && *off > pos) { *off = back ? pos : p; }
        neo_tok_t tk;
        bool done = false;
        while (p < le && neo_next_tok(t, le, &p, &tk)) {
            if (tk.off >= *off) { done = true; break; }
            if (tk.off + tk.len > *off && tk.k != NEO_TOK_TEXT) {
                if (!back) *off = tk.off + tk.len;
                else { *off = tk.off; done = true; break; }
            }
            if (tk.k == NEO_TOK_BOLD) em_toggle(&m, ST_B);
            else if (tk.k == NEO_TOK_ITALIC) em_toggle(&m, ST_I);
            else if (tk.k == NEO_TOK_UNDER) em_toggle(&m, ST_U);
            else if (tk.k == NEO_TOK_STRIKE) em_toggle(&m, ST_S);
        }
        if (done || *off <= le || !nl) break;
        if (!neo_line_continues(t + pos, le - pos)) break;
        pos = le + 1;
        firstline = false;
    }
    memcpy(order, m.order, 4);
    return m.norder;
}

extern "C" char *neo_text_fragment_html(const char *t, size_t len, size_t *s, size_t *e,
                                        size_t *out_len)
{
    if (*s > len) *s = len;
    if (*e > len) *e = len;
    if (*e < *s) *e = *s;
    uint8_t order[4], tail[4];
    int n = styles_at(t, len, s, true, order);
    (void)styles_at(t, len, e, false, tail);
    sb_t o = {}, tmp = {};
    sb_add(&o, "", 0);
    bool one_para = true;
    for (size_t k = *s; k < *e; k++) {
        if (t[k] == '\n') {
            size_t ls = k;
            while (ls > *s && t[ls - 1] != '\n') ls--;
            if (!neo_line_continues(t + ls, k - ls)) { one_para = false; break; }
        }
    }
    if (one_para) {
        lines_to_html(&o, t, *s, *e, order, n, true, &tmp);
    } else {
        /* the first piece keeps its paragraph's attributes */
        size_t ls = *s;
        while (ls > 0 && t[ls - 1] != '\n') ls--;
        const char *lnl = (const char *)memchr(t + ls, '\n', len - ls);
        size_t body = ls + neo_line_body(t + ls, (lnl ? (size_t)(lnl - t) : len) - ls);
        if (*s > ls && body > ls && *s >= body) {
            sb_s(&o, "<p ");
            for (size_t k = ls + 1; k + 1 < body; k++) {
                if (t[k] == '\\' && k + 2 < body) k++;
                sb_c(&o, t[k]);
            }
            sb_c(&o, '>');
            const char *nl = (const char *)memchr(t + *s, '\n', *e - *s);
            size_t le = nl ? (size_t)(nl - t) : *e;
            em_t m = { &o, {0}, 0, {0}, 0 };
            memcpy(m.order, order, 4);
            m.norder = n;
            line_content(&m, t, *s, le, &tmp);
            em_close_all(&m);
            sb_s(&o, "</p>");
            lines_to_html(&o, t, nl ? le + 1 : *e, *e, NULL, 0, false, &tmp);
        } else if (*s > ls) {
            sb_s(&o, "<p>");
            const char *nl = (const char *)memchr(t + *s, '\n', *e - *s);
            size_t le = nl ? (size_t)(nl - t) : *e;
            em_t m = { &o, {0}, 0, {0}, 0 };
            memcpy(m.order, order, 4);
            m.norder = n;
            line_content(&m, t, *s, le, &tmp);
            em_close_all(&m);
            sb_s(&o, "</p>");
            lines_to_html(&o, t, nl ? le + 1 : *e, *e, NULL, 0, false, &tmp);
        } else {
            lines_to_html(&o, t, *s, *e, NULL, 0, false, &tmp);
        }
    }
    free(tmp.d);
    return sb_done(&o, out_len);
}

extern "C" void neo_text_cut_glue(const char *t, size_t len, size_t s, size_t e, char out[12])
{
    uint8_t a[4], b[4];
    int na = styles_at(t, len, &s, true, a);
    int nb = styles_at(t, len, &e, false, b);
    out[0] = '\0';
    size_t o = 0;
    /* toggle each style whose state differs at s and at e */
    for (int st = ST_B; st <= ST_S; st <<= 1) {
        bool in_a = memchr(a, st, (size_t)na) != NULL;
        bool in_b = memchr(b, st, (size_t)nb) != NULL;
        if (in_a != in_b) {
            const char *mk = marker_of(st);
            size_t l = strlen(mk);
            if (o + l < 12) { memcpy(out + o, mk, l); o += l; }
        }
    }
    out[o] = '\0';
}

/* ---- plain text ----------------------------------------------------- */

typedef struct { size_t *v; size_t n, cap; bool oom; } map_t;

/* count entries: off, off + 1, ... when seq, else off every time */
static void map_add(map_t *m, size_t off, size_t count, bool seq = false)
{
    if (!m || m->oom) return;
    if (m->n + count + 1 > m->cap) {
        size_t cap = m->cap ? m->cap : 256;
        while (cap < m->n + count + 1) cap *= 2;
        size_t *v = (size_t *)realloc(m->v, cap * sizeof(size_t));
        if (!v) { m->oom = true; return; }
        m->v = v;
        m->cap = cap;
    }
    for (size_t k = 0; k < count; k++) m->v[m->n++] = seq ? off + k : off;
}

static void plain_add(sb_t *o, map_t *m, const char *s, size_t n, size_t off, bool seq = false)
{
    sb_add(o, s, n);
    map_add(m, off, n, seq);
}

extern "C" char *neo_text_to_plain(const char *t, size_t len, const char *sep,
                                   size_t **map, size_t *out_len)
{
    sb_t o = {}, tmp = {};
    sb_add(&o, "", 0);
    map_t m = {};
    map_t *mp = map ? &m : NULL;
    size_t i = 0;
    bool cont = false, first = true;
    while (i <= len) {
        const char *nl = i < len ? (const char *)memchr(t + i, '\n', len - i) : NULL;
        size_t le = nl ? (size_t)(nl - t) : len;
        if (!cont && !first && sep) plain_add(&o, mp, sep, strlen(sep), i);
        first = false;
        if (neo_line_is_raw(t + i, le - i)) {
            /* the text of the markup, roughly: tags dropped */
            size_t k = i + strlen(RAW_LINE);
            bool in_tag = false;
            while (k < le) {
                if (t[k] == '<') in_tag = true;
                else if (t[k] == '>') { in_tag = false; k++; continue; }
                if (in_tag) { k++; continue; }
                tmp.n = 0;
                sb_add(&tmp, "", 0);
                size_t el = t[k] == '&' ? decode_entity(t + k, le - k, &tmp) : 0;
                if (el) { plain_add(&o, mp, tmp.d, tmp.n, k); k += el; }
                else { plain_add(&o, mp, t + k, 1, k); k++; }
            }
            cont = false;
        } else {
            size_t body = cont ? i : i + neo_line_body(t + i, le - i);
            if (!cont && le - body == 3 && memcmp(t + body, "***", 3) == 0) {
                plain_add(&o, mp, "***", 3, body, true);
            } else {
                size_t p = body;
                neo_tok_t tk;
                while (neo_next_tok(t, le, &p, &tk)) {
                    if (tk.k == NEO_TOK_TEXT) plain_add(&o, mp, t + tk.off, tk.len, tk.off, true);
                    else if (tk.k == NEO_TOK_ESC) plain_add(&o, mp, t + tk.off + 1, 1, tk.off);
                    else if (tk.k == NEO_TOK_FN) plain_add(&o, mp, FN_CHAR, 3, tk.off);
                    else if (tk.k == NEO_TOK_PH) plain_add(&o, mp, PH_CHAR, 3, tk.off);
                    else if (tk.k == NEO_TOK_RAW && t[tk.off + 1] == '&') {
                        tok_inner(t, &tk, 0, &tmp);
                        sb_t dec = {};
                        size_t el = decode_entity(tmp.d, tmp.n, &dec);
                        if (el && !dec.oom) plain_add(&o, mp, dec.d, dec.n, tk.off);
                        free(dec.d);
                    }
                }
            }
            cont = neo_line_continues(t + i, le - i);
        }
        if (!nl) break;
        i = le + 1;
    }
    map_add(mp, len, 1);
    free(tmp.d);
    if (mp && m.oom) { free(m.v); free(o.d); return NULL; }
    char *r = sb_done(&o, out_len);
    if (!r) { free(m.v); return NULL; }
    if (map) *map = m.v;
    return r;
}
