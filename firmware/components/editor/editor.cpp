#include <cstdio>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <cassert>
#include <strings.h>
#include <unistd.h>
#include <esp_log.h>
#include <esp_heap_caps.h>

#include "editor.h"
#include "sd_card.h"
#include "epub.h"
#include "projects.h"

static const char *TAG = "Editor";
static size_t neo_html_to_text(char *buf, size_t len);
static esp_err_t neo_write_html_file(const char *path, const char *a, size_t alen,
                                     const char *b, size_t blen);

/* ---- Per-document state ----
 *
 * Everything that used to be a file-scope global now lives in an
 * editor_doc_t so the engine can hold several open documents at once
 * (one per editor pane). A small fixed pool of these is kept in s_docs[]
 * and the public API operates on whichever one s_active points at.
 *
 * The clipboard is intentionally NOT part of this struct: it is a single
 * system clipboard shared across every document (see s_clipboard below).
 */
/* ---- Undo history ----
 * Every edit of the text is recorded as primitive operations: an
 * insertion (the inserted bytes, for redo) or a deletion (the deleted
 * bytes, for undo), at a logical byte offset. Operations are grouped
 * into actions -- what one Ctrl+Z takes back: a run of typing, a run of
 * Backspace or Delete, a paste, a cut, a replacement. Each document
 * keeps its last UNDO_MAX_ACTIONS actions (applied ones followed by
 * redoable ones) within UNDO_MAX_BYTES of saved text; an action that
 * does not fit clears the history instead. Replacing the whole text
 * (open, new, close, discard, reload) clears it too. */
#define UNDO_MAX_ACTIONS 10
#define UNDO_MAX_BYTES   (512u * 1024u)

typedef struct {
    bool   ins;           /* true: insertion, false: deletion */
    size_t pos;           /* logical byte offset */
    size_t len;
    char  *data;          /* the inserted / deleted bytes, inside mem */
    char  *mem;           /* the allocation (PSRAM); room before data
                           * takes a Backspace run's bytes */
    size_t cap;           /* size of mem */
} undo_op_t;

/* What an action was, for merging the next operation into it. */
typedef enum {
    UNDO_K_TYPE,          /* typing (insertions, input-method rewrites) */
    UNDO_K_BACK,          /* Backspace run */
    UNDO_K_FWD,           /* Delete run */
    UNDO_K_SEL,           /* a selection deleted (typing may follow) */
    UNDO_K_OTHER,         /* paste, cut, replace: never merged */
} undo_kind_t;

typedef struct {
    undo_op_t *ops;
    int    nops, cap_ops;
    undo_kind_t kind;
    size_t cur_before;    /* cursor and selection anchor before the action */
    int    anchor_before;
    size_t cur_after;     /* cursor after it */
    uint32_t state;       /* state id of the text after the action */
} undo_action_t;

struct editor_doc_s {
    bool   in_use;        /* slot is allocated */
    int    refcount;      /* number of panes referencing this doc */

    char  *buf;           /* gap buffer (NULL until first use) */
    size_t gap_start;     /* gap start == cursor position */
    size_t gap_end;
    size_t buf_size;      /* allocated size of buf */
    /* editor_get_line() copies a line that the gap splits (only ever
     * the cursor line) here; every other line is returned in place. */
    char  *line_buf;
    size_t line_buf_cap;
    /* Cursor saved by editor_text_begin(), restored by _end(). */
    size_t text_cursor;

    char   path[256];     /* backing file path, "" when untitled */
    bool   modified;
    editor_doc_format_t format; /* Markdown, Fountain or plain text */
    int    scroll_line;
    int    sel_anchor;    /* logical byte offset, -1 = no selection */

    /* Newlines before the gap (= the cursor line) and in the whole
     * document, kept up to date by every gap move and edit, so the
     * line count and the cursor line cost nothing to read. */
    int    nl_before;
    int    nl_total;
    /* Line-lookup cache used by editor_get_line(): line line_cache_num
     * starts at byte line_cache_offset. Dropped by an edit before that
     * offset. -1 = empty. */
    int    line_cache_num;
    size_t line_cache_offset;
    /* Lowest byte offset changed since editor_change_mark_reset(i);
     * SIZE_MAX = unchanged. Lets the UI keep per-pane caches. */
    size_t change_mark[EDITOR_CHANGE_MARKS];
    /* epoch: changes whenever the whole text is replaced (open, new,
     * close, discard, reload); gen: bumped by every change. See
     * editor_doc_epoch() / editor_doc_generation(). */
    uint32_t epoch;
    uint32_t gen;

    /* An EPUB book (editor_open_file() on a .epub): the text is the
     * Markdown of one chapter, read only -- every edit is refused and
     * nothing is saved but the reading position. NULL otherwise. */
    epub_book_t *book;
    int    chapter;

    /* Cursor and scroll line when the file was last saved (the
     * sidecar's saved_cursor= / saved_scroll=), -1 = not known. */
    long   saved_cursor;
    long   saved_scroll;

    /* Undo history: undo[0 .. undo_pos) applied, oldest first, and
     * undo[undo_pos .. undo_n) undone (redoable). undo_open: the last
     * applied action may take more operations; undo_expect: where the
     * cursor was left by its last operation (a move ends the action).
     * The text's state is undo[undo_pos - 1].state, or undo_base when
     * nothing is applied; it matches the saved file when it equals
     * undo_saved (0 = never: ids start at 1). */
    undo_action_t undo[UNDO_MAX_ACTIONS];
    int    undo_n, undo_pos;
    bool   undo_open;
    size_t undo_expect;
    int    undo_group;    /* editor_undo_group_begin() depth */
    bool   undo_skip;     /* the group's action did not fit: record nothing */
    bool   undo_rec;      /* the edit in progress is being recorded */
    size_t undo_bytes;
    uint32_t undo_base, undo_saved;
};

/* Maximum number of simultaneously open documents. Two is enough for the
 * side-by-side editor panes; bump this if more panes are ever added. */
#define EDITOR_MAX_DOCS 2

static editor_doc_t  s_docs[EDITOR_MAX_DOCS];
static editor_doc_t *s_active = NULL;   /* the document the public API acts on */

/* Per-document buffer size, computed once from free PSRAM in
 * editor_init() and reused for every pool slot's lazy allocation. */
static size_t s_doc_buf_size = 0;

/* The rest of this file was written against file-scope globals named
 * s_buf, s_gap_start, ... Rather than thread an editor_doc_t* through
 * dozens of small helpers, alias each former global to the matching
 * field of the active document. Every existing function body is then
 * unchanged and automatically operates on s_active. */
#define s_buf               (s_active->buf)
#define s_gap_start         (s_active->gap_start)
#define s_gap_end           (s_active->gap_end)
#define s_buf_size          (s_active->buf_size)
#define s_path              (s_active->path)
#define s_modified          (s_active->modified)
#define s_format            (s_active->format)
#define s_scroll_line       (s_active->scroll_line)
#define s_sel_anchor        (s_active->sel_anchor)
#define s_nl_before         (s_active->nl_before)
#define s_nl_total          (s_active->nl_total)
#define s_line_cache_num    (s_active->line_cache_num)
#define s_line_cache_offset (s_active->line_cache_offset)

/* Why the last book or chapter could not be opened (static text). */
static const char *s_book_error = NULL;

/* Shared system clipboard (not per-document). */
static char  *s_clipboard  = NULL;
static size_t s_clip_len   = 0;
/* A selection too large for a PSRAM block is kept in this hidden file
 * instead (s_clip_in_file); paste reads it straight into the gap. */
static bool   s_clip_in_file = false;
#ifndef CLIPBOARD_FILE
#define CLIPBOARD_FILE "/sdcard/.clipboard"
#endif

/* EPUB books and NEO Darlings are read-only. */
#define READ_ONLY()  (s_active && (s_active->book || s_active->format == EDITOR_DOC_NEO_DARLINGS))
static void move_gap_to(size_t pos);

/* Content length (excluding gap) */
static inline size_t content_len(void) { return s_buf_size - (s_gap_end - s_gap_start); }

/* Largest document the active slot may hold: its gap buffer less a
 * 64-byte safety margin and, with the documents in internal flash
 * (CONFIG_DRAFTLING_STORAGE_FLASH), storage_doc_limit(). */
static size_t storage_doc_limit(void);
static size_t doc_capacity(void)
{
    size_t cap = s_buf_size - 64;
    size_t lim = storage_doc_limit();
    return (lim && lim < cap) ? lim : cap;
}

/* Character at logical position p (0..content_len-1) */
static inline char char_at(size_t p)
{
    return (p < s_gap_start) ? s_buf[p] : s_buf[p + (s_gap_end - s_gap_start)];
}

static int count_nl(const char *p, size_t n)
{
    int c = 0;
    const char *end = p + n;
    while (p < end) {
        p = (const char *)memchr(p, '\n', (size_t)(end - p));
        if (!p) break;
        c++;
        p++;
    }
    return c;
}

/* The whole document was replaced (open, new, close, discard): drop
 * every cache and recount the newlines. */
static uint32_t s_epoch_counter = 0;

static void undo_clear(editor_doc_t *d);

static void doc_invalidate_caches(editor_doc_t *d)
{
    undo_clear(d);
    d->epoch = ++s_epoch_counter;
    d->gen++;
    d->line_cache_num    = -1;
    d->line_cache_offset = 0;
    for (int i = 0; i < EDITOR_CHANGE_MARKS; i++) d->change_mark[i] = 0;
    if (d->buf) {
        d->nl_before = count_nl(d->buf, d->gap_start);
        d->nl_total  = d->nl_before +
                       count_nl(d->buf + d->gap_end, d->buf_size - d->gap_end);
    } else {
        d->nl_before = d->nl_total = 0;
    }
}

static void invalidate_caches(void)
{
    doc_invalidate_caches(s_active);
}

/* The text changed at logical byte offset pos and after it; everything
 * before pos is untouched. The newline counters are updated by the
 * caller. */
static void content_changed(size_t pos)
{
    if (s_line_cache_num >= 0 && s_line_cache_offset > pos) {
        s_line_cache_num = -1;
        s_line_cache_offset = 0;
    }
    for (int i = 0; i < EDITOR_CHANGE_MARKS; i++) {
        if (s_active->change_mark[i] > pos) s_active->change_mark[i] = pos;
    }
    s_active->gen++;
    s_modified = true;
}

/* Drop the bytes between the new and the old gap start / end, keeping
 * the newline counters in step. */
static void remove_before_gap(size_t new_start)
{
    int n = count_nl(s_buf + new_start, s_gap_start - new_start);
    s_nl_before -= n;
    s_nl_total  -= n;
    s_gap_start = new_start;
}

static void remove_after_gap(size_t new_end)
{
    s_nl_total -= count_nl(s_buf + s_gap_end, new_end - s_gap_end);
    s_gap_end = new_end;
}

/* Copy text into the gap at the cursor. The caller checked the size. */
static void insert_at_gap(const char *text, size_t len)
{
    memcpy(s_buf + s_gap_start, text, len);
    int n = count_nl(text, len);
    s_nl_before += n;
    s_nl_total  += n;
    s_gap_start += len;
}

/* ---- Undo history (see undo_op_t) ---- */

static void copy_range(size_t from, size_t to, char *dst);
static uint32_t s_undo_ids = 0;      /* state ids, shared by all documents */
static bool s_undo_applying = false; /* undo / redo is editing: do not record */

static void undo_free_action(editor_doc_t *d, undo_action_t *a)
{
    for (int i = 0; i < a->nops; i++) {
        d->undo_bytes -= a->ops[i].cap;
        free(a->ops[i].mem);
    }
    free(a->ops);
    memset(a, 0, sizeof(*a));
}

static uint32_t undo_state(const editor_doc_t *d)
{
    return d->undo_pos > 0 ? d->undo[d->undo_pos - 1].state : d->undo_base;
}

/* Forget the history. The current text becomes the base state; it is
 * the saved one if the document is unmodified. */
static void undo_clear(editor_doc_t *d)
{
    for (int i = 0; i < d->undo_n; i++) undo_free_action(d, &d->undo[i]);
    d->undo_n = d->undo_pos = 0;
    d->undo_open = false;
    d->undo_rec = false;
    d->undo_bytes = 0;
    d->undo_base = ++s_undo_ids;
    d->undo_saved = d->modified ? 0 : d->undo_base;
}

/* Drop the oldest action; its state becomes the base. */
static void undo_drop_oldest(editor_doc_t *d)
{
    d->undo_base = d->undo[0].state;
    undo_free_action(d, &d->undo[0]);
    memmove(&d->undo[0], &d->undo[1], (size_t)(d->undo_n - 1) * sizeof(d->undo[0]));
    memset(&d->undo[d->undo_n - 1], 0, sizeof(d->undo[0]));
    d->undo_n--;
    d->undo_pos--;
}

static bool undo_recording(void)
{
    return s_active && !s_undo_applying && !s_active->book && !s_active->undo_skip;
}

/* The action the edit in progress is recorded into, or NULL. Looked up
 * each time: dropping the oldest action moves the others. */
static undo_action_t *undo_cur(void)
{
    editor_doc_t *d = s_active;
    return (d && d->undo_rec && d->undo_pos > 0) ? &d->undo[d->undo_pos - 1] : NULL;
}

/* Called before an edit of the given kind at the cursor: merge it into
 * the open action or start a new one; undo_rec_*() then record into it
 * and undo_end() finishes. starts_line: the edit inserts a line break
 * first (a line break ends a typing run). */
