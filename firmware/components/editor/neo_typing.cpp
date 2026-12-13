/* NEO's typing aids -- see neo_typing.h. A port of the rules in NEO's
 * app/typing-rules.js (smartKeys(), dialogueDashKey(), autoCapKey(),
 * typedQuote() and friends), on code points. NEO tests \p{L} and \s
 * with Unicode classes; the approximations here (is_letter(),
 * is_space()) cover the scripts Draftling types. */

#include <cstring>
#include <string>
#include "neo_typing.h"

typedef std::u32string ustr;

static ustr decode(const char *s, size_t n)
{
    ustr o;
    for (size_t i = 0; i < n;) {
        unsigned char c = (unsigned char)s[i];
        int k = c < 0x80 ? 0 : (c >> 5) == 6 ? 1 : (c >> 4) == 14 ? 2 : (c >> 3) == 30 ? 3 : -1;
        if (k < 0 || i + (size_t)k >= n) {   /* a stray byte, or cut short */
            o += (char32_t)0xFFFD;
            i++;
            continue;
        }
        char32_t cp = k == 0 ? c : (char32_t)(c & (0x3F >> k));
        bool bad = false;
        for (int j = 1; j <= k; j++) {
            unsigned char d = (unsigned char)s[i + j];
            if ((d & 0xC0) != 0x80) { bad = true; break; }
            cp = (cp << 6) | (d & 0x3F);
        }
        if (bad) { o += (char32_t)0xFFFD; i++; continue; }
        o += cp;
        i += (size_t)k + 1;
    }
    return o;
}

static std::string encode(const ustr &u)
{
    std::string o;
    for (char32_t cp : u) {
        if (cp < 0x80) {
            o += (char)cp;
        } else if (cp < 0x800) {
            o += (char)(0xC0 | (cp >> 6));
            o += (char)(0x80 | (cp & 0x3F));
        } else if (cp < 0x10000) {
            o += (char)(0xE0 | (cp >> 12));
            o += (char)(0x80 | ((cp >> 6) & 0x3F));
            o += (char)(0x80 | (cp & 0x3F));
        } else {
            o += (char)(0xF0 | (cp >> 18));
            o += (char)(0x80 | ((cp >> 12) & 0x3F));
            o += (char)(0x80 | ((cp >> 6) & 0x3F));
            o += (char)(0x80 | (cp & 0x3F));
        }
    }
    return o;
}

/* \s */
static bool is_space(char32_t c)
{
    return c == ' ' || (c >= 0x09 && c <= 0x0D) || c == 0xA0 || c == 0x1680 ||
           (c >= 0x2000 && c <= 0x200A) || c == 0x2028 || c == 0x2029 || c == 0x202F ||
           c == 0x205F || c == 0x3000 || c == 0xFEFF;
}

/* \p{L} (with the marks \p{M}, which NEO's rules group with it) */
static bool is_letter(char32_t c)
{
    if (c < 0x80) return (c | 0x20) >= 'a' && (c | 0x20) <= 'z';
    if (c < 0xC0) return c == 0xAA || c == 0xB5 || c == 0xBA;
    if (c == 0xD7 || c == 0xF7) return false;
    if (c >= 0x2000 && c <= 0x2BFF) return false;     /* punctuation, symbols */
    if (c >= 0x3000 && c <= 0x303F) return false;
    if (c >= 0xE000 && c <= 0xF8FF) return false;
    if (c >= 0xFE30 && c <= 0xFE6F) return false;
    if (c >= 0xFF00 && c <= 0xFF20) return false;
    return true;
}

static bool is_digit(char32_t c) { return c >= '0' && c <= '9'; }

