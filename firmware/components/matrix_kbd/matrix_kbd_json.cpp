/*
 * The user's keymap for the built-in keyboard: keyboard.json (Micro
 * Journal) or keymap.json (Zerowriter); see matrix_kbd_json.h for the
 * formats.
 *
 * The text is read in two steps: a small JSON reader (objects, arrays,
 * strings, integers, null; ESP-IDF v6 no longer bundles cJSON) turns
 * every layer's array into tokens (a character, a key, a modifier, a
 * layer key, nothing), then the tokens become matrix_kbd actions. A
 * "-shift" layer's key that differs from the unshifted layer's key at
 * the same place is sent without Shift (upstream's main-shift layer
 * makes Shift + Left Home, which Shift + Home would turn into a
 * selection); one that is the same keeps Shift (Shift + Left selects).
 */

#include "matrix_kbd_json.h"
#include "matrix_kbd.h"
#include "kb_layout.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define JSON_MAX_BYTES  (64 * 1024)

/* Layers: index 0 is "main"; the others are selected by their key. */
static const char *const LAYER_NAMES[] = { "main", "lower", "raise", "alt", "fn" };
#define NLAYERS ((int)(sizeof(LAYER_NAMES) / sizeof(LAYER_NAMES[0])))

/* ---- Tokens ---- */

enum tok_kind_t : uint8_t {
    T_MISSING = 0,  /* no entry: falls back */
    T_NONE,         /* does nothing */
    T_CHAR,         /* types val (a code point) */
    T_KEY,          /* HID usage val */
    T_MOD,          /* held modifier bits val */
    T_OSM,          /* one-shot modifier bits val */
    T_LAYER,        /* layer val while held */
};

struct tok_t {
    tok_kind_t kind;
    uint32_t   val;
};

struct name_t {
    const char *name;
    tok_kind_t  kind;
    uint32_t    val;
};

static const name_t KEY_NAMES[] = {
    { "ESC", T_KEY, 0x29 },         { "ESCAPE", T_KEY, 0x29 },
    { "MENU", T_KEY, 0x3A },        /* F1 opens the menu */
    { "BACKSPACE", T_KEY, 0x2A },
    { "DEL", T_KEY, 0x4C },         { "DELETE", T_KEY, 0x4C },
    { "ENTER", T_KEY, 0x28 },       { "RETURN", T_KEY, 0x28 },
    { "TAB", T_KEY, 0x2B },         { "SPACE", T_KEY, 0x2C },
    { "INSERT", T_KEY, 0x49 },      { "CAPS_LOCK", T_KEY, 0x39 },
    { "RIGHT", T_KEY, 0x4F },       { "RIGHT_ARROW", T_KEY, 0x4F },
    { "LEFT", T_KEY, 0x50 },        { "LEFT_ARROW", T_KEY, 0x50 },
    { "DOWN", T_KEY, 0x51 },        { "DOWN_ARROW", T_KEY, 0x51 },
    { "UP", T_KEY, 0x52 },          { "UP_ARROW", T_KEY, 0x52 },
    { "HOME", T_KEY, 0x4A },        { "END", T_KEY, 0x4D },
    { "PGUP", T_KEY, 0x4B },        { "PAGE_UP", T_KEY, 0x4B },
    { "PGDN", T_KEY, 0x4E },        { "PAGE_DOWN", T_KEY, 0x4E },
    { "F1", T_KEY, 0x3A },  { "F2", T_KEY, 0x3B },  { "F3", T_KEY, 0x3C },
    { "F4", T_KEY, 0x3D },  { "F5", T_KEY, 0x3E },  { "F6", T_KEY, 0x3F },
    { "F7", T_KEY, 0x40 },  { "F8", T_KEY, 0x41 },  { "F9", T_KEY, 0x42 },
    { "F10", T_KEY, 0x43 }, { "F11", T_KEY, 0x44 }, { "F12", T_KEY, 0x45 },
    { "SHIFT", T_MOD, KB_MOD_LSHIFT },      { "LEFT_SHIFT", T_MOD, KB_MOD_LSHIFT },
    { "RIGHT_SHIFT", T_MOD, KB_MOD_RSHIFT },
    { "CTRL", T_MOD, KB_MOD_LCTRL },        { "LEFT_CTRL", T_MOD, KB_MOD_LCTRL },
    { "RIGHT_CTRL", T_MOD, KB_MOD_RCTRL },
    { "LEFT_ALT", T_MOD, KB_MOD_LALT },     { "RIGHT_ALT", T_MOD, KB_MOD_RALT },
    { "GUI", T_MOD, KB_MOD_LGUI },          { "LEFT_GUI", T_MOD, KB_MOD_LGUI },
    { "RIGHT_GUI", T_MOD, KB_MOD_RGUI },
    { "ONESHOT_CTRL", T_OSM, KB_MOD_LCTRL },
    { "ONESHOT_ALT", T_OSM, KB_MOD_LALT },
    { "ONESHOT_SHIFT", T_OSM, KB_MOD_LSHIFT },
    { "LOWER", T_LAYER, 1 }, { "RAISE", T_LAYER, 2 },
    { "ALT", T_LAYER, 3 },   { "FN", T_LAYER, 4 },
};

