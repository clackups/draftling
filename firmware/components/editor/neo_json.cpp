/* A small JSON document model -- see neo_json.h. */

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include "neo_json.h"

#define NJ_MAX_DEPTH 64

/* ---- values ------------------------------------------------------ */

extern "C" nj_t *nj_new(nj_type_t t)
{
    nj_t *v = (nj_t *)calloc(1, sizeof(nj_t));
    if (v) v->t = t;
    return v;
}

extern "C" nj_t *nj_new_str(const char *s)
{
    nj_t *v = nj_new(NJ_STR);
    if (!v) return NULL;
    v->s = strdup(s ? s : "");
    if (!v->s) { free(v); return NULL; }
    return v;
}

extern "C" nj_t *nj_new_int(long long n)
{
    char b[24];
    snprintf(b, sizeof(b), "%lld", n);
    nj_t *v = nj_new_str(b);
    if (v) v->t = NJ_NUM;
    return v;
}

extern "C" void nj_free(nj_t *v)
{
    if (!v) return;
    for (int i = 0; i < v->n; i++) {
        nj_free(v->kids[i]);
        if (v->keys) free(v->keys[i]);
    }
    free(v->kids);
    free(v->keys);
    free(v->s);
    free(v);
}

static bool grow(nj_t *v)
{
    if (v->n < v->cap) return true;
    int cap = v->cap ? v->cap * 2 : 8;
    nj_t **k = (nj_t **)realloc(v->kids, (size_t)cap * sizeof(*k));
    if (!k) return false;
    v->kids = k;
    if (v->t == NJ_OBJ) {
        char **ks = (char **)realloc(v->keys, (size_t)cap * sizeof(*ks));
        if (!ks) return false;
        v->keys = ks;
    }
    v->cap = cap;
    return true;
}

extern "C" nj_t *nj_get(const nj_t *obj, const char *key)
{
    if (!obj || obj->t != NJ_OBJ) return NULL;
    for (int i = 0; i < obj->n; i++)
        if (strcmp(obj->keys[i], key) == 0) return obj->kids[i];
    return NULL;
}

extern "C" const char *nj_str(const nj_t *v)
{
    return (v && v->t == NJ_STR) ? v->s : NULL;
}

extern "C" bool nj_set(nj_t *obj, const char *key, nj_t *val)
{
    if (!val) return false;
    if (!obj || obj->t != NJ_OBJ) { nj_free(val); return false; }
    for (int i = 0; i < obj->n; i++) {
        if (strcmp(obj->keys[i], key) == 0) {
            nj_free(obj->kids[i]);
            obj->kids[i] = val;
            return true;
        }
    }
    char *k = strdup(key);
    if (!k || !grow(obj)) { free(k); nj_free(val); return false; }
    obj->keys[obj->n] = k;
    obj->kids[obj->n++] = val;
    return true;
}

extern "C" bool nj_insert(nj_t *arr, int idx, nj_t *val)
{
    if (!val) return false;
    if (!arr || arr->t != NJ_ARR || !grow(arr)) { nj_free(val); return false; }
    if (idx < 0) idx = 0;
    if (idx > arr->n) idx = arr->n;
    memmove(arr->kids + idx + 1, arr->kids + idx, (size_t)(arr->n - idx) * sizeof(nj_t *));
    arr->kids[idx] = val;
    arr->n++;
    return true;
}

extern "C" void nj_remove(nj_t *v, int idx)
{
    if (!v || (v->t != NJ_ARR && v->t != NJ_OBJ) || idx < 0 || idx >= v->n) return;
    nj_free(v->kids[idx]);
    memmove(v->kids + idx, v->kids + idx + 1, (size_t)(v->n - idx - 1) * sizeof(nj_t *));
    if (v->keys) {
        free(v->keys[idx]);
        memmove(v->keys + idx, v->keys + idx + 1, (size_t)(v->n - idx - 1) * sizeof(char *));
    }
    v->n--;
}

extern "C" int nj_find_str(const nj_t *arr, const char *s)
{
    if (!arr || arr->t != NJ_ARR || !s) return -1;
    for (int i = 0; i < arr->n; i++) {
        const char *x = nj_str(arr->kids[i]);
        if (x && strcmp(x, s) == 0) return i;
    }
    return -1;
}

/* ---- parser ------------------------------------------------------- */

typedef struct {
    const char *p, *end;
    int depth;
} pst_t;

static void skip_ws(pst_t *ps)
{
    while (ps->p < ps->end && (*ps->p == ' ' || *ps->p == '\t' || *ps->p == '\n' || *ps->p == '\r'))
        ps->p++;
}

/* A growable byte string. */
typedef struct { char *d; size_t n, cap; bool oom; } sbuf_t;

static void sb_add(sbuf_t *b, const char *s, size_t n)
{
    if (b->oom) return;
    if (b->n + n + 1 > b->cap) {
        size_t cap = b->cap ? b->cap : 64;
        while (cap < b->n + n + 1) cap *= 2;
        char *d = (char *)realloc(b->d, cap);
        if (!d) { b->oom = true; return; }
        b->d = d;
        b->cap = cap;
    }
    memcpy(b->d + b->n, s, n);
    b->n += n;
    b->d[b->n] = '\0';
}
static void sb_ch(sbuf_t *b, char c) { sb_add(b, &c, 1); }