/* The capital of a lowercase letter; the letter itself otherwise. */
static char32_t upper(char32_t c, bool turkish)
{
    if (c >= 'a' && c <= 'z') return (turkish && c == 'i') ? 0x130 : c - 32;
    if (c >= 0xE0 && c <= 0xFE && c != 0xF7) return c - 32;
    if (c == 0xFF) return 0x178;
    if (c == 0x131) return 'I';
    if (c >= 0x100 && c <= 0x137) return (c & 1) ? c - 1 : c;
    if (c >= 0x139 && c <= 0x148) return (c & 1) ? c : c - 1;
    if (c >= 0x14A && c <= 0x177) return (c & 1) ? c - 1 : c;
    if (c == 0x17A || c == 0x17C || c == 0x17E) return c - 1;
    if (c == 0x1A1 || c == 0x1B0 || c == 0x219 || c == 0x21B) return c - 1;
    if (c == 0x259) return 0x18F;
    if (c == 0x292) return 0x1B7;
    if (c == 0x3AC) return 0x386;
    if (c >= 0x3AD && c <= 0x3AF) return c - 37;
    if (c == 0x3C2) return 0x3A3;
    if (c >= 0x3B1 && c <= 0x3C9) return c - 32;
    if (c == 0x3CC) return 0x38C;
    if (c == 0x3CD || c == 0x3CE) return c - 63;
    if (c >= 0x430 && c <= 0x44F) return c - 32;
    if (c >= 0x450 && c <= 0x45F) return c - 80;
    if ((c >= 0x460 && c <= 0x481) || (c >= 0x48A && c <= 0x4BF) || (c >= 0x4D0 && c <= 0x4FF))
        return (c & 1) ? c - 1 : c;
    if (c >= 0x4C1 && c <= 0x4CE) return (c & 1) ? c : c - 1;
    if (c == 0x4CF) return 0x4C0;
    if ((c >= 0x1E00 && c <= 0x1E95) || (c >= 0x1EA0 && c <= 0x1EFF)) return (c & 1) ? c - 1 : c;
    return c;
}

static bool lang_is(const std::string &lang, const char *code)
{
    size_t n = strlen(code);
    return lang.compare(0, n, code) == 0 && (lang.size() == n || lang[n] == '-' || lang[n] == '_');
}

/* ---- quotation marks ---- */

typedef struct { ustr open, close; bool singles; } quotes_t;

static quotes_t quote_style(const std::string &lang)
{
    static const struct { const char *code; const char *open, *close; bool singles; } styles[] = {
        /* the exact code first, then the language (QUOTE_STYLES) */
        { "pt-PT", "\xC2\xAB", "\xC2\xBB", false },
        { "de-CH", "\xC2\xAB", "\xC2\xBB", false },
        { "en", "\xE2\x80\x9C", "\xE2\x80\x9D", true },
        { "nl", "\xE2\x80\x9C", "\xE2\x80\x9D", true },
        { "pt", "\xE2\x80\x9C", "\xE2\x80\x9D", true },
        { "fr", "\xC2\xAB\xE2\x80\xAF", "\xE2\x80\xAF\xC2\xBB", false },
        { "es", "\xC2\xAB", "\xC2\xBB", false },
        { "it", "\xC2\xAB", "\xC2\xBB", false },
        { "de", "\xC2\xBB", "\xC2\xAB", false },
        { "pl", "\xE2\x80\x9E", "\xE2\x80\x9D", false },
        { "ro", "\xE2\x80\x9E", "\xE2\x80\x9D", false },
        { "ru", "\xC2\xAB", "\xC2\xBB", false },
        { "uk", "\xC2\xAB", "\xC2\xBB", false },
        { "el", "\xC2\xAB", "\xC2\xBB", false },
        { "hu", "\xE2\x80\x9E", "\xE2\x80\x9D", false },
        { "sv", "\xE2\x80\x9D", "\xE2\x80\x9D", false },
        { "da", "\xC2\xBB", "\xC2\xAB", false },
        { "ko", "\xE2\x80\x9C", "\xE2\x80\x9D", true },
    };
    std::string base = lang.substr(0, lang.find_first_of("-_"));
    for (int pass = 0; pass < 2; pass++)
        for (const auto &s : styles)
            if (pass == 0 ? lang == s.code : base == s.code)
                return { decode(s.open, strlen(s.open)), decode(s.close, strlen(s.close)),
                         s.singles };
    return { U"\u201C", U"\u201D", true };
}

static ustr trim(const ustr &s)
{
    size_t a = 0, b = s.size();
    while (a < b && is_space(s[a])) a++;
    while (b > a && is_space(s[b - 1])) b--;
    return s.substr(a, b - a);
}