/* Windows-1252 0x80..0x9F (0: undefined). */
static const uint16_t CP1252[32] = {
    0x20AC, 0, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
    0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0, 0x017D, 0,
    0, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
    0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0, 0x017E, 0x0178,
};

static tok_t number_token(long v)
{
    switch (v) {
    case 0:   return { T_NONE, 0 };
    case 8:   return { T_KEY, 0x2A };
    case 9:   return { T_KEY, 0x2B };
    case 10:
    case 13:  return { T_KEY, 0x28 };
    case 27:  return { T_KEY, 0x29 };
    case 127: return { T_KEY, 0x4C };
    default:  break;
    }
    if (v >= 1000 && v <= 1009) return { T_NONE, 0 };   /* upstream file keys */
    if (v >= 32 && v < 127) return { T_CHAR, (uint32_t)v };
    if (v >= 0x80 && v < 0xA0) {
        uint16_t cp = CP1252[v - 0x80];
        return cp ? tok_t{ T_CHAR, cp } : tok_t{ T_NONE, 0 };
    }
    if (v >= 0xA0 && v <= 0x10FFFF && !(v >= 0xD800 && v <= 0xDFFF))
        return { T_CHAR, (uint32_t)v };
    return { T_NONE, 0 };
}

/* ---- JSON reader ---- */

struct reader_t {
    const char *p, *end;
    int line;
    char *err;
    size_t errlen;
    bool failed;
};

static void fail(reader_t *r, const char *fmt, ...)
{
    if (r->failed) return;
    r->failed = true;
    char msg[96];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);
    snprintf(r->err, r->errlen, "line %d: %s", r->line, msg);
}

static void skip_ws(reader_t *r)
{
    while (r->p < r->end) {
        char c = *r->p;
        if (c == '\n') r->line++;
        else if (c != ' ' && c != '\t' && c != '\r') break;
        r->p++;
    }
}

static bool expect(reader_t *r, char c)
{
    skip_ws(r);
    if (r->p < r->end && *r->p == c) { r->p++; return true; }
    fail(r, "'%c' expected", c);
    return false;
}

