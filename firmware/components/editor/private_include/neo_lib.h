#pragma once

/* A library of Hugh Howey's NEO editor (github.com/hughhowey/neo) in a
 * NEO project folder (projects.h), as NEO keeps it:
 *
 *   library.json                 shelves: [{ name, bookIds: [...] }], ...
 *   book-<slug>-<time>-<rand>/   one folder per book:
 *     book.json                  title, chapterOrder, chapterTitles,
 *                                chapterKinds, restartNumbering, ...
 *     chapters/<chapter id>.html one file per chapter (neo_html.h)
 *     darlings.json              passages cut from the book
 *     notes.html, outline.html, stickies.json, ...
 *
 * Every function reads and writes the files directly; JSON is changed
 * only where needed and written the way NEO writes it (neo_json.h).
 * Errors come back as esp_err_t plus, where a user would want to know
 * why, a short reason in *why (a static string). */

#include <stddef.h>
#include <stdbool.h>
#include <esp_err.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NEO_ID_MAX 96

typedef struct {
    char  id[NEO_ID_MAX];      /* the book's folder name */
    char *title;
} neo_book_ref_t;

typedef struct {
    char           *name;      /* NULL: books on no shelf */
    neo_book_ref_t *books;
    int             nbooks;
} neo_shelf_t;

typedef struct {
    neo_shelf_t *shelves;
    int          nshelves;
} neo_library_t;

/* ESP_ERR_NOT_FOUND when the folder has no library.json yet (the user
 * has not synced the library); ESP_ERR_INVALID_RESPONSE when it cannot
 * be read as one. */
esp_err_t neo_library_load(const char *dir, neo_library_t *lib, const char **why);
void neo_library_free(neo_library_t *lib);

/* The library's writing language (library.json spellLanguage, a tag
 * such as "en" or "pt-PT"); "" when it names none. */
void neo_library_language(const char *dir, char *out, size_t out_sz);

typedef struct {
    char  id[NEO_ID_MAX];      /* the chapter file's name without .html */
    char *name;                /* as NEO names it: "Chapter 3 - Title", "Prologue", ... */
    char *title;               /* book.json chapterTitles, "" when none */
    const char *kind;          /* one of neo_chapter_kinds[] */
    bool  missing;             /* listed, but its file is not on the card */
} neo_chapter_t;

typedef struct {
    char           id[NEO_ID_MAX];
    char          *title;
    neo_chapter_t *chapters;
    int            nchapters;
    int            ndarlings;
    int            adopted;    /* chapter files added to the order by the load */
} neo_book_t;

/* Load a book. Chapter files with text that book.json does not list
 * (nor names as removed) -- a chapter whose listing was lost in a sync
 * conflict, or a "<id>.draftling-conflict.html" copy -- are added to
 * the order (after the chapter they copy, else at the end) and
 * book.json is written. */
esp_err_t neo_book_load(const char *dir, const char *book_id, neo_book_t *b, const char **why);
void neo_book_free(neo_book_t *b);

/* "<dir>/<book>/chapters/<chapter>.html" */
bool neo_chapter_path(const char *dir, const char *book_id, const char *chapter_id,
                      char *out, size_t out_sz);

/* A new book as NEO makes one, put at the end of shelf `shelf` (an
 * index into library.json's shelves; -1 or no shelf: the first one,
 * made when there is none). Its id goes to out. */
esp_err_t neo_book_create(const char *dir, const char *title, int shelf, char *out, size_t out_sz,
                          const char **why);

/* NEO's kinds of book.json entries ("chapter", "part", "prologue",
 * ...), NEO's order, and the names it shows for them. */
extern const char *const neo_chapter_kinds[];
extern const char *const neo_chapter_kind_names[];
#define NEO_CHAPTER_KINDS 11

/* A new entry of the given kind (NULL: "chapter") inserted after index
 * `after` (-1: at the start; past the end: at the end), its file holding
 * html (NULL or "": an empty paragraph). Its id goes to out. */
esp_err_t neo_chapter_create(const char *dir, const char *book_id, int after, const char *kind,
                             const char *html, char *out, size_t out_sz, const char **why);

/* Change an entry's kind (book.json chapterKinds). */
esp_err_t neo_chapter_set_kind(const char *dir, const char *book_id, const char *chapter_id,
                               const char *kind, const char **why);

/* Set a chapter's title (book.json chapterTitles; "" removes it). */
esp_err_t neo_chapter_set_title(const char *dir, const char *book_id, const char *chapter_id,
                                const char *title, const char **why);

/* ---- darlings ---- */

typedef struct {
    char *id;
    char *label;               /* the chapter it was cut from, as NEO named it */
    char *text;
    char *date;                /* ISO 8601, may be NULL */
} neo_darling_t;

/* The book's darlings, newest first. */
esp_err_t neo_darlings_load(const char *dir, const char *book_id, neo_darling_t **out, int *n,
                            const char **why);
void neo_darlings_free(neo_darling_t *d, int n);

/* Add a darling cut from chapter_id: html (NEO markup), text (its plain
 * text), the plain text of the chapter before and after the cut (NEO
 * keeps the 60 characters next to the cut to find the spot again). */
esp_err_t neo_darling_add(const char *dir, const char *book_id, const char *chapter_id,
                          const char *label, const char *html, const char *text,
                          const char *plain_before, const char *plain_after, const char **why);

/* Delete a darling for good. */
esp_err_t neo_darling_remove(const char *dir, const char *book_id, const char *id, const char **why);

/* Put a darling back where it was cut, found by the text around the cut,
 * or else at the end of its chapter (or the last chapter), and remove it
 * from the darlings. The chapter file is written; its path goes to
 * chapter_path. *at_spot tells whether the spot was found. */
esp_err_t neo_darling_restore(const char *dir, const char *book_id, const char *id,
                              char *chapter_path, size_t path_sz, bool *at_spot, const char **why);

#ifdef __cplusplus
}
#endif