/* How often each mark opens a quotation in text (bookQuotes()'s count):
 * the mark followed by a letter or a digit. */
static int opens_count(const ustr &t, const ustr &mark, bool space_ok)
{
    int n = 0;
    if (mark.empty()) return 0;
    for (size_t i = 0; i + mark.size() <= t.size(); i++) {
        if (t.compare(i, mark.size(), mark) != 0) continue;
        size_t j = i + mark.size();
        if (space_ok && j < t.size() && is_space(t[j])) j++;
        if (j < t.size() && (is_letter(t[j]) || is_digit(t[j]))) n++;
    }
    return n;
}

/* The marks of the book: its language's, unless the chapter has settled
 * on guillemets (or German / Danish low quotes) of its own. */
static quotes_t book_quotes(const std::string &lang, const ustr &chapter)
{
    quotes_t q = quote_style(lang);
    ustr own = trim(q.open);
    int nr = own == U"\u00BB" ? 0 : opens_count(chapter, U"\u00BB", false);
    int nl = own == U"\u00AB" ? 0 : opens_count(chapter, U"\u00AB", false);
    int nlow = own == U"\u201E" ? 0 : opens_count(chapter, U"\u201E", false);
    int nown = opens_count(chapter, own, true);
    if (nlow > nown && nlow >= nr && nlow >= nl && (lang_is(lang, "de") || lang_is(lang, "da")))
        return { U"\u201E", U"\u201C", false };
    if (nr > nown && nr >= nl)
        return { U"\u00BB", lang_is(lang, "sv") ? U"\u00BB" : U"\u00AB", false };
    if (nl > nown && nl > nr) return { U"\u00AB", U"\u00BB", false };
    return q;
}

/* Is a quotation in these marks open in the text (quoteOpenIn())? */
static bool quote_open_in(const ustr &t, const ustr &open_s, const ustr &close_s, char32_t straight)
{
    ustr open = trim(open_s), close = trim(close_s);
    int depth = 0, straights = 0;
    for (size_t i = 0; i < t.size(); i++) {
        ustr c(1, t[i]);
        if (straight && t[i] == straight) straights++;
        else if (c == open && open == close) depth = depth ? 0 : 1;
        else if (c == open) depth++;
        else if (c == close) {
            if (close == U"\u2019" && i > 0 && is_letter(t[i - 1]) && i + 1 < t.size() &&
                is_letter(t[i + 1]))
                continue;
            if (depth > 0) depth--;
        }
    }
    return depth > 0 || (straights & 1);
}

static bool in(char32_t c, const char32_t *set)
{
    for (; *set; set++)
        if (*set == c) return true;
    return false;
}

/* Does a quote typed after this text open one (quoteOpensAfter())? */
static bool quote_opens_after(const ustr &b)
{
    static const char32_t facing[] = U"\u2018\u201C\u00AB\u00BB\u203A\u2039";
    size_t i = b.size();
    while (i > 0 && in(b[i - 1], facing)) i--;
    if (i == b.size())
        return b.empty() || is_space(b[i - 1]) || in(b[i - 1], U"([{\u201E\u201A>");
    if (i == 0) return true;
    char32_t c = b[i - 1];
    return !(is_letter(c) || is_digit(c) || in(c, U".,;:!?\u2026)]}\u2019\u201D\u202F"));
}

/* What a typed " or ' becomes (typedQuote()). */
static ustr typed_quote(char32_t key, const ustr &b, const std::string &lang, const ustr &chapter)
{
    quotes_t q = book_quotes(lang, chapter);
    quotes_t sq = { U"", U"", false };
    bool have_sq = false;
    if (key == '\'') {
        if (quote_style(lang).singles) {
            sq = { U"\u2018", U"\u2019", false };
            have_sq = true;
        } else if (lang_is(lang, "de")) {
            ustr d = trim(q.open);
            if (d == U"\u00BB")      sq = { U"\u203A", U"\u2039", false };
            else if (d == U"\u00AB") sq = { U"\u2039", U"\u203A", false };
            else                     sq = { U"\u201A", U"\u2018", false };
            have_sq = true;
        }
    }
    char32_t last = b.empty() ? 0 : b.back();
    bool opening = quote_opens_after(b);
    if (last == 0x2014 || last == 0x2013)
        opening = key == '"' ? !quote_open_in(b, q.open, q.close, '"')
                             : !quote_open_in(b, U"\u2018", U"\u2019", 0);
    if (key == '"') return opening ? q.open : q.close;
    if (!have_sq) return U"\u2019";
    if (opening) return sq.open;
    if (sq.close != U"\u2019" && quote_open_in(b, sq.open, sq.close, 0)) return sq.close;
    return U"\u2019";
}

