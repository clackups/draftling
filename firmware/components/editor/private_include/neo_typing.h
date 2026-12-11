#pragma once

/* NEO's typing aids, as its editor applies them while one types in a
 * chapter (app/typing-rules.js of github.com/hughhowey/neo): dialogue
 * dashes, capitals at the start of a sentence (and English "i"), -- as
 * a dash, ... as an ellipsis, French spaces before ; : ! ? and
 * typographic quotation marks in the style of the book's language.
 *
 * Plain text in, plain text out: no editor or ESP-IDF calls, so the
 * rules can be tested on a host. */

#include <stddef.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    size_t del;          /* bytes at the end of `before` to replace */
    char   out[64];      /* what goes in their place, the key included */
} neo_typed_t;

/* No capitals (a poetry paragraph, as in NEO). */
#define NEO_TYPE_NO_CAPS 0x01

/* A key typed in a paragraph. before: the paragraph's text before the
 * cursor (UTF-8, as NEO sees it: no markup); key: the character typed
 * (one code point, UTF-8), or "" for Enter; lang: the book's writing
 * language (library.json spellLanguage; NULL or "" for English);
 * chapter: the chapter's text (for the quotation marks a book already
 * uses; may be NULL). True when the text changes: r->del bytes of
 * `before` are replaced with r->out. False: the key goes in as it is. */
bool neo_typing_rule(const char *before, size_t n, const char *key, const char *lang,
                     const char *chapter, size_t clen, unsigned flags, neo_typed_t *r);

#ifdef __cplusplus
}
#endif
