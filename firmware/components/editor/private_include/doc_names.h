#pragma once

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* True when name (UTF-8) contains part, ignoring case: ASCII, accented
 * Latin and Cyrillic letters. An empty part is in every name. */
bool doc_name_contains(const char *name, const char *part);

/* Longest base name doc_name_from_text() makes. */
#define DOC_NAME_FROM_TEXT_MAX 40

/* A file name (without extension) made of the first four words of a
 * document, joined with "_". English articles and prepositions are left
 * out, and so are non-ASCII characters (a word of nothing else is no
 * word). The text comes in two parts, as editor_doc_text_parts() gives
 * it; only its beginning is read. Returns false, with out empty, when
 * there is no usable word. */
bool doc_name_from_text(const char *a, size_t a_len, const char *b, size_t b_len,
                        char *out, size_t out_sz);

#ifdef __cplusplus
}
#endif
