/* wifi.cfg reader and writer, see include/wifi_cfg.h. */
#include "wifi_cfg.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>

/* The next line of [p, end): its start and length without CR / LF.
 * Returns the start of the line after it. */
static const char *next_line(const char *p, const char *end,
                             const char **line, size_t *line_len)
{
    size_t rem = end > p ? (size_t)(end - p) : 0;
    const char *nl = rem ? memchr(p, '\n', rem) : NULL;
    const char *e = nl ? nl : p + rem;
    *line = p;
    *line_len = (size_t)(e - p);
    if (*line_len && p[*line_len - 1] == '\r') (*line_len)--;
    return nl ? nl + 1 : p + rem;
}

static bool is_blank(const char *s, size_t n)
{
    for (size_t i = 0; i < n; i++)
        if (s[i] != ' ' && s[i] != '\t') return false;
    return true;
}

/* "key=value" with spaces around the key and the value: copies the key
 * (the caller compares it ignoring case) and points at the value. */
static bool split_kv(const char *s, size_t n, char *key, size_t key_sz,
                     const char **val, size_t *val_len)
{
    const char *eq = memchr(s, '=', n);
    if (!eq) return false;
    const char *k = s, *ke = eq;
    while (k < ke && (*k == ' ' || *k == '\t')) k++;
    while (ke > k && (ke[-1] == ' ' || ke[-1] == '\t')) ke--;
    size_t kl = (size_t)(ke - k);
    if (kl >= key_sz) return false;
    memcpy(key, k, kl);
    key[kl] = '\0';
    const char *v = eq + 1, *ve = s + n;
    while (v < ve && (*v == ' ' || *v == '\t')) v++;
    while (ve > v && (ve[-1] == ' ' || ve[-1] == '\t')) ve--;
    *val = v;
    *val_len = (size_t)(ve - v);
    return true;
}

/* A value the current format can hold: no line break (quotes and
 * backslashes are escaped, spaces are kept inside the quotes). */
static bool kv_value_ok(const char *s)
{
    return strpbrk(s, "\r\n") == NULL;
}

static bool set_str(char *dst, size_t dst_sz, const char *src, size_t n)
{
    if (n >= dst_sz) return false;
    memcpy(dst, src, n);
    dst[n] = '\0';
    return true;
}

/* A value of the current format: "..." (the spaces around it already
 * trimmed), \" a quote and \\ a backslash inside; any other backslash
 * is kept as it is. False without the quotes, with a quote that is not
 * escaped, or when it does not fit dst. */
static bool set_quoted(char *dst, size_t dst_sz, const char *v, size_t n)
{
    if (n < 2 || v[0] != '"' || v[n - 1] != '"') return false;
    size_t o = 0;
    for (size_t i = 1; i < n - 1; i++) {
        char c = v[i];
        if (c == '"') return false;
        if (c == '\\' && i + 1 < n - 1 && (v[i + 1] == '"' || v[i + 1] == '\\'))
            c = v[++i];
        else if (c == '\\' && i + 1 == n - 1)
            return false;   /* \" at the end: the closing quote is escaped */
        if (o + 1 >= dst_sz) return false;
        dst[o++] = c;
    }
    dst[o] = '\0';
    return true;
}

/* Append s to out as a quoted value. */
static bool put_quoted(char *out, size_t out_sz, size_t *pos, const char *s)
{
    size_t p = *pos;
    if (p + 1 >= out_sz) return false;
    out[p++] = '"';
    for (; *s; s++) {
        if (*s == '"' || *s == '\\') {
            if (p + 1 >= out_sz) return false;
            out[p++] = '\\';
        }
        if (p + 1 >= out_sz) return false;
        out[p++] = *s;
    }
    if (p + 1 >= out_sz) return false;
    out[p++] = '"';
    out[p] = '\0';
    *pos = p;
    return true;
}

static bool put_str(char *out, size_t out_sz, size_t *pos, const char *s)
{
    size_t n = strlen(s);
    if (*pos + n >= out_sz) return false;
    memcpy(out + *pos, s, n + 1);
    *pos += n;
    return true;
}

/* Append a parsed network unless it is invalid or a duplicate. */
static int add_parsed(wifi_network_t *nets, int n, int max, const wifi_network_t *w,
                      bool valid)
{
    if (!valid || !w->ssid[0] || n >= max) return n;
    if (wifi_cfg_find(nets, n, w->ssid) >= 0) return n;
    nets[n] = *w;
    return n + 1;
}