static void put_utf8(char *out, size_t cap, size_t *n, uint32_t cp)
{
    char b[4];
    size_t k;
    if (cp < 0x80) { b[0] = (char)cp; k = 1; }
    else if (cp < 0x800) {
        b[0] = (char)(0xC0 | (cp >> 6)); b[1] = (char)(0x80 | (cp & 0x3F)); k = 2;
    } else if (cp < 0x10000) {
        b[0] = (char)(0xE0 | (cp >> 12)); b[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        b[2] = (char)(0x80 | (cp & 0x3F)); k = 3;
    } else {
        b[0] = (char)(0xF0 | (cp >> 18)); b[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
        b[2] = (char)(0x80 | ((cp >> 6) & 0x3F)); b[3] = (char)(0x80 | (cp & 0x3F));
        k = 4;
    }
    for (size_t i = 0; i < k; i++) {
        if (*n + 1 < cap) out[(*n)++] = b[i];
    }
}

static int hex4(reader_t *r)
{
    if (r->end - r->p < 4) return -1;
    int v = 0;
    for (int i = 0; i < 4; i++) {
        char c = r->p[i];
        v <<= 4;
        if (c >= '0' && c <= '9') v |= c - '0';
        else if (c >= 'a' && c <= 'f') v |= c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') v |= c - 'A' + 10;
        else return -1;
    }
    r->p += 4;
    return v;
}

/* A string, as UTF-8 (cut at cap - 1 bytes). */
static bool read_string(reader_t *r, char *out, size_t cap)
{
    size_t n = 0;
    skip_ws(r);
    if (r->p >= r->end || *r->p != '"') { fail(r, "string expected"); return false; }
    r->p++;
    while (r->p < r->end && *r->p != '"') {
        unsigned char c = (unsigned char)*r->p++;
        if (c == '\n') { fail(r, "line break inside a string"); return false; }
        if (c != '\\') {
            if (n + 1 < cap) out[n++] = (char)c;
            continue;
        }
        if (r->p >= r->end) break;
        char e = *r->p++;
        uint32_t cp;
        switch (e) {
        case '"':  cp = '"'; break;
        case '\\': cp = '\\'; break;
        case '/':  cp = '/'; break;
        case 'b':  cp = 8; break;
        case 'f':  cp = 12; break;
        case 'n':  cp = 10; break;
        case 'r':  cp = 13; break;
        case 't':  cp = 9; break;
        case 'u': {
            int h = hex4(r);
            if (h < 0) { fail(r, "bad \\u escape"); return false; }
            cp = (uint32_t)h;
            if (cp >= 0xD800 && cp <= 0xDBFF && r->end - r->p >= 6 &&
                r->p[0] == '\\' && r->p[1] == 'u') {
                r->p += 2;
                int lo = hex4(r);
                if (lo < 0xDC00 || lo > 0xDFFF) { fail(r, "bad \\u escape"); return false; }
                cp = 0x10000 + ((cp - 0xD800) << 10) + (uint32_t)(lo - 0xDC00);
            }
            break;
        }
        default:
            fail(r, "unknown escape \\%c", e);
            return false;
        }
        put_utf8(out, cap, &n, cp);
    }
    if (r->p >= r->end) { fail(r, "unterminated string"); return false; }
    r->p++;
    out[n] = '\0';
    return true;
}

/* Decode one UTF-8 code point; returns its length, 0 if invalid. */
static int utf8_decode(const char *s, uint32_t *cp)
{
    const unsigned char *u = (const unsigned char *)s;
    if (u[0] < 0x80) { *cp = u[0]; return u[0] ? 1 : 0; }
    int len = (u[0] >= 0xF0) ? 4 : (u[0] >= 0xE0) ? 3 : (u[0] >= 0xC0) ? 2 : 0;
    if (!len) return 0;
    uint32_t v = u[0] & (0x7F >> len);
    for (int i = 1; i < len; i++) {
        if ((u[i] & 0xC0) != 0x80) return 0;
        v = (v << 6) | (u[i] & 0x3F);
    }
    *cp = v;
    return len;
}

/* One array entry. */
static bool read_entry(reader_t *r, tok_t *t, const char *layer, int key)
{
    skip_ws(r);
    if (r->p >= r->end) { fail(r, "unexpected end"); return false; }
    char c = *r->p;
    if (c == '"') {
        char s[48];
        if (!read_string(r, s, sizeof(s))) return false;
        if (!s[0]) { *t = { T_NONE, 0 }; return true; }
        uint32_t cp;
        int len = utf8_decode(s, &cp);
        if (len && !s[len]) {
            /* One character. */
            if (cp == '\n' || cp == '\r') *t = { T_KEY, 0x28 };
            else if (cp == '\t') *t = { T_KEY, 0x2B };
            else if (cp == 8) *t = { T_KEY, 0x2A };
            else if (cp == 27) *t = { T_KEY, 0x29 };
            else if (cp == 127) *t = { T_KEY, 0x4C };
            else if (cp < 0x20) *t = { T_NONE, 0 };
            else *t = { T_CHAR, cp };
            return true;
        }
        for (const name_t &n : KEY_NAMES) {
            if (strcasecmp(n.name, s) == 0) { *t = { n.kind, n.val }; return true; }
        }
        if (strncasecmp(s, "FILE", 4) == 0 && s[4] >= '0' && s[4] <= '9' && !s[5]) {
            *t = { T_NONE, 0 };
            return true;
        }
        fail(r, "unknown key \"%.20s\" (%s, key %d)", s, layer, key);
        return false;
    }
    if (c == '-' || (c >= '0' && c <= '9')) {
        char *e;
        long v = strtol(r->p, &e, 10);
        if (e == r->p || (e < r->end && (*e == '.' || *e == 'e' || *e == 'E'))) {
            fail(r, "bad number (%s, key %d)", layer, key);
            return false;
        }
        r->p = e;
        *t = number_token(v);
        return true;
    }
    if (r->end - r->p >= 4 && strncmp(r->p, "null", 4) == 0) {
        r->p += 4;
        *t = { T_NONE, 0 };
        return true;
    }
    fail(r, "a string or a number expected (%s, key %d)", layer, key);
    return false;
}

/* ---- Characters -> keys ---- */

/* The US key of an ASCII character: HID usage, and whether it takes
 * Shift. False when there is none. */
static bool us_key(uint32_t c, uint8_t *hid, bool *shift)
{
    static const char NORMAL[] = "-=[]\\#;'`,./";      /* 0x2D .. 0x38 */
    static const char SHIFTED[] = "_+{}|#:\"~<>?";
    static const char DIGITS_SHIFTED[] = "!@#$%^&*()";
    *shift = false;
    if (c >= 'a' && c <= 'z') { *hid = (uint8_t)(0x04 + c - 'a'); return true; }
    if (c >= 'A' && c <= 'Z') { *hid = (uint8_t)(0x04 + c - 'A'); *shift = true; return true; }
    if (c >= '1' && c <= '9') { *hid = (uint8_t)(0x1E + c - '1'); return true; }
    if (c == '0') { *hid = 0x27; return true; }
    if (c == ' ') { *hid = 0x2C; return true; }
    if (c == 0 || c >= 0x80) return false;
    const char *p = strchr(DIGITS_SHIFTED, (int)c);
    if (p) { *hid = (uint8_t)(0x1E + (p - DIGITS_SHIFTED)); *shift = true; return true; }
    for (int i = 0; NORMAL[i]; i++) {
        if (i == 5) continue;   /* 0x32, the non-US hash key */
        if ((uint32_t)(unsigned char)NORMAL[i] == c) { *hid = (uint8_t)(0x2D + i); return true; }
        if ((uint32_t)(unsigned char)SHIFTED[i] == c) {
            *hid = (uint8_t)(0x2D + i); *shift = true; return true;
        }
    }
    return false;
}

struct build_t {
    uint32_t chars[KB_LAYOUT_CUSTOM_KEY_COUNT];
    int nchars;
};

/* A token as an action. in_shift: it is in a "-shift" layer; plain:
 * the unshifted layer's token at the same place. */
static bool to_action(const tok_t &t, bool in_shift, const tok_t &plain,
                      build_t *b, uint16_t *out, char *err, size_t errlen)
{
    switch (t.kind) {
    case T_MISSING: *out = MKBD_TRANS; return true;
    case T_NONE:    *out = MKBD_NONE; return true;
    case T_MOD:     *out = MKBD_MOD(t.val); return true;
    case T_OSM:     *out = MKBD_OSM(t.val); return true;
    case T_LAYER:   *out = MKBD_LAYER(t.val); return true;
    case T_KEY:
        if (!in_shift || (plain.kind == T_KEY && plain.val == t.val))
            *out = MKBD_KC(t.val);
        else
            *out = MKBD_KC_NOSHIFT(t.val);
        return true;
    case T_CHAR: {
        uint8_t hid;
        bool shift;
        if (us_key(t.val, &hid, &shift)) {
            if (t.val == ' ') *out = MKBD_KC(hid);
            else if (shift) *out = MKBD_KC_SHIFT(hid);
            else *out = in_shift ? MKBD_KC_NOSHIFT(hid) : MKBD_KC(hid);
            return true;
        }
        int i = 0;
        while (i < b->nchars && b->chars[i] != t.val) i++;
        if (i == b->nchars) {
            if (b->nchars == KB_LAYOUT_CUSTOM_KEY_COUNT) {
                snprintf(err, errlen, "more than %d different special characters",
                         KB_LAYOUT_CUSTOM_KEY_COUNT);
                return false;
            }
            b->chars[b->nchars++] = t.val;
        }
        *out = MKBD_KC_NOSHIFT(KB_LAYOUT_CUSTOM_KEY_FIRST + i);
        return true;
    }
    }
    *out = MKBD_NONE;
    return true;
}

/* ---- Loading ---- */

struct keymap_buf_t {
    matrix_kbd_keymap_t km;
    uint16_t *tables;   /* NLAYERS * n plain, then NLAYERS * n shift */
};

static keymap_buf_t *s_loaded;

static void free_buf(keymap_buf_t *k)
{
    if (!k) return;
    free(k->tables);
    free(k);
}

/* Replace the keymap in use; the scan task may be resolving a key with
 * the old one, so it is freed only after a few scan periods. */
static void install(keymap_buf_t *k, const uint32_t *chars, int nchars)
{
    matrix_kbd_set_keymap(NULL);
    vTaskDelay(pdMS_TO_TICKS(30));
    free_buf(s_loaded);
    s_loaded = k;
    kb_layout_set_custom_chars(chars, nchars);
    matrix_kbd_set_keymap(k ? &k->km : NULL);
}

/* ---- The Zerowriter keymap.json ---- */

/* The file's layers, in the order of their tables in zw_apply(). */
static const char *const ZW_LAYERS[8] = {
    "keymapNormal", "keymapShift", "keymapAlt", "keymapShiftAlt",
    "keymapMeta", "keymapShiftMeta", "keymapCtrl", "keymapShiftCtrl",
};

/* A board key as the base of the keymap: the Alt and Ctrl keys also
 * select the Alt / Ctrl layers (1 / 3), the board's layer key (Meta)
 * the Meta layer (2). */
static uint16_t zw_board_key(uint16_t a)
{
    uint16_t kind = a & 0xFF00;
    uint8_t arg = (uint8_t)(a & 0xFF);
    if (kind == 0x0300 && (arg & (KB_MOD_LALT | KB_MOD_RALT))) return MKBD_LAYER_MOD(1, arg);
    if (kind == 0x0300 && (arg & (KB_MOD_LCTRL | KB_MOD_RCTRL))) return MKBD_LAYER_MOD(3, arg);
    if (kind == 0x0500 && arg == 1) return MKBD_LAYER(2);
    return a;
}

static int zw_apply(const char *text, size_t len, char *err, size_t errlen)
{
    const int n = matrix_kbd_key_count();
    const int NZ = 4;   /* Normal, Alt, Meta, Ctrl */
    if (n <= 0) { snprintf(err, errlen, "no keyboard"); return -1; }

    tok_t *toks = (tok_t *)calloc((size_t)(8 * n), sizeof(tok_t));
    build_t *b = (build_t *)calloc(1, sizeof(build_t));
    keymap_buf_t *k = (keymap_buf_t *)calloc(1, sizeof(keymap_buf_t));
    if (k) k->tables = (uint16_t *)calloc((size_t)(2 * NZ * n), sizeof(uint16_t));
    if (!toks || !b || !k || !k->tables) {
        free(toks); free(b); free_buf(k);
        snprintf(err, errlen, "out of memory");
        return -1;
    }
    bool seen[8] = {};

    reader_t r = { text, text + len, 1, err, errlen, false };
    if (len >= 3 && memcmp(text, "\xEF\xBB\xBF", 3) == 0) r.p += 3;
    if (expect(&r, '{')) {
        bool first = true;
        while (!r.failed) {
            skip_ws(&r);
            if (r.p < r.end && *r.p == '}') { r.p++; break; }
            if (!first && !expect(&r, ',')) break;
            first = false;
            char name[32];
            if (!read_string(&r, name, sizeof(name)) || !expect(&r, ':')) break;
            int layer = -1;
            for (int l = 0; l < 8 && layer < 0; l++) {
                if (strcmp(name, ZW_LAYERS[l]) == 0) layer = l;
            }
            if (layer < 0) { fail(&r, "unknown layer \"%.20s\"", name); break; }
            if (seen[layer]) { fail(&r, "layer \"%s\" twice", name); break; }
            seen[layer] = true;
            if (!expect(&r, '[')) break;
            tok_t *row = &toks[layer * n];
            int i = 0;
            skip_ws(&r);
            if (r.p < r.end && *r.p == ']') { r.p++; continue; }
            while (!r.failed) {
                tok_t t;
                if (!read_entry(&r, &t, name, i)) break;
                if (i >= n) { fail(&r, "layer \"%s\" has more than %d keys", name, n); break; }
                /* An empty entry: the key does what it does without
                 * the file (as in the Zerowriter firmware). */
                row[i++] = t.kind == T_NONE ? tok_t{ T_MISSING, 0 } : t;
                skip_ws(&r);
                if (r.p < r.end && *r.p == ',') { r.p++; continue; }
                expect(&r, ']');
                break;
            }
        }
        skip_ws(&r);
        if (!r.failed && r.p < r.end) fail(&r, "text after the end");
    }
    if (!r.failed && !seen[0]) {
        r.failed = true;
        snprintf(err, errlen, "no \"keymapNormal\" layer");
    }

    bool ok = !r.failed;
    uint16_t *plain = k->tables, *shifted = k->tables + NZ * n;
    for (int l = 0; ok && l < NZ; l++) {
        const tok_t *tp = &toks[(2 * l) * n];       /* keymapNormal, Alt, ... */
        const tok_t *ts = &toks[(2 * l + 1) * n];   /* keymapShift, ShiftAlt, ... */
        for (int key = 0; ok && key < n; key++) {
            uint16_t *pa = &plain[l * n + key];
            if (tp[key].kind != T_MISSING) {
                ok = to_action(tp[key], false, tp[key], b, pa, err, errlen);
            } else if (l == 0) {
                *pa = zw_board_key(matrix_kbd_board_action(0, key));
                if (*pa == MKBD_TRANS) *pa = MKBD_NONE;
            } else if (l == 2) {
                *pa = matrix_kbd_board_action(1, key);   /* the board's Meta layer */
            } else {
                *pa = MKBD_TRANS;   /* layer 0 with the modifier: a shortcut */
            }
            if (ok) ok = to_action(ts[key], true, tp[key], b, &shifted[l * n + key],
                                   err, errlen);
        }
    }
    free(toks);
    if (!ok) {
        free(b);
        free_buf(k);
        return -1;
    }
    k->km.layers = plain;
    k->km.shift_layers = shifted;
    k->km.nlayers = (uint8_t)NZ;
    install(k, b->chars, b->nchars);
    free(b);
    return 0;
}

/* ---- The Micro Journal keyboard.json ---- */

static int mj_apply(const char *text, size_t len, char *err, size_t errlen)
{
    const int n = matrix_kbd_key_count();
    if (n <= 0) { snprintf(err, errlen, "no keyboard"); return -1; }

    tok_t *toks = (tok_t *)calloc((size_t)(2 * NLAYERS * n), sizeof(tok_t));
    build_t *b = (build_t *)calloc(1, sizeof(build_t));
    keymap_buf_t *k = (keymap_buf_t *)calloc(1, sizeof(keymap_buf_t));
    if (k) k->tables = (uint16_t *)calloc((size_t)(2 * NLAYERS * n), sizeof(uint16_t));
    if (!toks || !b || !k || !k->tables) {
        free(toks); free(b); free_buf(k);
        snprintf(err, errlen, "out of memory");
        return -1;
    }
    /* toks[(shift * NLAYERS + layer) * n + key] */
    bool seen[2 * NLAYERS] = {};

    reader_t r = { text, text + len, 1, err, errlen, false };
    /* A UTF-8 byte order mark, as some editors write. */
    if (len >= 3 && memcmp(text, "\xEF\xBB\xBF", 3) == 0) r.p += 3;
    if (expect(&r, '{')) {
        skip_ws(&r);
        bool first = true;
        while (!r.failed) {
            skip_ws(&r);
            if (r.p < r.end && *r.p == '}') { r.p++; break; }
            if (!first && !expect(&r, ',')) break;
            first = false;
            char name[32];
            if (!read_string(&r, name, sizeof(name)) || !expect(&r, ':')) break;
            int layer = -1, shift = 0;
            for (int l = 0; l < NLAYERS && layer < 0; l++) {
                size_t ln = strlen(LAYER_NAMES[l]);
                if (strcmp(name, LAYER_NAMES[l]) == 0) layer = l;
                else if (strncmp(name, LAYER_NAMES[l], ln) == 0 &&
                         strcmp(name + ln, "-shift") == 0) { layer = l; shift = 1; }
            }
            if (layer < 0) { fail(&r, "unknown layer \"%.20s\"", name); break; }
            if (seen[shift * NLAYERS + layer]) { fail(&r, "layer \"%s\" twice", name); break; }
            seen[shift * NLAYERS + layer] = true;
            if (!expect(&r, '[')) break;
            tok_t *row = &toks[(shift * NLAYERS + layer) * n];
            int i = 0;
            skip_ws(&r);
            if (r.p < r.end && *r.p == ']') { r.p++; continue; }
            while (!r.failed) {
                tok_t t;
                if (!read_entry(&r, &t, name, i)) break;
                if (i >= n) { fail(&r, "layer \"%s\" has more than %d keys", name, n); break; }
                row[i++] = t;
                skip_ws(&r);
                if (r.p < r.end && *r.p == ',') { r.p++; continue; }
                expect(&r, ']');
                break;
            }
            /* Keys past the end stay T_MISSING: they fall back. */
        }
        skip_ws(&r);
        if (!r.failed && r.p < r.end) fail(&r, "text after the end");
    }
    if (!r.failed && !seen[0]) {
        r.failed = true;
        snprintf(err, errlen, "no \"main\" layer");
    }

    bool ok = !r.failed;
    for (int s = 0; ok && s < 2; s++) {
        for (int l = 0; ok && l < NLAYERS; l++) {
            /* The unshifted counterpart: the layer's own, else main's. */
            int pl = seen[l] ? l : 0;
            for (int key = 0; ok && key < n; key++) {
                const tok_t &t = toks[(s * NLAYERS + l) * n + key];
                const tok_t &plain = toks[pl * n + key];
                ok = to_action(t, s == 1, plain, b,
                               &k->tables[(s * NLAYERS + l) * n + key], err, errlen);
            }
        }
    }
    free(toks);
    if (!ok) {
        free(b);
        free_buf(k);
        return -1;
    }
    k->km.layers = k->tables;
    k->km.shift_layers = k->tables + NLAYERS * n;
    k->km.nlayers = NLAYERS;
    install(k, b->chars, b->nchars);
    free(b);
    return 0;
}

extern "C" int matrix_kbd_json_apply(const char *text, size_t len,
                                     matrix_kbd_json_format_t fmt,
                                     char *err, size_t errlen)
{
    return fmt == MATRIX_KBD_JSON_ZEROWRITER ? zw_apply(text, len, err, errlen)
                                             : mj_apply(text, len, err, errlen);
}

extern "C" int matrix_kbd_json_load(const char *path, matrix_kbd_json_format_t fmt,
                                    char *err, size_t errlen)
{
    const char *base = strrchr(path, '/');
    base = base ? base + 1 : path;
    FILE *f = fopen(path, "rb");
    if (!f) { snprintf(err, errlen, "%s not found", base); return -1; }
    char *buf = (char *)malloc(JSON_MAX_BYTES + 1);
    if (!buf) { fclose(f); snprintf(err, errlen, "out of memory"); return -1; }
    size_t len = fread(buf, 1, JSON_MAX_BYTES + 1, f);
    fclose(f);
    if (len > JSON_MAX_BYTES) {
        free(buf);
        snprintf(err, errlen, "%s is larger than %d KB", base, JSON_MAX_BYTES / 1024);
        return -1;
    }
    buf[len] = '\0';
    int rc = matrix_kbd_json_apply(buf, len, fmt, err, errlen);
    free(buf);
    return rc;
}

extern "C" void matrix_kbd_json_unload(void)
{
    install(NULL, NULL, 0);
}