static void sb_cp(sbuf_t *b, uint32_t cp)
{
    char u[4];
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

static int hex4(const char *p, const char *end)
{
    if (end - p < 4) return -1;
    int v = 0;
    for (int i = 0; i < 4; i++) {
        char c = p[i];
        int d = (c >= '0' && c <= '9') ? c - '0' : (c >= 'a' && c <= 'f') ? c - 'a' + 10
              : (c >= 'A' && c <= 'F') ? c - 'A' + 10 : -1;
        if (d < 0) return -1;
        v = v * 16 + d;
    }
    return v;
}

/* A string after its opening quote; malloc'd, NULL on error. A NUL
 * (\u0000) or a lone surrogate becomes U+FFFD. */
static char *parse_string(pst_t *ps)
{
    sbuf_t b = {};
    sb_add(&b, "", 0);
    while (ps->p < ps->end && *ps->p != '"') {
        unsigned char c = (unsigned char)*ps->p;
        if (c < 0x20) goto fail;
        if (c != '\\') {
            const char *q = ps->p;
            while (q < ps->end && *q != '"' && *q != '\\' && (unsigned char)*q >= 0x20) q++;
            sb_add(&b, ps->p, (size_t)(q - ps->p));
            ps->p = q;
            continue;
        }
        if (++ps->p >= ps->end) goto fail;
        char e = *ps->p++;
        switch (e) {
        case '"': sb_ch(&b, '"'); break;
        case '\\': sb_ch(&b, '\\'); break;
        case '/': sb_ch(&b, '/'); break;
        case 'b': sb_ch(&b, '\b'); break;
        case 'f': sb_ch(&b, '\f'); break;
        case 'n': sb_ch(&b, '\n'); break;
        case 'r': sb_ch(&b, '\r'); break;
        case 't': sb_ch(&b, '\t'); break;
        case 'u': {
            int u = hex4(ps->p, ps->end);
            if (u < 0) goto fail;
            ps->p += 4;
            uint32_t cp = (uint32_t)u;
            if (cp >= 0xD800 && cp < 0xDC00 && ps->end - ps->p >= 6 &&
                ps->p[0] == '\\' && ps->p[1] == 'u') {
                int lo = hex4(ps->p + 2, ps->end);
                if (lo >= 0xDC00 && lo < 0xE000) {
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (uint32_t)(lo - 0xDC00);
                    ps->p += 6;
                }
            }
            if (cp == 0 || (cp >= 0xD800 && cp < 0xE000)) cp = 0xFFFD;
            sb_cp(&b, cp);
            break;
        }
        default: goto fail;
        }
    }
    if (ps->p >= ps->end || b.oom) goto fail;
    ps->p++;     /* closing quote */
    return b.d;
fail:
    free(b.d);
    return NULL;
}

static nj_t *parse_value(pst_t *ps)
{
    skip_ws(ps);
    if (ps->p >= ps->end) return NULL;
    char c = *ps->p;
    if (c == '{' || c == '[') {
        if (++ps->depth > NJ_MAX_DEPTH) return NULL;
        bool obj = c == '{';
        nj_t *v = nj_new(obj ? NJ_OBJ : NJ_ARR);
        if (!v) return NULL;
        ps->p++;
        skip_ws(ps);
        char close = obj ? '}' : ']';
        if (ps->p < ps->end && *ps->p == close) { ps->p++; ps->depth--; return v; }
        for (;;) {
            char *key = NULL;
            if (obj) {
                skip_ws(ps);
                if (ps->p >= ps->end || *ps->p != '"') goto fail;
                ps->p++;
                key = parse_string(ps);
                if (!key) goto fail;
                skip_ws(ps);
                if (ps->p >= ps->end || *ps->p != ':') { free(key); goto fail; }
                ps->p++;
            }
            nj_t *kid = parse_value(ps);
            if (!kid) { free(key); goto fail; }
            /* a key given twice: the last value counts, as in
             * JSON.parse(), at the first one's place */
            int dup = -1;
            for (int i = 0; obj && i < v->n && dup < 0; i++)
                if (strcmp(v->keys[i], key) == 0) dup = i;
            if (dup >= 0) {
                free(key);
                nj_free(v->kids[dup]);
                v->kids[dup] = kid;
            } else {
                if (!grow(v)) { free(key); nj_free(kid); goto fail; }
                if (obj) v->keys[v->n] = key;
                v->kids[v->n++] = kid;
            }
            skip_ws(ps);
            if (ps->p >= ps->end) goto fail;
            if (*ps->p == ',') { ps->p++; continue; }
            if (*ps->p == close) { ps->p++; break; }
            goto fail;
        }
        ps->depth--;
        return v;
    fail:
        nj_free(v);
        return NULL;
    }
    if (c == '"') {
        ps->p++;
        char *s = parse_string(ps);
        if (!s) return NULL;
        nj_t *v = nj_new(NJ_STR);
        if (!v) { free(s); return NULL; }
        v->s = s;
        return v;
    }
    struct { const char *w; nj_type_t t; bool b; } lit[] = {
        { "true", NJ_BOOL, true }, { "false", NJ_BOOL, false }, { "null", NJ_NULL, false },
    };
    for (auto &l : lit) {
        size_t n = strlen(l.w);
        if ((size_t)(ps->end - ps->p) >= n && memcmp(ps->p, l.w, n) == 0) {
            ps->p += n;
            nj_t *v = nj_new(l.t);
            if (v) v->b = l.b;
            return v;
        }
    }
    /* a number: -?digits(.digits)?([eE][+-]?digits)? */
    const char *s = ps->p;
    if (ps->p < ps->end && *ps->p == '-') ps->p++;
    const char *d = ps->p;
    while (ps->p < ps->end && *ps->p >= '0' && *ps->p <= '9') ps->p++;
    if (ps->p == d) return NULL;
    if (ps->p < ps->end && *ps->p == '.') {
        const char *f = ++ps->p;
        while (ps->p < ps->end && *ps->p >= '0' && *ps->p <= '9') ps->p++;
        if (ps->p == f) return NULL;
    }
    if (ps->p < ps->end && (*ps->p == 'e' || *ps->p == 'E')) {
        ps->p++;
        if (ps->p < ps->end && (*ps->p == '+' || *ps->p == '-')) ps->p++;
        const char *x = ps->p;
        while (ps->p < ps->end && *ps->p >= '0' && *ps->p <= '9') ps->p++;
        if (ps->p == x) return NULL;
    }
    nj_t *v = nj_new(NJ_NUM);
    if (!v) return NULL;
    v->s = (char *)malloc((size_t)(ps->p - s) + 1);
    if (!v->s) { free(v); return NULL; }
    memcpy(v->s, s, (size_t)(ps->p - s));
    v->s[ps->p - s] = '\0';
    return v;
}

extern "C" nj_t *nj_parse(const char *text, size_t len)
{
    if (!text) return NULL;
    pst_t ps = { text, text + len, 0 };
    /* a UTF-8 BOM */
    if (len >= 3 && memcmp(text, "\xEF\xBB\xBF", 3) == 0) ps.p += 3;
    nj_t *v = parse_value(&ps);
    if (!v) return NULL;
    skip_ws(&ps);
    if (ps.p != ps.end) { nj_free(v); return NULL; }
    return v;
}

/* ---- writer -------------------------------------------------------- */

static void dump_str(sbuf_t *b, const char *s)
{
    sb_ch(b, '"');
    for (const char *p = s; *p; p++) {
        unsigned char c = (unsigned char)*p;
        switch (c) {
        case '"':  sb_add(b, "\\\"", 2); break;
        case '\\': sb_add(b, "\\\\", 2); break;
        case '\b': sb_add(b, "\\b", 2); break;
        case '\f': sb_add(b, "\\f", 2); break;
        case '\n': sb_add(b, "\\n", 2); break;
        case '\r': sb_add(b, "\\r", 2); break;
        case '\t': sb_add(b, "\\t", 2); break;
        default:
            if (c < 0x20) {
                char e[8];
                snprintf(e, sizeof(e), "\\u%04x", c);
                sb_add(b, e, 6);
            } else {
                sb_ch(b, (char)c);
            }
        }
    }
    sb_ch(b, '"');
}

static void indent(sbuf_t *b, int level)
{
    sb_ch(b, '\n');
    for (int i = 0; i < level; i++) sb_add(b, "  ", 2);
}

static void dump_value(sbuf_t *b, const nj_t *v, int level)
{
    switch (v->t) {
    case NJ_NULL: sb_add(b, "null", 4); break;
    case NJ_BOOL: v->b ? sb_add(b, "true", 4) : sb_add(b, "false", 5); break;
    case NJ_NUM:  sb_add(b, v->s, strlen(v->s)); break;
    case NJ_STR:  dump_str(b, v->s); break;
    case NJ_ARR:
    case NJ_OBJ: {
        bool obj = v->t == NJ_OBJ;
        if (v->n == 0) { sb_add(b, obj ? "{}" : "[]", 2); break; }
        sb_ch(b, obj ? '{' : '[');
        for (int i = 0; i < v->n; i++) {
            indent(b, level + 1);
            if (obj) {
                dump_str(b, v->keys[i]);
                sb_add(b, ": ", 2);
            }
            dump_value(b, v->kids[i], level + 1);
            if (i + 1 < v->n) sb_ch(b, ',');
        }
        indent(b, level);
        sb_ch(b, obj ? '}' : ']');
        break;
    }
    }
}

extern "C" char *nj_dump(const nj_t *v, size_t *out_len)
{
    sbuf_t b = {};
    sb_add(&b, "", 0);
    if (v) dump_value(&b, v, 0);
    if (b.oom) { free(b.d); return NULL; }
    if (out_len) *out_len = b.n;
    return b.d;
}