int wifi_cfg_parse(const char *text, size_t len, wifi_network_t *nets, int max)
{
    if (!text || !nets || max <= 0) return 0;
    const char *p = text, *end = text + len;
    /* A NUL ends the text (a string passed with its buffer size). */
    const char *z = memchr(text, '\0', len);
    if (z) end = z;

    /* Which format: the first line that is not blank or a comment. */
    bool kv = false;
    for (const char *q = p; q < end;) {
        const char *line;
        size_t n;
        q = next_line(q, end, &line, &n);
        if (is_blank(line, n) || line[0] == '#') continue;
        while (n && (*line == ' ' || *line == '\t')) { line++; n--; }
        kv = n >= 5 && strncasecmp(line, "ssid", 4) == 0 &&
             (line[4] == '=' || line[4] == ' ' || line[4] == '\t') &&
             memchr(line, '=', n) != NULL;
        if (kv) {
            /* "ssid  =" is fine, "ssidx=" is not. */
            const char *e = memchr(line, '=', n);
            for (const char *c = line + 4; c < e; c++)
                if (*c != ' ' && *c != '\t') kv = false;
        }
        break;
    }

    int count = 0;
    if (!kv) {
        /* The original format: SSID, then password. */
        const char *l1, *l2 = "";
        size_t n1, n2 = 0;
        p = next_line(p, end, &l1, &n1);
        if (p < end) next_line(p, end, &l2, &n2);
        wifi_network_t w;
        memset(&w, 0, sizeof(w));
        bool ok = set_str(w.ssid, sizeof(w.ssid), l1, n1) &&
                  set_str(w.pass, sizeof(w.pass), l2, n2);
        return add_parsed(nets, 0, max, &w, ok);
    }

    wifi_network_t w;
    bool have = false, valid = false;
    while (p < end) {
        const char *line, *val;
        size_t n, vn;
        char key[16];
        p = next_line(p, end, &line, &n);
        if (is_blank(line, n)) continue;
        const char *t = line;
        size_t tn = n;
        while (tn && (*t == ' ' || *t == '\t')) { t++; tn--; }
        if (*t == '#') continue;
        if (!split_kv(line, n, key, sizeof(key), &val, &vn)) continue;
        if (strcasecmp(key, "ssid") == 0) {
            if (have) count = add_parsed(nets, count, max, &w, valid);
            memset(&w, 0, sizeof(w));
            have = true;
            valid = set_quoted(w.ssid, sizeof(w.ssid), val, vn);
        } else if (have && (strcasecmp(key, "password") == 0 ||
                            strcasecmp(key, "pass") == 0)) {
            if (!set_quoted(w.pass, sizeof(w.pass), val, vn)) valid = false;
        }
    }
    if (have) count = add_parsed(nets, count, max, &w, valid);
    return count;
}

int wifi_cfg_format(const wifi_network_t *nets, int n, char *out, size_t out_sz)
{
    if (!out || out_sz == 0) return -1;
    size_t pos = 0;
    int r = snprintf(out, out_sz,
        "# WiFi networks, tried in this order. For each network an\n"
        "# ssid=\"...\" line and a password=\"...\" line (\"\" for an open\n"
        "# network); inside the quotes write \\\" for \" and \\\\ for \\.\n");
    if (r < 0 || (size_t)r >= out_sz) return -1;
    pos = (size_t)r;
    for (int i = 0; i < n; i++) {
        if (!kv_value_ok(nets[i].ssid) || !kv_value_ok(nets[i].pass))
            return -1;
        if (!put_str(out, out_sz, &pos, i ? "\nssid=" : "ssid=") ||
            !put_quoted(out, out_sz, &pos, nets[i].ssid) ||
            !put_str(out, out_sz, &pos, "\npassword=") ||
            !put_quoted(out, out_sz, &pos, nets[i].pass) ||
            !put_str(out, out_sz, &pos, "\n"))
            return -1;
    }
    return (int)pos;
}

int wifi_cfg_find(const wifi_network_t *nets, int n, const char *ssid)
{
    if (!nets || !ssid) return -1;
    for (int i = 0; i < n; i++)
        if (strcmp(nets[i].ssid, ssid) == 0) return i;
    return -1;
}

int wifi_cfg_put(wifi_network_t *nets, int n, int max,
                 const char *ssid, const char *pass)
{
    if (!nets || max <= 0 || !ssid) return -1;
    if (!pass) pass = "";
    size_t sl = strlen(ssid), pl = strlen(pass);
    if (sl == 0 || sl >= sizeof(nets[0].ssid) || pl >= sizeof(nets[0].pass) ||
        !kv_value_ok(ssid) || !kv_value_ok(pass))
        return -1;
    int i = wifi_cfg_find(nets, n, ssid);
    if (i < 0) {
        i = n < max ? n++ : max - 1;
        memcpy(nets[i].ssid, ssid, sl + 1);
        nets[i].pass[0] = '\0';
    }
    if (pass[0] || !nets[i].pass[0]) memcpy(nets[i].pass, pass, pl + 1);
    return n;
}
