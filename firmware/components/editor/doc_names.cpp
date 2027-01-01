/* File name helpers of the editor UI: the file browser's search and
 * names proposed from a document's text. No ESP-IDF calls; host test:
 * test/doc_names/run.sh. */
#include "doc_names.h"

#include <cstdint>
#include <cstring>
#include <string>

/* ---- Search ---- */

/* Lower case of a code point that takes two bytes in UTF-8 (its lower
 * case does too). */
static uint32_t fold2(uint32_t c)
{
    if (c >= 0xC0 && c <= 0xDE && c != 0xD7) return c + 0x20;
    if ((c >= 0x100 && c <= 0x12F) || (c >= 0x132 && c <= 0x137) ||
        (c >= 0x14A && c <= 0x177)) return c | 1;
    if ((c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17E))
        return (c & 1) ? c + 1 : c;
    if (c >= 0x400 && c <= 0x40F) return c + 0x50;
    if (c >= 0x410 && c <= 0x42F) return c + 0x20;
    if (c == 0x490) return 0x491;   /* Ukrainian ghe with upturn */
    return c;
}

static std::string fold(const char *s)
{
    std::string r;
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        if (*p >= 'A' && *p <= 'Z') {
            r += (char)(*p + 0x20);
        } else if ((*p & 0xE0) == 0xC0 && (p[1] & 0xC0) == 0x80) {
            uint32_t c = fold2(((uint32_t)(*p & 0x1F) << 6) | (p[1] & 0x3F));
            r += (char)(0xC0 | (c >> 6));
            r += (char)(0x80 | (c & 0x3F));
            p++;
        } else {
            r += (char)*p;
        }
    }
    return r;
}

extern "C" bool doc_name_contains(const char *name, const char *part)
{
    return fold(name).find(fold(part)) != std::string::npos;
}

/* ---- Names from the text ---- */

#define NAME_WORDS 4
/* Bytes looked at for the words. */
#define SCAN_MAX (16 * 1024)

/* English articles and prepositions, lower case. */
static const char *const SKIP_WORDS[] = {
    "a", "an", "the",
    "aboard", "about", "above", "across", "after", "against", "along",
    "alongside", "amid", "amidst", "among", "amongst", "around", "as",
    "at", "atop", "before", "behind", "below", "beneath", "beside",
    "besides", "between", "beyond", "by", "despite", "down", "during",
    "except", "for", "from", "in", "inside", "into", "like", "near", "of",
    "off", "on", "onto", "out", "outside", "over", "past", "per", "since",
    "through", "throughout", "till", "to", "toward", "towards", "under",
    "underneath", "until", "unto", "up", "upon", "via", "with", "within",
    "without",
};

static bool skip_word(const std::string &w)
{
    std::string l = fold(w.c_str());
    for (const char *s : SKIP_WORDS)
        if (l == s) return true;
    return false;
}

static bool is_alnum(unsigned char c)
{
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

extern "C" bool doc_name_from_text(const char *a, size_t a_len, const char *b, size_t b_len,
                                   char *out, size_t out_sz)
{
    if (!out || out_sz == 0) return false;
    out[0] = '\0';
    size_t total = a_len + b_len;
    size_t end = total < SCAN_MAX ? total : SCAN_MAX;
    auto at = [&](size_t i) -> unsigned char {
        if (i >= total) return 0;
        return (unsigned char)(i < a_len ? a[i] : b[i - a_len]);
    };
    size_t max = out_sz - 1 < DOC_NAME_FROM_TEXT_MAX ? out_sz - 1 : DOC_NAME_FROM_TEXT_MAX;

    std::string name, word;
    int words = 0;
    /* One step past the end, so that the last word ends too. */
    for (size_t i = 0; i <= end && words < NAME_WORDS; i++) {
        unsigned char c = at(i);
        if (i < end) {
            if (is_alnum(c)) {
                if (word.size() < max) word += (char)c;
                continue;
            }
            if (c == '\'') continue;                  /* don't -> dont */
            if (c == '-' && !word.empty() && is_alnum(at(i + 1))) {
                if (word.size() < max) word += '-';   /* well-known */
                continue;
            }
            if (c >= 0x80) {
                /* Left out, without ending the word -- except the spaces,
                 * dashes, quotes and ellipsis between words: U+00A0,
                 * U+2000..U+206F (not the joiners U+200B..U+200F and the
                 * apostrophes U+2018 / U+2019), U+3000..U+3002. */
                unsigned char c1 = at(i + 1), c2 = at(i + 2);
                bool sep = (c == 0xC2 && c1 == 0xA0) ||
                           (c == 0xE2 && (c1 == 0x80 || (c1 == 0x81 && c2 <= 0xAF)) &&
                            !(c1 == 0x80 && ((c2 >= 0x8B && c2 <= 0x8F) ||
                                             c2 == 0x98 || c2 == 0x99))) ||
                           (c == 0xE3 && c1 == 0x80 && c2 <= 0x82);
                if (!sep) continue;
            }
        } else if (end < total) {
            break;   /* the scan stopped inside the text: maybe half a word */
        }
        while (!word.empty() && word.back() == '-') word.pop_back();
        if (!word.empty() && !skip_word(word)) {
            if (!name.empty() && name.size() + 1 + word.size() > max) break;
            if (!name.empty()) name += '_';
            name += word;
            words++;
        }
        word.clear();
    }
    memcpy(out, name.c_str(), name.size() + 1);
    return !name.empty();
}