static void undo_begin(undo_kind_t kind, bool starts_line)
{
    if (!undo_recording()) return;
    editor_doc_t *d = s_active;
    if (d->undo_open && d->undo_pos > 0) {
        undo_action_t *a = &d->undo[d->undo_pos - 1];
        bool merge;
        if (d->undo_group > 0) {
            merge = true;
        } else {
            bool compat = (kind == UNDO_K_TYPE && (a->kind == UNDO_K_TYPE || a->kind == UNDO_K_SEL)) ||
                          (kind == UNDO_K_BACK && a->kind == UNDO_K_BACK) ||
                          (kind == UNDO_K_FWD  && a->kind == UNDO_K_FWD);
            merge = compat && s_gap_start == d->undo_expect &&
                    !(starts_line && a->kind == UNDO_K_TYPE);
        }
        if (merge) {
            if (kind == UNDO_K_TYPE && a->kind == UNDO_K_SEL) a->kind = UNDO_K_TYPE;
            d->undo_rec = true;
            return;
        }
    }
    /* A new action: the undone ones can no longer be redone. */
    while (d->undo_n > d->undo_pos) undo_free_action(d, &d->undo[--d->undo_n]);
    if (d->undo_n == UNDO_MAX_ACTIONS) undo_drop_oldest(d);
    undo_action_t *a = &d->undo[d->undo_n++];
    d->undo_pos = d->undo_n;
    memset(a, 0, sizeof(*a));
    a->kind = kind;
    a->cur_before = s_gap_start;
    a->anchor_before = s_sel_anchor;
    a->state = ++s_undo_ids;
    d->undo_open = true;
    d->undo_rec = true;
}

/* The action could not be recorded (no memory, too large): forget the
 * whole history, since what is left could no longer be replayed. In a
 * group the rest of it is not recorded either. */
static void undo_fail(void)
{
    editor_doc_t *d = s_active;
    ESP_LOGW(TAG, "Edit too large for the undo history; history cleared");
    bool mod = d->modified;
    d->modified = true;       /* the text differs from any state kept */
    undo_clear(d);
    d->modified = mod;
    d->undo_rec = false;
    if (d->undo_group > 0) d->undo_skip = true;
}

/* Room for more bytes in the history: drop older actions first. */
static bool undo_reserve(editor_doc_t *d, size_t more)
{
    if (more > UNDO_MAX_BYTES) return false;
    while (d->undo_bytes + more > UNDO_MAX_BYTES && d->undo_pos > 1) undo_drop_oldest(d);
    return d->undo_bytes + more <= UNDO_MAX_BYTES;
}

/* Make room in an operation's buffer for more bytes: after its data,
 * or before it (front, a Backspace run). The buffer grows by doubling,
 * so a long run costs amortised constant time per key; a new operation
 * gets exactly its size (a paste, a deleted selection), and so does a
 * growth the budget has no room to double for. */
static bool undo_op_grow(editor_doc_t *d, undo_op_t *op, size_t more, bool front)
{
    size_t head = op->mem ? (size_t)(op->data - op->mem) : 0;
    size_t tail = op->cap - head - op->len;
    if (front ? head >= more : tail >= more) return true;
    size_t need = op->len + more;
    size_t cap = need;
    if (op->cap) {
        cap = op->cap * 2;
        while (cap < need) cap *= 2;
    } else if (cap < 16) {
        cap = 16;
    }
    if (!undo_reserve(d, cap - op->cap)) {
        cap = need;
        if (!undo_reserve(d, cap > op->cap ? cap - op->cap : 0)) return false;
    }
    char *p;
    size_t at;
    if (front) {
        /* The data goes to the end of the new buffer: the room is in
         * front of it. */
        p = (char *)heap_caps_malloc(cap, MALLOC_CAP_SPIRAM);
        if (!p) return false;
        at = cap - op->len;
        if (op->len) memcpy(p + at, op->data, op->len);
        free(op->mem);
    } else {
        if (head) {               /* front room no longer needed */
            memmove(op->mem, op->data, op->len);
            if (op->cap >= need) { op->data = op->mem; return true; }
        }
        p = (char *)heap_caps_realloc(op->mem, cap, MALLOC_CAP_SPIRAM);
        if (!p) { op->data = op->mem; return false; }
        at = 0;
    }
    d->undo_bytes += cap - op->cap;
    op->mem = p;
    op->data = p + at;
    op->cap = cap;
    return true;
}

static undo_op_t *undo_new_op(undo_action_t *a, bool ins, size_t pos)
{
    if (a->nops == a->cap_ops) {
        int cap = a->cap_ops ? a->cap_ops * 2 : 2;
        undo_op_t *p = (undo_op_t *)heap_caps_realloc(a->ops, (size_t)cap * sizeof(undo_op_t),
                                                      MALLOC_CAP_SPIRAM);
        if (!p) return NULL;
        a->ops = p;
        a->cap_ops = cap;
    }
    undo_op_t *op = &a->ops[a->nops++];
    memset(op, 0, sizeof(*op));
    op->ins = ins;
    op->pos = pos;
    return op;
}

/* Record len bytes at logical offset pos, about to be deleted (they
 * are still in the buffer). */
static void undo_rec_del(size_t pos, size_t len)
{
    undo_action_t *a = undo_cur();
    if (!a || len == 0) return;
    editor_doc_t *d = s_active;
    undo_op_t *last = a->nops ? &a->ops[a->nops - 1] : NULL;
    /* Deleting the end of what this action just inserted (an input
     * method rewriting its syllable): shorten the insertion. */
    if (last && last->ins && pos >= last->pos && pos + len == last->pos + last->len) {
        last->len -= len;
        if (last->len == 0) {
            d->undo_bytes -= last->cap;
            free(last->mem);
            a->nops--;
        }
        return;
    }
    if (last && !last->ins && pos + len == last->pos) {
        /* Backspace: the new bytes go in front. */
        if (!undo_op_grow(d, last, len, true)) { undo_fail(); return; }
        last->data -= len;
        copy_range(pos, pos + len, last->data);
        last->len += len;
        last->pos = pos;
        return;
    }
    if (last && !last->ins && pos == last->pos) {
        /* Delete: the new bytes go after. */
        if (!undo_op_grow(d, last, len, false)) { undo_fail(); return; }
        copy_range(pos, pos + len, last->data + last->len);
        last->len += len;
        return;
    }
    undo_op_t *op = undo_new_op(a, false, pos);
    if (!op || !undo_op_grow(d, op, len, false)) { undo_fail(); return; }
    copy_range(pos, pos + len, op->data);
    op->len = len;
}

/* Record len bytes inserted at logical offset pos (already in the
 * buffer, before the gap). */
static void undo_rec_ins(size_t pos, size_t len)
{
    undo_action_t *a = undo_cur();
    if (!a || len == 0) return;
    editor_doc_t *d = s_active;
    undo_op_t *last = a->nops ? &a->ops[a->nops - 1] : NULL;
    if (!(last && last->ins && last->pos + last->len == pos)) {
        last = undo_new_op(a, true, pos);
        if (!last) { undo_fail(); return; }
    }
    if (!undo_op_grow(d, last, len, false)) { undo_fail(); return; }
    memcpy(last->data + last->len, s_buf + pos, len);   /* pos + len <= gap start */
    last->len += len;
}

/* After an edit: where the cursor is now. */
static void undo_end(void)
{
    undo_action_t *a = undo_cur();
    if (!a) return;
    s_active->undo_rec = false;
    if (a->nops == 0) {
        /* Nothing left to take back (an input method removed what it
         * had typed): drop the action. */
        undo_free_action(s_active, a);
        s_active->undo_n--;
        s_active->undo_pos--;
        s_active->undo_open = false;
        return;
    }
    a->cur_after = s_gap_start;
    s_active->undo_expect = s_gap_start;
    if (a->kind == UNDO_K_OTHER && s_active->undo_group == 0) s_active->undo_open = false;
}

/* ---- Document pool management ---- */

/* Reset a document slot to an empty, untitled buffer. The slot's
 * buffers must already be allocated (doc_ensure_buffers). */
/* Close the document's book, if it has one. Callers replacing a book
 * the user was reading save its position first (book_keep_position()). */
static void doc_drop_book(editor_doc_t *d)
{
    epub_close(d->book);
    d->book = NULL;
    d->chapter = 0;
}

static void doc_reset_empty(editor_doc_t *d)
{
    doc_drop_book(d);
    d->gap_start   = 0;
    d->gap_end     = d->buf_size;
    d->path[0]     = '\0';
    d->modified    = false;
    d->format      = EDITOR_DOC_MARKDOWN;
    d->scroll_line = 0;
    d->sel_anchor  = -1;
    d->saved_cursor = d->saved_scroll = -1;
    doc_invalidate_caches(d);
}

/* Compute the per-document gap-buffer size from the PSRAM that is free
 * right now. */
static size_t compute_doc_buf_size(void)
{
    /* ---- Dynamic sizing from free PSRAM ----
     *
     * Above a 2 MB reserve, three quarters of the PSRAM that is still
     * free go to the gap buffer. The rest is for the system that
     * initializes after the editor and for runtime allocations:
     * BLE/Bluedroid (CONFIG_BT_ALLOCATION_FROM_SPIRAM_FIRST), the
     * WiFi/LWIP dynamic pools (CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP),
     * TLS, the LVGL widget heap growth, the clipboard and cursor-line
     * copy, and the Git client: its object data goes through the SD
     * card, so it only needs fixed buffers plus a merge's per-line
     * tables (a merge that does not fit becomes a whole-file conflict).
     * Before the flat text copy was dropped, the gap buffer and the copy
     * took all of it, leaving only the reserve.
     *
     * On a chip with only 2 MB of PSRAM (OnePage Reader, ESP32-C61)
     * the reserve is half of the PSRAM instead; a fixed 2 MB reserve
     * there left only the 64 KB minimum.
     *
     * Min 64 KB keeps editor_open_file() useful on a tight PSRAM. */
    const size_t MIN_BUF = 64  * 1024;
    const size_t ALIGN   = 4 * 1024;
    size_t RUNTIME_RESERVE = 2 * 1024 * 1024;
    size_t total_psram = heap_caps_get_total_size(MALLOC_CAP_SPIRAM);
    if (total_psram / 2 < RUNTIME_RESERVE) RUNTIME_RESERVE = total_psram / 2;

    size_t free_psram = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    size_t usable;
    if (free_psram > RUNTIME_RESERVE) {
        usable = free_psram - RUNTIME_RESERVE;
    } else {
        /* PSRAM is tight: fall back to using half of what is free. The
         * min/max clamp below still guarantees we ask for at least
         * MIN_BUF -- if that allocation fails we abort via assert(),
         * which is the same behaviour as before. */
        usable = free_psram / 2;
    }
    size_t per_buf = usable / 4 * 3;
    per_buf &= ~(ALIGN - 1);
    if (per_buf < MIN_BUF) per_buf = MIN_BUF;
    return per_buf;
}

/* Lazily allocate a slot's gap buffer. The first slot is
 * sized from the PSRAM free at editor_init() time (so a single document
 * keeps the historical maximum size); a second concurrently-opened
 * document is sized from whatever PSRAM remains free when it is first
 * acquired, which is the trade-off called out in the split-screen plan
 * ("two large docs must fit"). Returns false on allocation failure. */
