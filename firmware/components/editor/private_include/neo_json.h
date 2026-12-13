#pragma once

/* A small JSON document model for NEO's library.json, book.json and
 * darlings.json (see neo_lib.cpp). Objects keep their keys in order and
 * numbers keep their text, so a file read and written back changes only
 * where it was changed. nj_dump() writes what NEO's
 * JSON.stringify(value, null, 2) writes: two-space indent, raw UTF-8,
 * control characters escaped. */

#include <stddef.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { NJ_NULL, NJ_BOOL, NJ_NUM, NJ_STR, NJ_ARR, NJ_OBJ } nj_type_t;

typedef struct nj_s {
    nj_type_t     t;
    bool          b;        /* NJ_BOOL */
    char         *s;        /* NJ_STR: the string (UTF-8); NJ_NUM: its text */
    int           n, cap;   /* NJ_ARR / NJ_OBJ: members */
    struct nj_s **kids;
    char        **keys;     /* NJ_OBJ only */
} nj_t;

/* NULL when text is not one JSON value (or out of memory, or nested
 * deeper than 64 levels). */
nj_t *nj_parse(const char *text, size_t len);
/* malloc'd, NUL-terminated; NULL when out of memory. */
char *nj_dump(const nj_t *v, size_t *out_len);
void  nj_free(nj_t *v);

nj_t *nj_new(nj_type_t t);
nj_t *nj_new_str(const char *s);
nj_t *nj_new_int(long long v);

/* Object member, or NULL. */
nj_t *nj_get(const nj_t *obj, const char *key);
/* The string of an NJ_STR (NULL otherwise, or when v is NULL). */
const char *nj_str(const nj_t *v);
/* Set (replace or append) an object member; takes val, frees it on
 * failure. False when obj is not an object or out of memory. */
bool nj_set(nj_t *obj, const char *key, nj_t *val);
/* Insert into an array at idx (clamped to 0..n); takes val, frees it on
 * failure. */
bool nj_insert(nj_t *arr, int idx, nj_t *val);
/* Remove and free member idx of an array or object. */
void nj_remove(nj_t *v, int idx);
/* Index of the string s in an array of strings, -1 when absent. */
int nj_find_str(const nj_t *arr, const char *s);

#ifdef __cplusplus
}
#endif