/* ---- dialogue dashes (dialogueDashEdits()) ---- */

typedef struct { const char32_t *open; const char32_t *space; const char32_t *mid; } dashes_t;

static dashes_t dash_style(const std::string &lang)
{
    if (lang_is(lang, "pt") || lang_is(lang, "ru") || lang_is(lang, "uk"))
        return { U"\u2014", U" ", U"\u2014" };
    if (lang_is(lang, "hu")) return { U"\u2013", U" ", U"\u2013" };
    if (lang_is(lang, "es")) return { U"\u2014", U"", U"\u2014" };
    return { U"\u2014", NULL, U"\u2013" };
}

static bool is_quote_mark(char32_t c) { return in(c, U"\"'\u201C\u201D\u2018\u2019\u00AB\u00BB\u201E"); }

/* The hyphen opening the paragraph, or the one just behind the cursor,
 * once the key after it shows it is a dash. Changes b in place. */
static void dialogue_dash(ustr &b, const ustr &key, const std::string &lang)
{
    dashes_t st = dash_style(lang);
    bool lone = !b.empty() && b[0] == '-';
    for (size_t i = 1; lone && i < b.size(); i++)
        if (!is_space(b[i])) lone = false;
    if (lone) {
        /* ^-(\s+)(?=[^\s-]) or ^-(?=[^\s\d-]), the key being what follows */
        if (key.empty()) return;
        char32_t k = key[0];
        ustr spaces = b.substr(1);
        bool ok = spaces.empty() ? !(is_space(k) || is_digit(k) || k == '-')
                                 : !(is_space(k) || k == '-');
        if (!ok) return;
        ustr to = st.open;
        to += st.space ? ustr(st.space) : spaces;
        b = to;
        return;
    }
    size_t n = b.size();
    if (n < 2 || b[n - 1] != '-' || !is_space(b[n - 2])) return;
    bool ok;
    if (key.empty()) ok = true;   /* the paragraph ends: Enter */
    else ok = is_space(key[0]) || in(key[0], U".,;:!?\u2026)]") || is_quote_mark(key[0]);
    if (ok) b.replace(n - 1, 1, st.mid);
}

/* ---- capitals ---- */

static bool abbreviation(const ustr &w)
{
    static const char *const list[] = {
        "mr", "mrs", "ms", "dr", "st", "jr", "sr", "vs", "etc", "e.g", "i.e", "cf", "approx",
        "no", "vol", "pp", "p", "fig", "ca", "mt", "ft", "lt", "sgt", "capt", "col", "gen",
        "prof", "rev", "hon", "inc", "ltd", "co", "ave", "a.m", "p.m", "sra", "srta", "dra",
        "av", "ex", "z.b", "bzw", "ggf", "usw", "m", "mme", "mlle", "f.eks", "bl.a", "dvs",
        "osv", "mv", "evt", "jf", "kl", "nr", "pga", "mht", "inkl",
    };
    std::string a;
    for (char32_t c : w) {
        if (c >= 0x80) return false;   /* every entry is ASCII */
        a += (char)(c >= 'A' && c <= 'Z' ? c + 32 : c);
    }
    for (const char *e : list)
        if (a == e) return true;
    return false;
}