static bool doc_ensure_buffers(editor_doc_t *d)
{
    if (d->buf) return true;
    /* For a second/third document, re-derive the size from the PSRAM
     * that is free now -- the first document and the rest of the system
     * have already taken their share -- but never exceed the primary
     * size so editor_get_max_doc_size() stays an upper bound. */
    size_t sz = s_doc_buf_size;
    size_t now = compute_doc_buf_size();
    if (now < sz) sz = now;
    d->buf = (char *)heap_caps_malloc(sz, MALLOC_CAP_SPIRAM);
    if (!d->buf) return false;
    d->buf_size = sz;
    ESP_LOGI(TAG, "Document buffer allocated (%u KB, PSRAM; %u KB free remaining)",
             (unsigned)(sz / 1024),
             (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
    return true;
}

/* Find an in-use pool slot already bound to path, or NULL. */
static editor_doc_t *doc_find_by_path(const char *path)
{
    if (!path || path[0] == '\0') return NULL;
    for (int i = 0; i < EDITOR_MAX_DOCS; i++) {
        if (s_docs[i].in_use && strcmp(s_docs[i].path, path) == 0)
            return &s_docs[i];
    }
    return NULL;
}

/* Claim a free pool slot, allocate its buffers, and mark it in use.
 * Returns NULL if the pool is full or allocation fails. */
static editor_doc_t *doc_alloc_slot(void)
{
    for (int i = 0; i < EDITOR_MAX_DOCS; i++) {
        if (!s_docs[i].in_use) {
            editor_doc_t *d = &s_docs[i];
            if (!doc_ensure_buffers(d)) return NULL;
            d->in_use   = true;
            d->refcount = 0;
            doc_reset_empty(d);
            return d;
        }
    }
    ESP_LOGW(TAG, "Document pool exhausted (%d slots)", EDITOR_MAX_DOCS);
    return NULL;
}

extern "C" void editor_init(void)
{
    /* Size the per-document buffers exactly once, from the PSRAM free at
     * this point in boot. */
    if (s_doc_buf_size == 0) {
        s_doc_buf_size = compute_doc_buf_size();
        ESP_LOGI(TAG, "Editor initialized (per-doc buffer %u KB; %u KB free PSRAM)",
                 (unsigned)(s_doc_buf_size / 1024),
                 (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
    }

    /* Ensure there is always an active (empty, untitled) document so the
     * rest of the public API and the single-pane UI keep working without
     * any awareness of the pool. Idempotent: a subsequent call (e.g. the
     * file-browser "open" handler used to call editor_init() to reset)
     * just resets the active document back to empty. */
    if (s_active == NULL) {
        editor_doc_t *d = doc_alloc_slot();
        assert(d && "editor_init: failed to allocate primary document");
        d->refcount = 1;
        s_active = d;
    }
    doc_reset_empty(s_active);
}

/* With the documents in internal flash the file system is small (1 to
 * 8 MB, partitions_storage_*.csv), and a document takes far more room
 * than its own size: the atomic save writes a second copy next to it,
 * a Git sync streams the commit's blob, the fetched pack and its
 * response, and a merge's three versions plus the result through
 * scratch files in .git/tmp, and the history keeps every committed
 * version. So a document may take at most 1/N of the volume
 * (CONFIG_DRAFTLING_STORAGE_FLASH_DOC_DIVISOR). The volume size is
 * read once it is mounted (after editor_init()); 0 = no limit yet. */
static size_t storage_doc_limit(void)
{
#if defined(CONFIG_DRAFTLING_STORAGE_FLASH)
    static size_t s_limit = 0;
    if (s_limit == 0 && sd_card_is_internal_flash()) {
        uint64_t total = 0, free_b = 0;
        if (sd_card_get_fs_space(&total, &free_b) == ESP_OK && total > 0) {
            s_limit = (size_t)(total / CONFIG_DRAFTLING_STORAGE_FLASH_DOC_DIVISOR);
            s_limit &= ~(size_t)1023;
            ESP_LOGI(TAG, "Document limit %u KB (1/%d of the %u KB flash storage)",
                     (unsigned)(s_limit / 1024),
                     CONFIG_DRAFTLING_STORAGE_FLASH_DOC_DIVISOR,
                     (unsigned)(total / 1024));
        }
    }
    return s_limit;
#else
    return 0;
#endif
}

extern "C" size_t editor_get_max_doc_size(void)
{
    size_t lim = storage_doc_limit();
    return (lim && lim < s_doc_buf_size) ? lim : s_doc_buf_size;
}

/* ---- Per-file metadata sidecar ----
 *
 * Each opened document gets a tiny key=value text sidecar saved next
 * to it that records the cursor position and visible scroll line so
 * the editor can resume exactly where the user left off. The sidecar
 * file name is derived by prefixing the basename with a dot and
 * appending ".meta" -- e.g. /sdcard/notes.md -> /sdcard/.notes.md.meta.
 *
 * The leading dot keeps the sidecar hidden from sd_card_list_dir()
 * (which already filters dotfiles), and the .meta extension keeps it
 * out of the git_sync commits (which only match documents). The format
 * is line-oriented "key=value" so future metadata fields can be
 * appended without breaking older sidecars.
 */
static void meta_path_for(const char *file_path, char *out, size_t out_sz)
{
    if (!file_path || !out || out_sz == 0) { if (out_sz) out[0] = '\0'; return; }
    const char *slash = strrchr(file_path, '/');
    if (slash) {
        size_t dir_len = (size_t)(slash - file_path) + 1; /* include '/' */
        if (dir_len + 1 + strlen(slash + 1) + 5 + 1 > out_sz) {
            out[0] = '\0';
            return;
        }
        memcpy(out, file_path, dir_len);
        snprintf(out + dir_len, out_sz - dir_len, ".%s.meta", slash + 1);
    } else {
        snprintf(out, out_sz, ".%s.meta", file_path);
    }
}

/* The sidecar's cursor, scroll line, (books) chapter and the cursor /
 * scroll line of the last save; -1 = not there. False when there is no
 * sidecar. */
static bool meta_read(const char *path, long *cursor, long *scroll, long *chapter,
                      long *saved_cursor, long *saved_scroll)
{
    *cursor = *scroll = *chapter = *saved_cursor = *saved_scroll = -1;
    if (!path || path[0] == '\0') return false;
    char meta[320];
    meta_path_for(path, meta, sizeof(meta));
    if (meta[0] == '\0') return false;
    if (!sd_card_file_exists(meta)) return false;

    char *data = NULL;
    size_t len = 0;
    if (sd_card_read_file(meta, &data, &len) != ESP_OK || !data) return false;

    /* Parse line-oriented key=value pairs in-place. */
    size_t i = 0;
    while (i < len) {
        size_t line_start = i;
        while (i < len && data[i] != '\n' && data[i] != '\r') i++;
        size_t line_end = i;
        while (i < len && (data[i] == '\n' || data[i] == '\r')) i++;
        if (line_end == line_start) continue;
        /* Find '=' separator within the line. */
        size_t eq = line_start;
        while (eq < line_end && data[eq] != '=') eq++;
        if (eq >= line_end) continue;
        size_t key_len = eq - line_start;
        const char *val = data + eq + 1;
        size_t val_len = line_end - eq - 1;
        char vbuf[32];
        if (val_len >= sizeof(vbuf)) val_len = sizeof(vbuf) - 1;
        memcpy(vbuf, val, val_len);
        vbuf[val_len] = '\0';
        if (key_len == 6 && memcmp(data + line_start, "cursor", 6) == 0) {
            *cursor = strtol(vbuf, NULL, 10);
        } else if (key_len == 6 && memcmp(data + line_start, "scroll", 6) == 0) {
            *scroll = strtol(vbuf, NULL, 10);
        } else if (key_len == 7 && memcmp(data + line_start, "chapter", 7) == 0) {
            *chapter = strtol(vbuf, NULL, 10);
        } else if (key_len == 12 && memcmp(data + line_start, "saved_cursor", 12) == 0) {
            *saved_cursor = strtol(vbuf, NULL, 10);
        } else if (key_len == 12 && memcmp(data + line_start, "saved_scroll", 12) == 0) {
            *saved_scroll = strtol(vbuf, NULL, 10);
        }
    }
    free(data);
    return true;
}

/* Put the cursor and scroll line where they were (meta_read()),
 * clamped to the document. */
static void apply_position(long cursor, long scroll)
{
    size_t doc_len = content_len();
    if (cursor >= 0) {
        if ((size_t)cursor > doc_len) cursor = (long)doc_len;
        editor_set_cursor((size_t)cursor);
    }
    if (scroll >= 0) {
        /* Clamp against the current document line count in case the
         * file shrank since the sidecar was written (e.g. via a
         * git pull). */
        int lc = editor_get_line_count();
        if (lc <= 0) lc = 1;
        if (scroll > lc - 1) scroll = lc - 1;
        s_scroll_line = (int)scroll;
    }
}

static editor_open_pos_t s_open_pos = EDITOR_OPEN_POS_LAST;

extern "C" void editor_set_open_position(editor_open_pos_t pos) { s_open_pos = pos; }

/* Read the sidecar of a document just opened and put the cursor where
 * editor_set_open_position() says: where it was left (the sidecar's
 * cursor=), where it was when the file was last saved (saved_cursor=;
 * a sidecar from before that key, or none, falls back to cursor=), or
 * at the end of the text. */
static void editor_load_meta(void)
{
    long cursor, scroll, chapter, sc, ss;
    bool have = meta_read(s_path, &cursor, &scroll, &chapter, &sc, &ss);
    s_active->saved_cursor = sc;
    s_active->saved_scroll = ss;
    switch (s_open_pos) {
    case EDITOR_OPEN_POS_END:
        /* Scroll line 0: the UI scrolls the last lines into view. */
        editor_set_cursor(content_len());
        break;
    case EDITOR_OPEN_POS_SAVED:
        if (sc >= 0) { apply_position(sc, ss); break; }
        /* fall through */
    default:
        if (have) apply_position(cursor, scroll);
        break;
    }
}

extern "C" void editor_save_meta(void)
{
    if (s_path[0] == '\0') return;
    char meta[320];
    meta_path_for(s_path, meta, sizeof(meta));
    if (meta[0] == '\0') return;

    char body[128];
    /* A book has no cursor: its position is the top line of the view. */
    size_t top_off = 0, top_len = 0;
    if (s_active->book) editor_get_line_off(s_scroll_line, &top_len, &top_off);
    int n = s_active->book
        ? snprintf(body, sizeof(body), "chapter=%d\ncursor=%zu\nscroll=%d\n",
                   s_active->chapter, top_off, s_scroll_line)
        : snprintf(body, sizeof(body), "cursor=%zu\nscroll=%d\nsaved_cursor=%ld\nsaved_scroll=%ld\n",
                   s_gap_start, s_scroll_line,
                   s_active->saved_cursor, s_active->saved_scroll);
    if (n <= 0) return;
    if ((size_t)n >= sizeof(body)) n = (int)sizeof(body) - 1;
    sd_card_write_file(meta, body, (size_t)n);
}

/* Append one Unicode codepoint as UTF-8 into dst[*dpos..dst_cap).
 * Returns false if the codepoint does not fit. Codepoints in the
 * UTF-16 surrogate range (0xD800..0xDFFF) and codepoints above
 * 0x10FFFF are mapped to U+FFFD so callers do not need to filter. */
static bool append_utf8_cp(char *dst, size_t dst_cap, size_t *dpos, uint32_t cp)
{
    if (cp >= 0xD800 && cp <= 0xDFFF) cp = 0xFFFD;
    if (cp > 0x10FFFF) cp = 0xFFFD;

    size_t need;
    if      (cp < 0x80)    need = 1;
    else if (cp < 0x800)   need = 2;
    else if (cp < 0x10000) need = 3;
    else                   need = 4;

    if (*dpos + need > dst_cap) return false;

    char *p = dst + *dpos;
    switch (need) {
    case 1:
        p[0] = (char)cp;
        break;
    case 2:
        p[0] = (char)(0xC0 | (cp >> 6));
        p[1] = (char)(0x80 | (cp & 0x3F));
        break;
    case 3:
        p[0] = (char)(0xE0 | (cp >> 12));
        p[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        p[2] = (char)(0x80 | (cp & 0x3F));
        break;
    case 4:
        p[0] = (char)(0xF0 | (cp >> 18));
        p[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
        p[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
        p[3] = (char)(0x80 | (cp & 0x3F));
        break;
    }
    *dpos += need;
    return true;
}

/* Reads UTF-16 code units from a file through a small buffer, with
 * one unit of push-back (a high surrogate not followed by a low one). */
typedef struct {
    FILE    *f;
    bool     le;
    uint8_t  buf[1024];
    size_t   pos, have;
    int      pushed;          /* -1 = none */
} u16_reader_t;

static int u16_byte(u16_reader_t *r)
{
    if (r->pos == r->have) {
        r->have = fread(r->buf, 1, sizeof(r->buf), r->f);
        r->pos = 0;
        if (r->have == 0) return -1;
    }
    return r->buf[r->pos++];
}

/* Next code unit, or -1 at the end (an odd trailing byte is dropped). */
static int u16_unit(u16_reader_t *r)
{
    if (r->pushed >= 0) { int u = r->pushed; r->pushed = -1; return u; }
    int a = u16_byte(r);
    if (a < 0) return -1;
    int b = u16_byte(r);
    if (b < 0) return -1;
    return r->le ? (a | (b << 8)) : ((a << 8) | b);
}

/* Transcode the rest of a UTF-16 file (LE or BE) to UTF-8 in dst.
 * Surrogate pairs are decoded; unpaired surrogates become U+FFFD; CR
 * (U+000D) is dropped, since the editor stores LF-only lines. Returns
 * the number of bytes written, or (size_t)-1 if they would not fit. */
static size_t transcode_utf16_file(FILE *f, bool little_endian,
                                   char *dst, size_t dst_cap)
{
    u16_reader_t *r = (u16_reader_t *)malloc(sizeof(u16_reader_t));
    if (!r) return (size_t)-1;
    r->f = f;
    r->le = little_endian;
    r->pos = r->have = 0;
    r->pushed = -1;

    size_t out = 0;
    int u;
    while ((u = u16_unit(r)) >= 0) {
        uint32_t cp;
        if (u >= 0xD800 && u <= 0xDBFF) {
            /* High surrogate -- combine with the following low surrogate. */
            int lo = u16_unit(r);
            if (lo >= 0xDC00 && lo <= 0xDFFF) {
                cp = 0x10000u + ((uint32_t)(u - 0xD800) << 10)
                              + (uint32_t)(lo - 0xDC00);
            } else {
                cp = 0xFFFD;        /* lone high surrogate */
                r->pushed = lo;     /* -1 (end) stays "none" */
            }
        } else if (u >= 0xDC00 && u <= 0xDFFF) {
            cp = 0xFFFD;            /* lone low surrogate */
        } else {
            cp = (uint32_t)u;
        }
        if (cp == 0x000D) continue;
        if (!append_utf8_cp(dst, dst_cap, &out, cp)) { out = (size_t)-1; break; }
    }
    free(r);
    return out;
}

static esp_err_t book_load_chapter(int chapter, bool at_end);

/* The active document's text is about to be replaced: if it is a book,
 * keep the reading position in its sidecar. */
static void book_keep_position(void)
{
    if (READ_ONLY()) editor_save_meta();
}

/* Open the EPUB at path in the active document, at the position saved
 * in its sidecar (else the start of the first chapter). */
static esp_err_t open_book(const char *path)
{
    const char *why = NULL;
    epub_book_t *book = epub_open(path, &why);
    if (!book) {
        s_book_error = why;
        return ESP_FAIL;
    }
    book_keep_position();
    doc_reset_empty(s_active);
    s_active->book = book;
    strncpy(s_path, path, sizeof(s_path) - 1);
    s_path[sizeof(s_path) - 1] = '\0';
    long cursor, scroll, chapter, sc, ss;
    meta_read(path, &cursor, &scroll, &chapter, &sc, &ss);
    if (chapter < 0 || chapter >= epub_chapter_count(book)) {
        chapter = 0;
        cursor = scroll = -1;
    }
    esp_err_t err = book_load_chapter((int)chapter, false);
    if (err != ESP_OK && chapter != 0) {
        cursor = scroll = -1;
        err = book_load_chapter(0, false);
    }
    if (err != ESP_OK) {
        doc_reset_empty(s_active);   /* closes the book */
        return err;
    }
    apply_position(cursor, scroll);
    ESP_LOGI(TAG, "Opened book %s at chapter %ld", path, chapter + 1);
    return ESP_OK;
}

/* Replace the text with a chapter of the active document's book: the
 * cursor at its start, or its end (reading backwards). */
static esp_err_t book_load_chapter(int chapter, bool at_end)
{
    epub_book_t *book = s_active->book;
    if (!book || chapter < 0 || chapter >= epub_chapter_count(book))
        return ESP_ERR_INVALID_ARG;
    /* The whole buffer: the text is never saved, so the flash storage
     * limit of doc_capacity() does not apply. */
    const char *why = NULL;
    long n = epub_chapter_markdown(book, chapter, s_buf, s_buf_size - 64, &why);
    if (n < 0) {
        s_book_error = why;
        s_gap_start = 0;
        s_gap_end = s_buf_size;
        invalidate_caches();
        return ESP_FAIL;
    }
    s_gap_start = (size_t)n;
    s_gap_end   = s_buf_size;
    s_active->chapter = chapter;
    s_modified = false;
    s_format = EDITOR_DOC_MARKDOWN;
    s_scroll_line = 0;
    s_sel_anchor = -1;
    invalidate_caches();
    if (!at_end) move_gap_to(0);
    return ESP_OK;
}

extern "C" esp_err_t editor_open_file(const char *path)
{
    /* The document keeps the path: one that does not fit would be
     * saved back under a truncated, different name. */
    if (strlen(path) >= sizeof(s_path)) {
        ESP_LOGE(TAG, "Open: path too long: %s", path);
        return ESP_ERR_INVALID_SIZE;
    }
    if (editor_path_is_book(path)) return open_book(path);
    /* The document already shows this file (a reload after a Git sync,
     * discarded changes, an upload): keep the cursor and scroll line
     * rather than jumping to the open position. */
    bool reload = !s_active->book && strcmp(s_path, path) == 0;
    size_t keep_cursor = s_gap_start;
    int keep_scroll = s_scroll_line;
    long keep_sc = s_active->saved_cursor, keep_ss = s_active->saved_scroll;
    book_keep_position();   /* before the buffer is overwritten */
    FILE *f = fopen(path, "rb");
    if (!f) { ESP_LOGE(TAG, "Open failed: %s", path); return ESP_ERR_NOT_FOUND; }
    fseek(f, 0, SEEK_END);
    long fsize = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (fsize < 0) { fclose(f); return ESP_FAIL; }

    /* Detect a Unicode BOM. The editor stores text as UTF-8; files
     * saved as UTF-16 (Windows Notepad's "Unicode") are transcoded,
     * otherwise they would render as random Latin-1 bytes. A UTF-8
     * BOM is dropped so it does not show as a stray glyph. */
    uint8_t bom[3] = { 0, 0, 0 };
    size_t nb = fread(bom, 1, 3, f);
    enum { ENC_UTF8, ENC_UTF16LE, ENC_UTF16BE } enc = ENC_UTF8;
    long skip = 0;
    if (nb >= 2 && bom[0] == 0xFF && bom[1] == 0xFE)      { enc = ENC_UTF16LE; skip = 2; }
    else if (nb >= 2 && bom[0] == 0xFE && bom[1] == 0xFF) { enc = ENC_UTF16BE; skip = 2; }
    else if (nb >= 3 && bom[0] == 0xEF && bom[1] == 0xBB && bom[2] == 0xBF) skip = 3;
    fseek(f, skip, SEEK_SET);
    size_t payload = (size_t)(fsize - skip);

    /* Same limit as editing: the buffer less a 64-byte margin. A UTF-16
     * file's UTF-8 size is only known once transcoded. */
    size_t cap = doc_capacity();
    if (enc == ENC_UTF8 && payload > cap) {
        ESP_LOGW(TAG, "Refusing to open %s: %ld bytes > document limit (%u KB)",
                 path, fsize, (unsigned)(cap / 1024));
        fclose(f);
        return ESP_ERR_NO_MEM;
    }

    /* The file is read straight into the gap buffer, with no temporary
     * copy. When the gap can hold it, it goes into the gap, so the
     * current text survives a failure; otherwise the document is
     * emptied first (its text is being replaced anyway) and, should
     * the read fail, left empty and untitled. */
    size_t gap = s_gap_end - s_gap_start;
    size_t need = (enc == ENC_UTF8) ? payload : payload / 2 * 3;
    bool in_gap = gap >= need && gap >= 1;
    char *dst = in_gap ? s_buf + s_gap_start : s_buf;
    size_t room = in_gap ? (gap < cap ? gap : cap) : cap;
    if (!in_gap) {
        s_gap_start = 0;
        s_gap_end = s_buf_size;
        s_active->modified = false;
    }

    size_t written;
    if (enc == ENC_UTF8) {
        written = fread(dst, 1, payload, f) == payload ? payload : (size_t)-1;
    } else {
        written = transcode_utf16_file(f, enc == ENC_UTF16LE, dst, room);
    }
    bool read_error = ferror(f);
    fclose(f);
    if (written == (size_t)-1 || read_error) {
        esp_err_t err = (written == (size_t)-1 && !read_error && enc != ENC_UTF8)
                        ? ESP_ERR_NO_MEM : ESP_FAIL;
        ESP_LOGW(TAG, "Open %s failed (%s)", path,
                 err == ESP_ERR_NO_MEM ? "too large" : "read error");
        if (!in_gap) doc_reset_empty(s_active);
        return err;
    }
    editor_doc_format_t opened_format = EDITOR_DOC_MARKDOWN;
    editor_path_format(path, &opened_format);
    if (opened_format == EDITOR_DOC_NEO_HTML) written = neo_html_to_text(dst, written);
    if (in_gap) memmove(s_buf, dst, written);
    s_gap_start = written;
    s_gap_end   = s_buf_size;
    doc_drop_book(s_active);

    strncpy(s_path, path, sizeof(s_path) - 1);
    s_path[sizeof(s_path) - 1] = '\0';
    s_modified = false;
    s_format = EDITOR_DOC_MARKDOWN;
    editor_path_format(path, &s_format);
    s_scroll_line = 0;
    s_sel_anchor = -1;
    invalidate_caches();

    /* Restore cursor position and scroll line from the metadata
     * sidecar (no-op if the file was never opened before). */
    if (reload) {
        s_active->saved_cursor = keep_sc;
        s_active->saved_scroll = keep_ss;
        apply_position((long)keep_cursor, keep_scroll);
    } else {
        editor_load_meta();
    }

    ESP_LOGI(TAG, "Opened: %s (%ld bytes on disk, %zu stored)",
             path, fsize, s_gap_start);
    return ESP_OK;
}

extern "C" esp_err_t editor_save_file(void)
{
    if (READ_ONLY()) return ESP_ERR_NOT_SUPPORTED;
    if (s_path[0] == '\0') return ESP_ERR_INVALID_STATE;
    esp_err_t ret;
    if (s_format == EDITOR_DOC_NEO_HTML) {
        ret = neo_write_html_file(s_path, s_buf, s_gap_start,
                                  s_buf + s_gap_end, s_buf_size - s_gap_end);
    } else {
        ret = sd_card_write_file_parts(s_path, s_buf, s_gap_start,
                                       s_buf + s_gap_end, s_buf_size - s_gap_end);
    }
    if (ret == ESP_OK) {
        s_modified = false;
        /* This state is the file's; later typing starts a new action. */
        s_active->undo_saved = undo_state(s_active);
        s_active->undo_open = false;
        /* Where a document opens with EDITOR_OPEN_POS_SAVED. */
        s_active->saved_cursor = (long)s_gap_start;
        s_active->saved_scroll = s_scroll_line;
        editor_save_meta();
        ESP_LOGI(TAG, "Saved: %s", s_path);
    }
    else ESP_LOGE(TAG, "Save failed: %s (%s)", s_path, esp_err_to_name(ret));
    return ret;
}

extern "C" esp_err_t editor_save_file_as(const char *path)
{
    if (READ_ONLY()) return ESP_ERR_NOT_SUPPORTED;
    if (strlen(path) >= sizeof(s_path)) {
        ESP_LOGE(TAG, "Save as: path too long: %s", path);
        return ESP_ERR_INVALID_SIZE;
    }
    strncpy(s_path, path, sizeof(s_path) - 1);
    s_path[sizeof(s_path) - 1] = '\0';
    /* The extension picks the format; any other name keeps the mode
     * the document was written in. */
    editor_path_format(path, &s_format);
    return editor_save_file();
}

static bool has_ext(const char *path, size_t n, const char *ext)
{
    size_t el = strlen(ext);
    return n > el && strcasecmp(path + n - el, ext) == 0;
}

static void neo_utf8_put(char *out, size_t *len, uint32_t cp)
{
    if (cp <= 0x7F) out[(*len)++] = (char)cp;
    else if (cp <= 0x7FF) {
        out[(*len)++] = (char)(0xC0 | (cp >> 6));
        out[(*len)++] = (char)(0x80 | (cp & 0x3F));
    } else if (cp <= 0xFFFF && (cp < 0xD800 || cp > 0xDFFF)) {
        out[(*len)++] = (char)(0xE0 | (cp >> 12));
        out[(*len)++] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[(*len)++] = (char)(0x80 | (cp & 0x3F));
    } else if (cp <= 0x10FFFF) {
        out[(*len)++] = (char)(0xF0 | (cp >> 18));
        out[(*len)++] = (char)(0x80 | ((cp >> 12) & 0x3F));
        out[(*len)++] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[(*len)++] = (char)(0x80 | (cp & 0x3F));
    }
}

static bool neo_entity(const char *src, size_t len, size_t at, size_t *used,
                       char *out, size_t *out_len)
{
    if (src[at] != '&') return false;
    size_t end = at + 1;
    while (end < len && end - at <= 12 && src[end] != ';') end++;
    if (end >= len || src[end] != ';') return false;
    size_t n = end - at - 1;
    const char *name = src + at + 1;
    uint32_t cp = 0;
    if (n == 3 && memcmp(name, "amp", 3) == 0) cp = '&';
    else if (n == 2 && memcmp(name, "lt", 2) == 0) cp = '<';
    else if (n == 2 && memcmp(name, "gt", 2) == 0) cp = '>';
    else if (n == 4 && memcmp(name, "quot", 4) == 0) cp = '"';
    else if (n == 4 && memcmp(name, "nbsp", 4) == 0) cp = ' ';
    else if (n > 1 && name[0] == '#') {
        size_t i = 1;
        unsigned base = 10;
        if (i < n && (name[i] == 'x' || name[i] == 'X')) { base = 16; i++; }
        if (i == n) return false;
        for (; i < n; i++) {
            unsigned char c = (unsigned char)name[i];
            unsigned digit;
            if (c >= '0' && c <= '9') digit = c - '0';
            else if (base == 16 && c >= 'a' && c <= 'f') digit = c - 'a' + 10;
            else if (base == 16 && c >= 'A' && c <= 'F') digit = c - 'A' + 10;
            else return false;
            if (digit >= base || cp > (0x10FFFF - digit) / base) return false;
            cp = cp * base + digit;
        }
    } else return false;
    if (cp == 0 || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
        return false;
    neo_utf8_put(out, out_len, cp);
    *used = end - at + 1;
    return true;
}

/* NEO stores paragraphs as HTML; Draftling edits the same plain prose as
 * Markdown lines. Tags and entities only shrink when decoded in place. */
static size_t neo_html_to_text(char *buf, size_t len)
{
    size_t read = 0, write = 0;
    while (read < len) {
        if (buf[read] == '<') {
            size_t end = read + 1;
            while (end < len && buf[end] != '>') end++;
            if (end < len) {
                size_t p = read + 1;
                bool closing = p < end && buf[p] == '/';
                if (closing) p++;
                while (p < end && (buf[p] == ' ' || buf[p] == '\t')) p++;
                size_t name = p;
                while (p < end && ((buf[p] >= 'a' && buf[p] <= 'z') ||
                                   (buf[p] >= 'A' && buf[p] <= 'Z'))) p++;
                size_t n = p - name;
                if (n == 1 && strncasecmp(buf + name, "p", n) == 0) {
                    if (write && buf[write - 1] != '\n') buf[write++] = '\n';
                } else if (n == 2 && strncasecmp(buf + name, "br", n) == 0) {
                    if (!write || buf[write - 1] != '\n') buf[write++] = '\n';
                } else if ((n == 6 && strncasecmp(buf + name, "strong", n) == 0) ||
                           (n == 1 && strncasecmp(buf + name, "b", n) == 0)) {
                    buf[write++] = '*'; buf[write++] = '*';
                } else if ((n == 2 && strncasecmp(buf + name, "em", n) == 0) ||
                           (n == 1 && strncasecmp(buf + name, "i", n) == 0)) {
                    buf[write++] = '*';
                } else if (n == 1 && strncasecmp(buf + name, "u", n) == 0) {
                    buf[write++] = '_'; buf[write++] = '_';
                }
                read = end + 1;
                continue;
            }
        }
        if (buf[read] == '&') {
            size_t used = 0, out_len = write;
            if (neo_entity(buf, len, read, &used, buf, &out_len)) {
                write = out_len;
                read += used;
                continue;
            }
        }
        buf[write++] = buf[read++];
    }
    while (write && buf[write - 1] == '\n') write--;
    return write;
}

typedef struct {
    FILE *file;
    char buf[512];
    size_t used;
    bool failed;
} neo_html_out_t;

static void neo_html_flush(neo_html_out_t *out)
{
    if (!out->failed && out->used &&
        fwrite(out->buf, 1, out->used, out->file) != out->used)
        out->failed = true;
    out->used = 0;
}

static void neo_html_put(neo_html_out_t *out, const char *text, size_t len)
{
    while (len && !out->failed) {
        size_t room = sizeof(out->buf) - out->used;
        if (!room) { neo_html_flush(out); room = sizeof(out->buf); }
        size_t n = len < room ? len : room;
        memcpy(out->buf + out->used, text, n);
        out->used += n;
        text += n;
        len -= n;
    }
}

static void neo_html_char(neo_html_out_t *out, char c)
{
    if (c == '&') neo_html_put(out, "&amp;", 5);
    else if (c == '<') neo_html_put(out, "&lt;", 4);
    else if (c == '>') neo_html_put(out, "&gt;", 4);
    else if (c == '"') neo_html_put(out, "&quot;", 6);
    else neo_html_put(out, &c, 1);
}

static char neo_text_at(const char *a, size_t alen, const char *b, size_t blen,
                        size_t pos)
{
    return pos < alen ? a[pos] : (pos - alen < blen ? b[pos - alen] : '\0');
}

static bool neo_marker_at(const char *a, size_t alen, const char *b, size_t blen,
                          size_t pos, size_t end, const char *marker, size_t mlen)
{
    if (pos + mlen > end) return false;
    for (size_t i = 0; i < mlen; i++)
        if (neo_text_at(a, alen, b, blen, pos + i) != marker[i]) return false;
    return true;
}

static size_t neo_find_marker(const char *a, size_t alen, const char *b, size_t blen,
                              size_t start, size_t end, const char *marker, size_t mlen)
{
    for (size_t i = start; i + mlen <= end; i++) {
        if (neo_marker_at(a, alen, b, blen, i, end, marker, mlen) &&
            (i == 0 || neo_text_at(a, alen, b, blen, i - 1) != '\\'))
            return i;
    }
    return end;
}

static void neo_html_line(neo_html_out_t *out, const char *a, size_t alen,
                          const char *b, size_t blen, size_t start, size_t end)
{
    if (end - start == 3 &&
        neo_marker_at(a, alen, b, blen, start, end, "***", 3)) {
        neo_html_put(out, "<p class=\"scene-break\">***</p>", 30);
        return;
    }
    if (start == end) {
        neo_html_put(out, "<p><br></p>", 11);
        return;
    }
    neo_html_put(out, "<p>", 3);
    size_t pos = start;
    while (pos < end) {
        const char *markers[] = { "**", "~~", "*", "_", "`" };
        const char *open[] = { "<strong>", "<del>", "<em>", "<em>", "<code>" };
        const char *close[] = { "</strong>", "</del>", "</em>", "</em>", "</code>" };
        size_t lengths[] = { 2, 2, 1, 1, 1 };
        bool wrapped = false;
        for (size_t i = 0; i < sizeof(lengths) / sizeof(lengths[0]); i++) {
            size_t ml = lengths[i];
            if (!neo_marker_at(a, alen, b, blen, pos, end, markers[i], ml) ||
                (pos && neo_text_at(a, alen, b, blen, pos - 1) == '\\')) continue;
            size_t match = neo_find_marker(a, alen, b, blen, pos + ml, end,
                                           markers[i], ml);
            if (match == end || match == pos + ml) continue;
            neo_html_put(out, open[i], strlen(open[i]));
            for (size_t j = pos + ml; j < match; j++)
                neo_html_char(out, neo_text_at(a, alen, b, blen, j));
            neo_html_put(out, close[i], strlen(close[i]));
            pos = match + ml;
            wrapped = true;
            break;
        }
        if (!wrapped) neo_html_char(out, neo_text_at(a, alen, b, blen, pos++));
    }
    neo_html_put(out, "</p>", 4);
}

static esp_err_t neo_write_html_file(const char *path, const char *a, size_t alen,
                                     const char *b, size_t blen)
{
    const char *name = strrchr(path, '/');
    char tmp[384];
    int n = name
        ? snprintf(tmp, sizeof(tmp), "%.*s/.%s.dtmp", (int)(name - path), path, name + 1)
        : snprintf(tmp, sizeof(tmp), ".%s.dtmp", path);
    if (n < 0 || (size_t)n >= sizeof(tmp)) return ESP_ERR_INVALID_SIZE;
    FILE *file = fopen(tmp, "wb");
    if (!file) return ESP_FAIL;
    neo_html_out_t out = {};
    out.file = file;
    size_t total = alen + blen;
    if (!total) neo_html_put(&out, "<p><br></p>", 11);
    for (size_t pos = 0; pos < total && !out.failed;) {
        size_t end = pos;
        while (end < total && neo_text_at(a, alen, b, blen, end) != '\n') end++;
        neo_html_line(&out, a, alen, b, blen, pos, end);
        if (end == total) break;
        pos = end + 1;
    }
    neo_html_flush(&out);
    if (!out.failed && (fflush(file) != 0 || fsync(fileno(file)) != 0))
        out.failed = true;
    if (fclose(file) != 0) out.failed = true;
    if (out.failed) {
        unlink(tmp);
        return ESP_FAIL;
    }
    esp_err_t err = sd_card_replace_with(tmp, path);
    if (err != ESP_OK) unlink(tmp);
    return err;
}

extern "C" esp_err_t editor_neo_split_chapter(char *out_path, size_t out_sz)
{
    if (!s_active || !out_path || out_sz == 0 ||
        s_format != EDITOR_DOC_NEO_HTML || !project_is_neo_file(s_path))
        return ESP_ERR_INVALID_STATE;
    const char *chapters = strstr(s_path, "/chapters/");
    const char *name = strrchr(s_path, '/');
    if (!chapters || !name || name != chapters + 9) return ESP_ERR_INVALID_ARG;
    if (out_sz <= (size_t)(name - s_path) + 17) return ESP_ERR_INVALID_SIZE;
    size_t name_len = strlen(name + 1);
    if (name_len <= 5 || strcasecmp(name + 1 + name_len - 5, ".html") != 0)
        return ESP_ERR_INVALID_ARG;
    size_t id_len = name_len - 5;
    char after_id[40];
    if (id_len >= sizeof(after_id)) return ESP_ERR_INVALID_SIZE;
    memcpy(after_id, name + 1, id_len);
    after_id[id_len] = '\0';

    size_t cursor = editor_get_cursor();
    size_t marker_content_end = cursor;
    while (marker_content_end > 0 &&
           editor_char_at(marker_content_end - 1) == '\n')
        marker_content_end--;
    if (marker_content_end < 3 || marker_content_end >= cursor ||
        editor_char_at(marker_content_end - 3) != '*' ||
        editor_char_at(marker_content_end - 2) != '*' ||
        editor_char_at(marker_content_end - 1) != '*' ||
        editor_char_at(marker_content_end) != '\n')
        return ESP_ERR_INVALID_STATE;
    size_t marker_start = marker_content_end - 3;
    if (marker_start > 0 && editor_char_at(marker_start - 1) != '\n')
        return ESP_ERR_INVALID_STATE;

    size_t text_len = 0;
    const char *text = editor_text_begin(&text_len);
    if (cursor > text_len) {
        editor_text_end();
        return ESP_ERR_INVALID_STATE;
    }

    char book[PROJECT_REF_MAX + 1], new_path[384] = "";
    if (!project_of_path(s_path, book, sizeof(book))) {
        editor_text_end();
        return ESP_ERR_INVALID_ARG;
    }
    esp_err_t err = project_neo_create_chapter(book, after_id,
                                                new_path, sizeof(new_path));
    if (err == ESP_OK)
        err = neo_write_html_file(new_path, text + cursor, text_len - cursor,
                                  NULL, 0);
    editor_text_end();
    if (err != ESP_OK) return err;
    if (strlen(new_path) >= out_sz) return ESP_ERR_INVALID_SIZE;
    strcpy(out_path, new_path);

    editor_clear_selection();
    editor_set_cursor(marker_start);
    editor_set_selection_anchor();
    editor_move_doc_end();
    if (!editor_delete_selection()) return ESP_FAIL;
    return editor_doc_save(s_active);
}

extern "C" bool editor_path_format(const char *path, editor_doc_format_t *out)
{
    size_t n = path ? strlen(path) : 0;
    editor_doc_format_t f;
    if (project_is_neo_file(path)) {
        if (has_ext(path, n, ".html")) f = EDITOR_DOC_NEO_HTML;
        else if (has_ext(path, n, ".json")) f = EDITOR_DOC_NEO_DARLINGS;
        else return false;
    }
    else if (has_ext(path, n, ".md"))       f = EDITOR_DOC_MARKDOWN;
    else if (has_ext(path, n, ".fountain")) f = EDITOR_DOC_FOUNTAIN;
    else if (has_ext(path, n, ".txt"))      f = EDITOR_DOC_TEXT;
    else return false;
    if (out) *out = f;
    return true;
}

extern "C" const char *editor_format_ext(editor_doc_format_t f)
{
    switch (f) {
    case EDITOR_DOC_FOUNTAIN: return "fountain";
    case EDITOR_DOC_TEXT:     return "txt";
    case EDITOR_DOC_NEO_HTML: return "html";
    case EDITOR_DOC_NEO_DARLINGS: return "json";
    default:                  return "md";
    }
}

extern "C" editor_doc_format_t editor_get_format(void)
{
    return s_active ? s_format : EDITOR_DOC_MARKDOWN;
}

extern "C" void editor_set_format(editor_doc_format_t f)
{
    if (s_active && !READ_ONLY()) s_format = f;
}

extern "C" bool editor_path_is_book(const char *path)
{
    return path && has_ext(path, strlen(path), ".epub");
}

extern "C" esp_err_t editor_delete_file(const char *path)
{
    if (!path || !path[0]) return ESP_ERR_INVALID_ARG;
    /* A document still open (e.g. in the other split pane) would be
     * written straight back by the next save or auto-save. */
    for (int i = 0; i < EDITOR_MAX_DOCS; i++) {
        if (s_docs[i].in_use && strcmp(s_docs[i].path, path) == 0)
            return ESP_ERR_INVALID_STATE;
    }
    esp_err_t err = sd_card_delete_file(path);
    if (err != ESP_OK) return err;

    char meta[320];
    meta_path_for(path, meta, sizeof(meta));
    if (meta[0] && sd_card_file_exists(meta)) sd_card_delete_file(meta);
    ESP_LOGI(TAG, "Deleted: %s", path);
    return ESP_OK;
}

extern "C" esp_err_t editor_rename_file(const char *old_path, const char *new_path)
{
    if (!old_path || !new_path || !old_path[0] || !new_path[0])
        return ESP_ERR_INVALID_ARG;
    if (strlen(new_path) >= sizeof(s_docs[0].path)) return ESP_ERR_INVALID_SIZE;
    /* A case-only change names the same file on FAT. */
    if (strcasecmp(old_path, new_path) != 0 && sd_card_file_exists(new_path))
        return ESP_ERR_INVALID_STATE;
    esp_err_t err = sd_card_rename(old_path, new_path);
    if (err != ESP_OK) return err;

    /* The metadata sidecar follows its file. Best effort: a missing
     * or unmovable sidecar only loses the resume position. */
    char old_meta[320], new_meta[320];
    meta_path_for(old_path, old_meta, sizeof(old_meta));
    meta_path_for(new_path, new_meta, sizeof(new_meta));
    if (old_meta[0] && new_meta[0] && sd_card_file_exists(old_meta)) {
        if (sd_card_file_exists(new_meta)) sd_card_delete_file(new_meta);
        if (sd_card_rename(old_meta, new_meta) != ESP_OK)
            ESP_LOGW(TAG, "Rename: could not move %s", old_meta);
    }

    /* An open document keeps editing the renamed file, in the format
     * its new extension names. */
    for (int i = 0; i < EDITOR_MAX_DOCS; i++) {
        editor_doc_t *d = &s_docs[i];
        if (!d->in_use || strcmp(d->path, old_path) != 0) continue;
        strncpy(d->path, new_path, sizeof(d->path) - 1);
        d->path[sizeof(d->path) - 1] = '\0';
        if (d->book) epub_set_path(d->book, new_path);
        else editor_path_format(new_path, &d->format);
    }
    ESP_LOGI(TAG, "Renamed: %s -> %s", old_path, new_path);
    return ESP_OK;
}

/* True if path lies inside dir ("<dir>/..."). */
static bool path_in_dir(const char *path, const char *dir)
{
    size_t n = strlen(dir);
    return n && strncmp(path, dir, n) == 0 && path[n] == '/';
}

extern "C" bool editor_dir_has_open_doc(const char *dir)
{
    if (!dir || !dir[0]) return false;
    for (int i = 0; i < EDITOR_MAX_DOCS; i++) {
        if (s_docs[i].in_use && s_docs[i].path[0] && path_in_dir(s_docs[i].path, dir))
            return true;
    }
    return false;
}

extern "C" esp_err_t editor_rename_dir(const char *old_dir, const char *new_dir)
{
    if (!old_dir || !new_dir || !old_dir[0] || !new_dir[0])
        return ESP_ERR_INVALID_ARG;
    /* Every open path must still fit after the change. */
    size_t ol = strlen(old_dir), nl = strlen(new_dir);
    for (int i = 0; i < EDITOR_MAX_DOCS; i++) {
        const editor_doc_t *d = &s_docs[i];
        if (d->in_use && path_in_dir(d->path, old_dir) &&
            strlen(d->path) - ol + nl >= sizeof(d->path))
            return ESP_ERR_INVALID_SIZE;
    }
    if (strcasecmp(old_dir, new_dir) != 0 && sd_card_file_exists(new_dir))
        return ESP_ERR_INVALID_STATE;
    esp_err_t err = sd_card_rename(old_dir, new_dir);
    if (err != ESP_OK) return err;
    for (int i = 0; i < EDITOR_MAX_DOCS; i++) {
        editor_doc_t *d = &s_docs[i];
        if (!d->in_use || !path_in_dir(d->path, old_dir)) continue;
        char tail[sizeof(d->path)];
        snprintf(tail, sizeof(tail), "%s", d->path + ol);
        snprintf(d->path, sizeof(d->path), "%s%s", new_dir, tail);
    }
    ESP_LOGI(TAG, "Renamed folder: %s -> %s", old_dir, new_dir);
    return ESP_OK;
}

extern "C" void editor_new_file(void)
{
    book_keep_position();
    doc_drop_book(s_active);
    s_gap_start = 0;
    s_gap_end   = s_buf_size;
    s_path[0]   = '\0';
    s_modified  = false;
    s_format    = EDITOR_DOC_MARKDOWN;
    s_scroll_line = 0;
    s_sel_anchor = -1;
    s_active->saved_cursor = s_active->saved_scroll = -1;
    invalidate_caches();
}

extern "C" void editor_close_file(void)
{
    /* Persist cursor/scroll metadata before we drop the path so the
     * next open can resume at the same position. */
    editor_save_meta();
    doc_drop_book(s_active);
    s_gap_start = 0;
    s_gap_end   = s_buf_size;
    s_path[0]   = '\0';
    s_modified  = false;
    s_scroll_line = 0;
    s_sel_anchor = -1;
    s_active->saved_cursor = s_active->saved_scroll = -1;
    invalidate_caches();
}

extern "C" const char *editor_get_file_path(void) { return s_path[0] ? s_path : NULL; }
extern "C" bool editor_is_modified(void) { return s_modified; }

/* ---- Document pool public API ----
 *
 * These let a multi-pane UI hold more than one open document. The rest
 * of the public API above always operates on whichever document is
 * active (editor_set_active / editor_get_active). */

extern "C" editor_doc_t *editor_get_active(void) { return s_active; }

extern "C" void editor_set_active(editor_doc_t *doc) { s_active = doc; }

extern "C" const char *editor_doc_get_path(const editor_doc_t *doc)
{
    return (doc && doc->path[0]) ? doc->path : NULL;
}

extern "C" bool editor_doc_is_modified(const editor_doc_t *doc)
{
    return doc && doc->modified;
}

/* ---- Books ---- */

extern "C" bool editor_is_read_only(void) { return READ_ONLY(); }

extern "C" bool editor_is_book(void) { return s_active && s_active->book; }

extern "C" bool editor_doc_is_read_only(const editor_doc_t *doc)
{
    return doc && (doc->book || doc->format == EDITOR_DOC_NEO_DARLINGS);
}

extern "C" int editor_book_chapter(void)
{
    return editor_is_book() ? s_active->chapter : -1;
}

extern "C" int editor_book_chapter_count(void)
{
    return editor_is_book() ? epub_chapter_count(s_active->book) : 0;
}

extern "C" const char *editor_book_title(void)
{
    return editor_is_book() ? epub_title(s_active->book) : NULL;
}

extern "C" const char *editor_book_chapter_title(int chapter)
{
    return editor_is_book() ? epub_chapter_title(s_active->book, chapter) : NULL;
}

extern "C" void *editor_book_read_file(const char *name, size_t *len)
{
    if (!editor_is_book()) return NULL;
    return epub_read_file(s_active->book, name, len, NULL);
}

extern "C" const char *editor_book_error(void)
{
    return s_book_error ? s_book_error : "Cannot open the book";
}

extern "C" esp_err_t editor_book_goto(int chapter, bool at_end)
{
    if (!editor_is_book()) return ESP_ERR_INVALID_STATE;
    int old = s_active->chapter;
    esp_err_t err = book_load_chapter(chapter, at_end);
    if (err != ESP_OK && book_load_chapter(old, false) != ESP_OK) {
        s_gap_start = 0;   /* the old chapter cannot be read either */
        s_gap_end = s_buf_size;
        invalidate_caches();
    }
    if (err == ESP_OK) editor_save_meta();   /* the reading position */
    return err;
}

/* First in-use slot, used as a fallback active document. */
static editor_doc_t *pick_any_active(void)
{
    for (int i = 0; i < EDITOR_MAX_DOCS; i++) {
        if (s_docs[i].in_use) return &s_docs[i];
    }
    return NULL;
}

extern "C" editor_doc_t *editor_doc_acquire(const char *path)
{
    /* Two panes opening the same path share one editor_doc_t (and one
     * underlying buffer): hand back the existing handle, bump its
     * reference count, and make it active. */
    editor_doc_t *existing = doc_find_by_path(path);
    if (existing) {
        existing->refcount++;
        s_active = existing;
        return existing;
    }

    editor_doc_t *slot = doc_alloc_slot();
    if (!slot) return NULL;
    slot->refcount = 1;
    s_active = slot;   /* editor_open_file / editor_new_file act on active */

    if (path && path[0]) {
        if (editor_open_file(path) != ESP_OK) {
            /* Roll back the slot allocation and restore a valid active. */
            slot->in_use   = false;
            slot->refcount = 0;
            slot->path[0]  = '\0';
            s_active = pick_any_active();
            return NULL;
        }
    } else {
        editor_new_file();
    }
    return slot;
}

extern "C" void editor_doc_release(editor_doc_t *doc)
{
    if (!doc || !doc->in_use) return;
    if (doc->refcount > 0) doc->refcount--;
    if (doc->refcount > 0) return;   /* still referenced by another pane */

    /* Last reference: persist resume metadata, then free the slot. The
     * gap buffer is kept allocated for reuse by a future
     * acquire so we do not thrash large PSRAM allocations. */
    editor_doc_save_meta(doc);
    doc_drop_book(doc);
    doc->modified = false;
    undo_clear(doc);
    doc->undo_group = 0;
    doc->undo_skip  = false;
    doc->in_use   = false;
    doc->path[0]  = '\0';
    doc->modified = false;
    if (s_active == doc) s_active = pick_any_active();
}

extern "C" esp_err_t editor_doc_save(editor_doc_t *doc)
{
    if (!doc || doc->path[0] == '\0') return ESP_ERR_INVALID_STATE;
    editor_doc_t *prev = s_active;
    s_active = doc;
    esp_err_t ret = editor_save_file();
    s_active = prev;
    return ret;
}

extern "C" void editor_doc_save_meta(editor_doc_t *doc)
{
    if (!doc || doc->path[0] == '\0') return;
    editor_doc_t *prev = s_active;
    s_active = doc;
    editor_save_meta();
    s_active = prev;
}

extern "C" void editor_doc_foreach(void (*cb)(editor_doc_t *doc, void *ctx),
                                   void *ctx)
{
    if (!cb) return;
    for (int i = 0; i < EDITOR_MAX_DOCS; i++) {
        if (s_docs[i].in_use) cb(&s_docs[i], ctx);
    }
}

/* Drop the unsaved changes of the active document (see
 * editor_discard_changes()). */
static void discard_active(void)
{
    editor_doc_t *d = s_active;
    if (!d || !d->in_use || !d->modified) return;
    if (d->path[0]) {
        /* editor_open_file() reads d->path (aliased as s_path) and
         * rewrites the buffer from disk, clearing d->modified. Copy
         * the path first: on success the string is unchanged, but
         * keeping a local copy is clearer than relying on that. */
        char path[sizeof(d->path)];
        strncpy(path, d->path, sizeof(path));
        path[sizeof(path) - 1] = '\0';
        if (editor_open_file(path) != ESP_OK) {
            ESP_LOGW(TAG, "Discard: could not reload %s -- keeping edits",
                     path);
        }
    } else {
        editor_doc_format_t format = d->format;
        editor_new_file();
        d->format = format;
    }
}

extern "C" void editor_discard_changes(void)
{
    discard_active();
    invalidate_caches();
}

extern "C" void editor_discard_all_changes(void)
{
    editor_doc_t *prev = s_active;
    for (int i = 0; i < EDITOR_MAX_DOCS; i++) {
        editor_doc_t *d = &s_docs[i];
        if (!d->in_use || !d->modified) continue;
        s_active = d;
        discard_active();
    }
    s_active = (prev && prev->in_use) ? prev : pick_any_active();
    invalidate_caches();
}

extern "C" esp_err_t editor_reload_path(const char *path)
{
    if (!path || !path[0]) return ESP_ERR_INVALID_ARG;
    esp_err_t ret = ESP_OK;
    editor_doc_t *prev = s_active;
    for (int i = 0; i < EDITOR_MAX_DOCS; i++) {
        editor_doc_t *d = &s_docs[i];
        if (!d->in_use || strcmp(d->path, path) != 0) continue;
        if (d->book) continue;   /* a book is not edited elsewhere */
        if (d->modified) {
            ret = ESP_ERR_INVALID_STATE;
            continue;
        }
        s_active = d;
        char copy[sizeof(d->path)];
        strncpy(copy, d->path, sizeof(copy));
        copy[sizeof(copy) - 1] = '\0';
        if (editor_open_file(copy) != ESP_OK) {
            ESP_LOGW(TAG, "Could not reload %s", copy);
            ret = ESP_FAIL;
        }
    }
    s_active = (prev && prev->in_use) ? prev : pick_any_active();
    invalidate_caches();
    return ret;
}

static void move_gap_to(size_t pos);

/* ---- Reading the text ----
 *
 * The text lives only in the gap buffer: [0, gap_start) before the gap
 * and [gap_end, buf_size) after it. Logical offsets skip the gap. */

/* Pointer to the byte at logical offset p (p < content_len()). */
static inline const char *phys(size_t p)
{
    return (p < s_gap_start) ? s_buf + p : s_buf + p + (s_gap_end - s_gap_start);
}

/* Logical offset of the first byte c at or after from, or the content
 * length when there is none. */
static size_t find_byte_fwd(size_t from, char c)
{
    size_t len = content_len();
    if (from < s_gap_start) {
        const char *q = (const char *)memchr(s_buf + from, c, s_gap_start - from);
        if (q) return (size_t)(q - s_buf);
        from = s_gap_start;
    }
    if (from >= len) return len;
    const char *base = s_buf + s_gap_end - s_gap_start;   /* base + p = phys(p) */
    const char *q = (const char *)memchr(base + from, c, len - from);
    return q ? (size_t)(q - base) : len;
}

/* Copy the logical range [from, to) to dst. */
static void copy_range(size_t from, size_t to, char *dst)
{
    if (from < s_gap_start) {
        size_t e = to < s_gap_start ? to : s_gap_start;
        memcpy(dst, s_buf + from, e - from);
        dst += e - from;
        from = e;
    }
    if (from < to) memcpy(dst, phys(from), to - from);
}

extern "C" size_t editor_get_length(void)
{
    return s_active && s_buf ? content_len() : 0;
}

extern "C" char editor_char_at(size_t off)
{
    if (off >= content_len()) return '\0';
    return char_at(off);
}

extern "C" const char *editor_text_begin(size_t *out_len)
{
    s_active->text_cursor = s_gap_start;
    size_t len = content_len();
    move_gap_to(len);
    if (out_len) *out_len = len;
    return s_buf;
}

extern "C" void editor_text_end(void)
{
    size_t c = s_active->text_cursor;
    if (c > content_len()) c = content_len();
    move_gap_to(c);
}

extern "C" size_t editor_get_cursor(void) { return s_gap_start; }

static size_t find_line_start(size_t pos);

extern "C" void editor_get_cursor_pos(int *line, int *col)
{
    if (line) *line = s_nl_before;
    if (col) {
        /* Count only the first byte of each UTF-8 character.
         * Continuation bytes have the form 10xxxxxx (0x80..0xBF). */
        int c = 0;
        for (size_t i = find_line_start(s_gap_start); i < s_gap_start; i++) {
            if ((s_buf[i] & 0xC0) != 0x80) c++;
        }
        *col = c;
    }
}

extern "C" int editor_get_line_count(void)
{
    return s_nl_total + 1;
}

extern "C" const char *editor_get_line_off(int line_num, size_t *out_len,
                                           size_t *out_off)
{
    size_t total = content_len();
    if (line_num < 0 || line_num > s_nl_total) {
        if (out_len) *out_len = 0;
        if (out_off) *out_off = total;
        return "";
    }

    /* Walk from the nearest line whose start is known: the cached
     * line, the cursor line or the first line. */
    int    cur = 0;
    size_t off = 0;
    int    cl  = s_nl_before;
    if (abs(line_num - cl) < line_num) {
        cur = cl;
        off = find_line_start(s_gap_start);
    }
    if (s_line_cache_num >= 0 && s_line_cache_offset <= total &&
        abs(line_num - s_line_cache_num) < abs(line_num - cur)) {
        cur = s_line_cache_num;
        off = s_line_cache_offset;
    }
    while (cur < line_num) {
        size_t nl = find_byte_fwd(off, '\n');
        if (nl >= total) break;   /* cannot happen: line_num <= s_nl_total */
        off = nl + 1;
        cur++;
    }
    while (cur > line_num) {
        /* off is a line start after a '\n'; find the start of the line
         * before it. */
        size_t q = off - 1;
        while (q > 0 && char_at(q - 1) != '\n') q--;
        off = q;
        cur--;
    }
    s_line_cache_num    = line_num;
    s_line_cache_offset = off;
    size_t end = find_byte_fwd(off, '\n');
    size_t n = end - off;
    if (out_len) *out_len = n;
    if (out_off) *out_off = off;

    if (end <= s_gap_start || off >= s_gap_start) return n ? phys(off) : "";

    /* The gap splits this line (it is the cursor line): copy it. */
    if (n + 1 > s_active->line_buf_cap) {
        size_t cap = n + 1 + 256;
        char *nb = (char *)heap_caps_realloc(s_active->line_buf, cap, MALLOC_CAP_SPIRAM);
        if (!nb) nb = (char *)heap_caps_realloc(s_active->line_buf, cap, MALLOC_CAP_DEFAULT);
        if (!nb) {
            /* Out of memory: show the part before the cursor. */
            if (out_len) *out_len = s_gap_start - off;
            return s_buf + off;
        }
        s_active->line_buf = nb;
        s_active->line_buf_cap = cap;
    }
    copy_range(off, end, s_active->line_buf);
    s_active->line_buf[n] = '\0';
    return s_active->line_buf;
}

extern "C" const char *editor_get_line(int line_num, size_t *out_len)
{
    return editor_get_line_off(line_num, out_len, NULL);
}

extern "C" void editor_change_mark_reset(int slot)
{
    if (slot >= 0 && slot < EDITOR_CHANGE_MARKS) s_active->change_mark[slot] = SIZE_MAX;
}

extern "C" size_t editor_change_mark_get(int slot)
{
    if (slot < 0 || slot >= EDITOR_CHANGE_MARKS) return 0;
    return s_active->change_mark[slot];
}

extern "C" uint32_t editor_doc_epoch(const editor_doc_t *doc)
{
    return doc ? doc->epoch : 0;
}

extern "C" uint32_t editor_doc_generation(const editor_doc_t *doc)
{
    return doc ? doc->gen : 0;
}

extern "C" size_t editor_doc_text_parts(const editor_doc_t *doc,
                                        const char **a, size_t *a_len,
                                        const char **b, size_t *b_len)
{
    if (!doc || !doc->buf) {
        *a = *b = "";
        *a_len = *b_len = 0;
        return 0;
    }
    *a = doc->buf;
    *a_len = doc->gap_start;
    *b = doc->buf + doc->gap_end;
    *b_len = doc->buf_size - doc->gap_end;
    return *a_len + *b_len;
}

extern "C" int editor_get_scroll_line(void) { return s_scroll_line; }
extern "C" void editor_set_scroll_line(int line) { s_scroll_line = line < 0 ? 0 : line; }

/* Raw selection-anchor accessors. Used by the split-screen UI to keep a
 * separate selection per pane when the same document is shown in both
 * panes (see editor_doc_is_shared). A value < 0 means "no selection". */
extern "C" int editor_get_sel_anchor(void) { return s_sel_anchor; }
extern "C" void editor_set_sel_anchor(int anchor)
{
    if (anchor < 0) { s_sel_anchor = -1; return; }
    size_t len = content_len();
    if ((size_t)anchor > len) anchor = (int)len;
    s_sel_anchor = anchor;
}

/* ---- Cursor movement ---- */

/* Byte-level gap shifts (internal primitives). */
static void gap_shift_left(void)
{
    s_gap_end--;
    s_buf[s_gap_end] = s_buf[s_gap_start - 1];
    s_gap_start--;
    if (s_buf[s_gap_end] == '\n') s_nl_before--;
}

static void gap_shift_right(void)
{
    s_buf[s_gap_start] = s_buf[s_gap_end];
    if (s_buf[s_gap_start] == '\n') s_nl_before++;
    s_gap_start++;
    s_gap_end++;
}

/* Move the gap to a given logical position using memmove (faster than
 * byte-by-byte shifting for large distances). */
static void move_gap_to(size_t pos)
{
    if (pos == s_gap_start) return;
    if (pos < s_gap_start) {
        size_t n = s_gap_start - pos;
        s_nl_before -= count_nl(s_buf + pos, n);
        memmove(s_buf + s_gap_end - n, s_buf + pos, n);
        s_gap_start = pos;
        s_gap_end -= n;
    } else {
        size_t n = pos - s_gap_start;
        s_nl_before += count_nl(s_buf + s_gap_end, n);
        memmove(s_buf + s_gap_start, s_buf + s_gap_end, n);
        s_gap_start += n;
        s_gap_end += n;
    }
}

/* Count UTF-8 characters in s_buf[start..end) (before the gap). */
static int utf8_char_count(size_t start, size_t end)
{
    int n = 0;
    for (size_t i = start; i < end; i++) {
        if ((s_buf[i] & 0xC0) != 0x80) n++;
    }
    return n;
}

extern "C" void editor_move_left(void)
{
    if (s_gap_start == 0) return;
    /* Move back one byte, then keep going while we are on a
     * UTF-8 continuation byte (10xxxxxx) to land on the start
     * byte of the previous character. */
    do {
        gap_shift_left();
    } while (s_gap_start > 0 && (s_buf[s_gap_start] & 0xC0) == 0x80);
}

extern "C" void editor_move_right(void)
{
    if (s_gap_end >= s_buf_size) return;
    /* Move forward one byte, then skip any continuation bytes
     * so we land at the start of the next character. */
    gap_shift_right();
    while (s_gap_end < s_buf_size && (s_buf[s_gap_end] & 0xC0) == 0x80)
        gap_shift_right();
}

static size_t find_line_start(size_t pos)
{
    if (pos == 0) return 0;
    size_t i = pos - 1;
    while (i > 0 && s_buf[i] != '\n') i--;
    return (s_buf[i] == '\n') ? i + 1 : 0;
}

extern "C" void editor_move_up(void)
{
    size_t line_start = find_line_start(s_gap_start);
    if (line_start == 0) return; /* already on first line */

    /* Remember the cursor column in UTF-8 characters */
    int col_chars = utf8_char_count(line_start, s_gap_start);

    /* Move to beginning of current line (byte-level) */
    while (s_gap_start > line_start) gap_shift_left();

    /* Step past the '\n' onto the end of the previous line */
    gap_shift_left();

    /* Find the start of the previous line and move there */
    size_t prev_start = find_line_start(s_gap_start);
    while (s_gap_start > prev_start) gap_shift_left();

    /* Advance by col_chars characters (or to end of line) */
    for (int i = 0; i < col_chars; i++) {
        if (s_gap_end >= s_buf_size || s_buf[s_gap_end] == '\n') break;
        editor_move_right();
    }
}

extern "C" void editor_move_down(void)
{
    size_t line_start = find_line_start(s_gap_start);

    /* Remember the cursor column in UTF-8 characters */
    int col_chars = utf8_char_count(line_start, s_gap_start);

    /* Move to end of current line (byte-level) */
    while (s_gap_end < s_buf_size && s_buf[s_gap_end] != '\n')
        gap_shift_right();

    /* If at end of buffer, there is no next line */
    if (s_gap_end >= s_buf_size) return;

    /* Skip the '\n' to reach the start of the next line */
    gap_shift_right();

    /* Advance by col_chars characters (or to end of line) */
    for (int i = 0; i < col_chars; i++) {
        if (s_gap_end >= s_buf_size || s_buf[s_gap_end] == '\n') break;
        editor_move_right();
    }
}

extern "C" void editor_move_home(void)
{
    size_t line_start = find_line_start(s_gap_start);
    while (s_gap_start > line_start) editor_move_left();
}

extern "C" void editor_move_end(void)
{
    while (s_gap_end < s_buf_size && s_buf[s_gap_end] != '\n')
        editor_move_right();
}

extern "C" void editor_move_page_up(int visible_lines)
{
    for (int i = 0; i < visible_lines; i++) editor_move_up();
}

extern "C" void editor_move_page_down(int visible_lines)
{
    for (int i = 0; i < visible_lines; i++) editor_move_down();
}

extern "C" void editor_move_doc_start(void)
{
    move_gap_to(0);
}

extern "C" void editor_move_doc_end(void)
{
    move_gap_to(content_len());
}

/* Word movement and deletion follow desktop text fields (Chromium /
 * GTK on Linux): letters, digits and '_' make words, any other
 * printable ASCII character is punctuation, and a run of punctuation
 * is a stop of its own ("Hello|! World" -> "Hello!| World"). Bytes
 * from 0x80 up (letters of other scripts) count as word characters,
 * so a class change always falls on a character boundary. */
enum { WC_SPACE, WC_BREAK, WC_WORD, WC_PUNCT };

static int word_class(char ch)
{
    unsigned char c = (unsigned char)ch;
    if (c == ' ' || c == '\t' || c == '\r') return WC_SPACE;
    if (c == '\n') return WC_BREAK;
    if (c >= 0x80 || c == '_' || (c >= '0' && c <= '9') ||
        ((c | 0x20) >= 'a' && (c | 0x20) <= 'z')) return WC_WORD;
    return WC_PUNCT;
}

/* Start of the run of word_class(s_buf[p - 1]) that ends at p (p is
 * before the gap). */
static size_t run_start(size_t p)
{
    int k = word_class(s_buf[p - 1]);
    while (p > 0 && word_class(s_buf[p - 1]) == k) p--;
    return p;
}

/* End of the run of word_class(s_buf[q]) that starts at q (q is after
 * the gap). */
static size_t run_end(size_t q)
{
    int k = word_class(s_buf[q]);
    while (q < s_buf_size && word_class(s_buf[q]) == k) q++;
    return q;
}

/* Ctrl+Left: over spaces and line breaks, then to the start of the
 * word or punctuation run before them. */
extern "C" void editor_move_word_left(void)
{
    size_t p = s_gap_start;
    while (p > 0 && word_class(s_buf[p - 1]) <= WC_BREAK) p--;
    if (p > 0) p = run_start(p);
    move_gap_to(p);
}

/* Ctrl+Right: over spaces and line breaks, then to the end of the
 * word or punctuation run after them. */
extern "C" void editor_move_word_right(void)
{
    size_t q = s_gap_end;
    while (q < s_buf_size && word_class(s_buf[q]) <= WC_BREAK) q++;
    if (q < s_buf_size) q = run_end(q);
    move_gap_to(s_gap_start + (q - s_gap_end));
}

/* ---- Editing ---- */

extern "C" bool editor_insert_char(char c)
{
    if (READ_ONLY()) return false;
    /* Reserve a small safety margin so we never completely fill the
     * buffer (matches editor_open_file() / editor_replace_range()). */
    if (content_len() + 1 > doc_capacity()) {
        ESP_LOGW(TAG, "Editor buffer full (%u KB), rejecting insert",
                 (unsigned)(doc_capacity() / 1024));
        return false;
    }
    if (s_gap_start >= s_gap_end) return false;
    undo_begin(UNDO_K_TYPE, c == '\n');
    size_t pos = s_gap_start;
    insert_at_gap(&c, 1);
    undo_rec_ins(pos, 1);
    content_changed(pos);
    undo_end();
    return true;
}

extern "C" bool editor_insert_text(const char *text, size_t len)
{
    if (READ_ONLY()) return false;
    if (!text || len == 0) return true;
    if (content_len() + len > doc_capacity()) {
        ESP_LOGW(TAG, "Editor buffer full (%u KB), rejecting %zu-byte insert",
                 (unsigned)(doc_capacity() / 1024), len);
        return false;
    }
    undo_begin(UNDO_K_TYPE, text[0] == '\n');
    size_t pos = s_gap_start;
    insert_at_gap(text, len);
    undo_rec_ins(pos, len);
    content_changed(pos);
    undo_end();
    return true;
}

extern "C" size_t editor_peek_before(char *out, size_t max)
{
    /* The bytes before the cursor are s_buf[0 .. s_gap_start). */
    size_t n = 0;
    while (n < max && n < s_gap_start && s_buf[s_gap_start - n - 1] != '\n') n++;
    memcpy(out, s_buf + s_gap_start - n, n);
    return n;
}

extern "C" bool editor_replace_before(size_t del, const char *text)
{
    if (READ_ONLY()) return false;
    if (del > s_gap_start) return false;
    size_t len = text ? strlen(text) : 0;
    if (content_len() - del + len > doc_capacity()) {
        ESP_LOGW(TAG, "Editor buffer full (%u KB), rejecting %zu-byte insert",
                 (unsigned)(doc_capacity() / 1024), len);
        return false;
    }
    if (del == 0 && len == 0) return true;
    undo_begin(UNDO_K_TYPE, false);
    undo_rec_del(s_gap_start - del, del);
    remove_before_gap(s_gap_start - del);
    s_sel_anchor = -1;
    size_t pos = s_gap_start;
    if (len > 0) insert_at_gap(text, len);
    undo_rec_ins(pos, len);
    content_changed(pos);
    undo_end();
    return true;
}

extern "C" bool editor_insert_newline(void)
{
    return editor_insert_char('\n');
}

extern "C" void editor_delete_back(void)
{
    if (READ_ONLY()) return;
    if (s_gap_start == 0) return;
    /* Remove all bytes of the previous UTF-8 character by expanding
     * the gap leftward past continuation bytes and the start byte. */
    size_t ns = s_gap_start;
    do {
        ns--;
    } while (ns > 0 && (s_buf[ns] & 0xC0) == 0x80);
    undo_begin(UNDO_K_BACK, false);
    undo_rec_del(ns, s_gap_start - ns);
    remove_before_gap(ns);
    content_changed(ns);
    undo_end();
}

/* Ctrl+Backspace: delete the spaces before the cursor and the word or
 * punctuation run before them (as Ctrl+Left moves, but not past the
 * start of the line), or only the line break when the cursor is at the
 * start of a line. Recorded like Backspace, so a run of both is undone
 * as one action. */
extern "C" void editor_delete_word_back(void)
{
    if (READ_ONLY()) return;
    if (s_gap_start == 0) return;
    size_t ns = s_gap_start;
    if (s_buf[ns - 1] == '\n') {
        ns--;                     /* at the start of a line: the break only */
    } else {
        while (ns > 0 && word_class(s_buf[ns - 1]) == WC_SPACE) ns--;
        if (ns > 0 && s_buf[ns - 1] != '\n') ns = run_start(ns);
    }
    undo_begin(UNDO_K_BACK, false);
    undo_rec_del(ns, s_gap_start - ns);
    remove_before_gap(ns);
    content_changed(ns);
    undo_end();
}

/* Ctrl+Delete: the same forwards -- the spaces after the cursor and the
 * word or punctuation run after them, or only the line break at the end
 * of a line. Recorded like Delete. */
extern "C" void editor_delete_word_forward(void)
{
    if (READ_ONLY()) return;
    if (s_gap_end >= s_buf_size) return;
    size_t ne = s_gap_end;
    if (s_buf[ne] == '\n') {
        ne++;                     /* at the end of a line: the break only */
    } else {
        while (ne < s_buf_size && word_class(s_buf[ne]) == WC_SPACE) ne++;
        if (ne < s_buf_size && s_buf[ne] != '\n') ne = run_end(ne);
    }
    undo_begin(UNDO_K_FWD, false);
    undo_rec_del(s_gap_start, ne - s_gap_end);
    remove_after_gap(ne);
    content_changed(s_gap_start);
    undo_end();
}

extern "C" void editor_delete_forward(void)
{
    if (READ_ONLY()) return;
    if (s_gap_end >= s_buf_size) return;
    /* Remove the start byte and any following continuation bytes. */
    size_t ne = s_gap_end + 1;
    while (ne < s_buf_size && (s_buf[ne] & 0xC0) == 0x80)
        ne++;
    undo_begin(UNDO_K_FWD, false);
    undo_rec_del(s_gap_start, ne - s_gap_end);
    remove_after_gap(ne);
    content_changed(s_gap_start);
    undo_end();
}

extern "C" void editor_set_cursor(size_t pos)
{
    size_t len = content_len();
    if (pos > len) pos = len;
    move_gap_to(pos);
}

/* ---- Find / Replace ----
 *
 * Forward case-sensitive substring search starting at byte offset
 * from_pos in the flat text. Returns the byte offset of the first
 * match at or after from_pos, or -1 when nothing matches. An empty
 * needle is treated as "no match" so callers can safely loop on the
 * return value.
 */
extern "C" int editor_find(const char *needle, size_t from_pos)
{
    if (!needle || needle[0] == '\0') return -1;
    size_t total = content_len();
    size_t nlen = strlen(needle);
    if (nlen > total) return -1;
    if (from_pos > total - nlen) return -1;
    /* Jump between occurrences of the first byte, then compare the
     * rest across the gap. */
    for (size_t i = from_pos; i + nlen <= total; i++) {
        i = find_byte_fwd(i, needle[0]);
        if (i + nlen > total) return -1;
        size_t k = 1;
        while (k < nlen && char_at(i + k) == needle[k]) k++;
        if (k == nlen) return (int)i;
    }
    return -1;
}

/* Replace the byte range [start, end) with the supplied replacement
 * text. The cursor is left positioned at the end of the replacement,
 * any active selection is cleared, and the document is marked
 * modified. Returns ESP_OK on success or ESP_ERR_NO_MEM if the
 * replacement would overflow the gap buffer. */
extern "C" esp_err_t editor_replace_range(size_t start, size_t end,
                                          const char *replacement)
{
    if (READ_ONLY()) return ESP_ERR_NOT_SUPPORTED;
    size_t len = content_len();
    if (start > len) start = len;
    if (end > len) end = len;
    if (start > end) { size_t t = start; start = end; end = t; }

    size_t rlen = replacement ? strlen(replacement) : 0;
    size_t old_span = end - start;
    /* New content size must fit in the buffer with the editor's usual
     * 64-byte safety margin (matches editor_open_file()). */
    if (len - old_span + rlen > doc_capacity()) return ESP_ERR_NO_MEM;

    /* Delete the old range, then insert the replacement at the same
     * position. Going through the existing helpers preserves all
     * gap/cache invariants. */
    if (old_span == 0 && rlen == 0) return ESP_OK;
    undo_begin(UNDO_K_OTHER, false);
    undo_rec_del(start, old_span);
    move_gap_to(end);
    remove_before_gap(start);
    s_sel_anchor = -1;
    if (rlen > 0) {
        insert_at_gap(replacement, rlen);
    }
    undo_rec_ins(start, rlen);
    content_changed(start);
    undo_end();
    return ESP_OK;
}

/* ---- Selection ---- */

extern "C" bool editor_selection_active(void)
{
    return s_sel_anchor >= 0 && (size_t)s_sel_anchor != s_gap_start;
}

extern "C" void editor_set_selection_anchor(void)
{
    if (s_sel_anchor < 0) s_sel_anchor = (int)s_gap_start;
}

extern "C" void editor_clear_selection(void)
{
    s_sel_anchor = -1;
}

extern "C" void editor_get_selection_range(size_t *start, size_t *end)
{
    if (!editor_selection_active()) {
        if (start) *start = s_gap_start;
        if (end)   *end   = s_gap_start;
        return;
    }
    size_t a = (size_t)s_sel_anchor;
    size_t c = s_gap_start;
    if (start) *start = (a < c) ? a : c;
    if (end)   *end   = (a > c) ? a : c;
}

extern "C" bool editor_delete_selection(void)
{
    if (READ_ONLY()) return false;
    if (!editor_selection_active()) return false;
    size_t sel_s, sel_e;
    editor_get_selection_range(&sel_s, &sel_e);
    undo_begin(UNDO_K_SEL, false);
    undo_rec_del(sel_s, sel_e - sel_s);
    move_gap_to(sel_e);
    remove_before_gap(sel_s);
    s_sel_anchor = -1;
    content_changed(sel_s);
    undo_end();
    return true;
}

extern "C" void editor_select_all(void)
{
    s_sel_anchor = 0;
    move_gap_to(content_len());
}

/* ---- Clipboard ---- */

extern "C" bool editor_copy(void)
{
    if (!editor_selection_active()) return false;
    size_t sel_s, sel_e;
    editor_get_selection_range(&sel_s, &sel_e);
    size_t len = sel_e - sel_s;

    if (s_clipboard) { free(s_clipboard); s_clipboard = NULL; }
    s_clip_len = 0;
    s_clip_in_file = false;
    s_clipboard = (char *)heap_caps_malloc(len + 1, MALLOC_CAP_SPIRAM);
    if (s_clipboard) {
        copy_range(sel_s, sel_e, s_clipboard);
        s_clipboard[len] = '\0';
        s_clip_len = len;
        return true;
    }
    /* Not enough PSRAM: the selection goes to the SD card, as the part
     * before the gap and the part after it. */
    size_t a_end = sel_e < s_gap_start ? sel_e : s_gap_start;
    size_t alen = sel_s < a_end ? a_end - sel_s : 0;
    size_t bstart = sel_s + alen;
    if (sd_card_write_file_parts(CLIPBOARD_FILE, alen ? s_buf + sel_s : NULL, alen,
                                 bstart < sel_e ? phys(bstart) : NULL, sel_e - bstart) != ESP_OK) {
        ESP_LOGW(TAG, "Copy of %zu bytes failed: no memory and no SD card", len);
        return false;
    }
    s_clip_len = len;
    s_clip_in_file = true;
    return true;
}

extern "C" bool editor_cut(void)
{
    if (READ_ONLY()) return false;
    if (!editor_copy()) return false;
    editor_delete_selection();
    editor_undo_seal();
    return true;
}

extern "C" const char *editor_clipboard_data(size_t *len)
{
    if (s_clip_in_file || !s_clipboard) {
        if (len) *len = 0;
        return NULL;
    }
    if (len) *len = s_clip_len;
    return s_clipboard;
}

/* Whether len bytes replacing the selection fit the buffer. Checked
 * before anything is deleted: deleting the selection before finding
 * out the paste does not fit would lose it. */
static bool paste_fits(size_t len)
{
    size_t sel_s = s_gap_start, sel_e = s_gap_start;
    if (editor_selection_active()) editor_get_selection_range(&sel_s, &sel_e);
    if (content_len() - (sel_e - sel_s) + len > doc_capacity()) {
        ESP_LOGW(TAG, "Editor buffer full (%u KB), rejecting %zu-byte paste",
                 (unsigned)(doc_capacity() / 1024), len);
        return false;
    }
    return true;
}

extern "C" bool editor_paste_text(const char *text, size_t len)
{
    if (READ_ONLY()) return false;
    if (len == 0) return true;
    if (!paste_fits(len)) return false;
    editor_undo_group_begin();
    editor_delete_selection();
    bool ok = editor_insert_text(text, len);
    editor_undo_group_end();
    return ok;
}

extern "C" bool editor_paste(void)
{
    if (READ_ONLY()) return false;
    if (s_clip_len == 0) return true;
    if (!s_clip_in_file) return editor_paste_text(s_clipboard, s_clip_len);
    if (!paste_fits(s_clip_len)) return false;
    /* Read the clipboard file straight into the gap. */
    FILE *f = fopen(CLIPBOARD_FILE, "rb");
    if (!f) return false;
    long fsz = -1;
    if (fseek(f, 0, SEEK_END) == 0) fsz = ftell(f);
    if (fsz != (long)s_clip_len || fseek(f, 0, SEEK_SET) != 0) {
        ESP_LOGW(TAG, "Clipboard file missing or changed, paste refused");
        fclose(f);
        return false;
    }
    editor_undo_group_begin();
    editor_delete_selection();
    size_t pos = s_gap_start;
    size_t got = fread(s_buf + s_gap_start, 1, s_clip_len, f);
    fclose(f);
    if (got == 0) { editor_undo_group_end(); return false; }
    undo_begin(UNDO_K_TYPE, false);
    int n = count_nl(s_buf + s_gap_start, got);
    s_nl_before += n;
    s_nl_total  += n;
    s_gap_start += got;
    undo_rec_ins(pos, got);
    content_changed(pos);
    undo_end();
    editor_undo_group_end();
    return got == s_clip_len;
}


/* ---- Undo / redo (see undo_op_t) ---- */

extern "C" void editor_undo_seal(void)
{
    if (s_active && s_active->undo_group == 0) s_active->undo_open = false;
}

extern "C" void editor_undo_group_begin(void)
{
    if (!s_active) return;
    if (s_active->undo_group++ == 0) s_active->undo_open = false;
}

extern "C" void editor_undo_group_end(void)
{
    if (!s_active || s_active->undo_group == 0) return;
    if (--s_active->undo_group == 0) {
        s_active->undo_open = false;
        s_active->undo_skip = false;
    }
}

extern "C" bool editor_can_undo(void)
{
    return s_active && !READ_ONLY() && s_active->undo_pos > 0;
}

extern "C" bool editor_can_redo(void)
{
    return s_active && !READ_ONLY() && s_active->undo_pos < s_active->undo_n;
}

/* Net growth of the text when the action's operations are replayed
 * (forward = redo) or reverted (undo). */
static long undo_growth(const undo_action_t *a, bool forward)
{
    long g = 0;
    for (int i = 0; i < a->nops; i++) {
        long l = (long)a->ops[i].len;
        g += (a->ops[i].ins == forward) ? l : -l;
    }
    return g;
}

/* Undo or redo one operation. */
static void undo_apply_op(const undo_op_t *op, bool insert)
{
    if (insert) {
        move_gap_to(op->pos);
        insert_at_gap(op->data, op->len);
    } else {
        move_gap_to(op->pos + op->len);
        remove_before_gap(op->pos);
    }
    content_changed(op->pos);
}

static void undo_finish(editor_doc_t *d, size_t cursor, int anchor)
{
    size_t len = content_len();
    move_gap_to(cursor > len ? len : cursor);
    s_sel_anchor = (anchor >= 0 && (size_t)anchor <= len) ? anchor : -1;
    d->undo_open = false;
    d->modified = undo_state(d) != d->undo_saved;
}

extern "C" bool editor_undo(void)
{
    if (!editor_can_undo()) return false;
    editor_doc_t *d = s_active;
    undo_action_t *a = &d->undo[d->undo_pos - 1];
    long g = undo_growth(a, false);
    if (g > 0 && content_len() + (size_t)g > doc_capacity()) return false;
    s_undo_applying = true;
    for (int i = a->nops - 1; i >= 0; i--) undo_apply_op(&a->ops[i], !a->ops[i].ins);
    s_undo_applying = false;
    d->undo_pos--;
    undo_finish(d, a->cur_before, a->anchor_before);
    return true;
}

extern "C" bool editor_redo(void)
{
    if (!editor_can_redo()) return false;
    editor_doc_t *d = s_active;
    undo_action_t *a = &d->undo[d->undo_pos];
    long g = undo_growth(a, true);
    if (g > 0 && content_len() + (size_t)g > doc_capacity()) return false;
    s_undo_applying = true;
    for (int i = 0; i < a->nops; i++) undo_apply_op(&a->ops[i], a->ops[i].ins);
    s_undo_applying = false;
    d->undo_pos++;
    undo_finish(d, a->cur_after, -1);
    return true;
}