/* Does a letter typed after b start a sentence (autoCapKey())? */
static bool sentence_starts(const ustr &b)
{
    static const char32_t lead[] = U"\"'\u201C\u2018\u201E\u00AB\u00BB([\u00BF\u00A1\u2014\u2013-";
    bool all = true;
    for (char32_t c : b)
        if (!is_space(c) && !in(c, lead)) { all = false; break; }
    if (all) return true;
    /* NEO: (?<!\.)\.\s+ and one opening quote or bracket, at the end */
    size_t i = b.size();
    if (i && in(b[i - 1], U"\"'\u201C\u2018\u201E\u00AB(["))
        i--;
    size_t sp = i;
    while (i && is_space(b[i - 1])) i--;
    if (i == sp || i == 0 || b[i - 1] != '.') return false;
    size_t dot = i - 1;
    if (dot > 0 && b[dot - 1] == '.') return false;
    /* the word before the full stop: ([\p{L}.]+)\.$ */
    size_t w = dot;
    while (w > 0 && (is_letter(b[w - 1]) || b[w - 1] == '.')) w--;
    ustr word = b.substr(w, dot - w);
    if (abbreviation(word)) return false;
    return !(word.size() == 1 && is_letter(word[0]));
}

extern "C" bool neo_typing_rule(const char *before, size_t n, const char *key, const char *lang_c,
                                const char *chapter, size_t clen, unsigned flags, neo_typed_t *r)
{
    std::string lang = lang_c && *lang_c ? lang_c : "en";
    const ustr orig = decode(before, n);
    ustr b = orig;
    ustr k = decode(key, strlen(key));
    if (k.size() > 1) return false;
    bool turkish = lang_is(lang, "tr") || lang_is(lang, "az");
    bool german = lang_is(lang, "de");

    dialogue_dash(b, k, lang);

    if (!k.empty() && !(flags & NEO_TYPE_NO_CAPS)) {
        char32_t c = k[0];
        char32_t u = upper(c, turkish);
        if (u != c && is_letter(c)) {
            if (sentence_starts(b)) k[0] = u;
        } else if (lang_is(lang, "en") && b.size() &&
                   (is_space(c) || in(c, U",;:!?'\u2019\")\u201D]\u2014\u2013-"))) {
            /* NEO: an "i" after no letter, digit, apostrophe, . ( or - */
            size_t m = b.size();
            if (b[m - 1] == 'i' &&
                (m == 1 || !(is_letter(b[m - 2]) || is_digit(b[m - 2]) ||
                             in(b[m - 2], U"'\u2019.(-"))))
                b[m - 1] = 'I';
        }
    }

    if (!k.empty()) {
        char32_t c = k[0];
        size_t m = b.size();
        if (c == '-' && m && b[m - 1] == '-') {
            b.pop_back();
            k = german ? U"\u2013" : U"\u2014";
        } else if (c == '-' && german && m && b[m - 1] == 0x2013) {
            b.pop_back();
            k = U"\u2014";
        } else if (c == '.' && m >= 2 && b[m - 1] == '.' && b[m - 2] == '.') {
            b.resize(m - 2);
            k = U"\u2026";
        } else if (lang_is(lang, "fr") && in(c, lang_is(lang, "fr-CA") ? U":" : U";:!?") && m &&
                   (b[m - 1] == ' ' || b[m - 1] == 0xA0)) {
            b.pop_back();
            k = ustr(U"\u202F") + c;
        } else if (c == '"' || c == '\'') {
            ustr ch = chapter ? decode(chapter, clen) : ustr();
            k = typed_quote(c, b, lang, ch);
        }
    }

    /* the changed tail of before, and what replaces it */
    size_t same = 0;
    while (same < orig.size() && same < b.size() && orig[same] == b[same]) same++;
    ustr key_in = decode(key, strlen(key));
    if (same == orig.size() && b.size() == orig.size() && k == key_in) return false;
    std::string old_tail = encode(orig.substr(same));
    std::string out = encode(b.substr(same)) + encode(k);
    if (out.size() >= sizeof(r->out)) return false;
    /* bytes that did not decode would not be put back as they were */
    if (old_tail.size() > n || memcmp(before + n - old_tail.size(), old_tail.data(), old_tail.size()))
        return false;
    r->del = old_tail.size();
    memcpy(r->out, out.c_str(), out.size() + 1);
    return true;
}
