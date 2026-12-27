#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <esp_err.h>
#include <sdkconfig.h>

/* Maximum document size held in the in-memory gap buffer, in bytes.
 *
 * Sized dynamically at startup from the free PSRAM available when
 * editor_init() runs (after the display, LVGL widget heap, and
 * editor UI have taken their share). The gap buffer is the only
 * per-document allocation of that size. With the documents in
 * internal flash (CONFIG_DRAFTLING_STORAGE_FLASH) it is further capped
 * at 1/CONFIG_DRAFTLING_STORAGE_FLASH_DOC_DIVISOR of the file system
 * once that is mounted (room for the save copy, Git scratch files and
 * history).
 *
 * Returns 0 before editor_init() has run. */
size_t editor_get_max_doc_size(void);

/* ---- Multi-document support ----
 *
 * The text engine keeps a small fixed pool of documents. Each document
 * (an editor_doc_t) owns its own gap buffer, file
 * path, modified flag, cursor, scroll line, and selection. The entire
 * existing public API below (editor_open_file, editor_move_*,
 * editor_get_line, ...) operates on the single "active" document, so the
 * current single-pane UI keeps working unchanged.
 *
 * To present two documents side by side, a UI acquires documents from
 * the pool and switches the active one before issuing engine calls:
 *
 *   editor_doc_t *d = editor_doc_acquire("/sdcard/notes.md");
 *   editor_set_active(d);
 *   ... editor_move_down(); editor_get_line(...); ...
 *   editor_doc_release(d);
 *
 * The clipboard is shared across all documents (a single system
 * clipboard). Reference counting lets two panes that open the same path
 * share one editor_doc_t (and therefore one underlying buffer): the
 * second editor_doc_acquire() of an already-open path returns the same
 * handle with an incremented reference count. */
typedef struct editor_doc_s editor_doc_t;

/* Acquire a document for the given file path.
 *
 *  - path == NULL: returns a fresh empty (untitled) document.
 *  - path already open in the pool: returns the existing handle with its
 *    reference count incremented (shared buffer).
 *  - otherwise: allocates a pool slot, opens the file into it, and
 *    returns it with reference count 1.
 *
 * The acquired document becomes the active document. Returns NULL if the
 * pool is exhausted or the file could not be opened. */
editor_doc_t *editor_doc_acquire(const char *path);

/* Release a previously acquired document. Decrements its reference
 * count; when it reaches zero the document's cursor/scroll metadata is
 * persisted and the pool slot is freed for reuse. Safe to call with
 * NULL. If the released document was active, another in-use document (or
 * NULL) becomes active. */
void editor_doc_release(editor_doc_t *doc);

/* Make doc the active document. All subsequent calls to the public API
 * below operate on it. Safe to call with NULL (clears the active doc). */
void editor_set_active(editor_doc_t *doc);

/* Return the currently active document, or NULL. */
editor_doc_t *editor_get_active(void);

/* Return the file path bound to a document (NULL for an untitled one). */
const char *editor_doc_get_path(const editor_doc_t *doc);

/* Return whether a document has unsaved changes. */
bool editor_doc_is_modified(const editor_doc_t *doc);

/* Save the file backing doc (if it has a path) without disturbing the
 * active document. Returns ESP_OK on success, ESP_ERR_INVALID_STATE if
 * the document is untitled, or NULL is passed. Used by auto-save /
 * standby / git-sync hooks that must persist every open document. */
esp_err_t editor_doc_save(editor_doc_t *doc);

/* Persist cursor/scroll sidecar metadata for doc without disturbing the
 * active document. No-op for an untitled document or NULL. */
void editor_doc_save_meta(editor_doc_t *doc);

/* Invoke cb once for each in-use document in the pool. Lets multi-doc
 * aware callers (auto-save, git-sync "save before sync") iterate every
 * open document. */
void editor_doc_foreach(void (*cb)(editor_doc_t *doc, void *ctx), void *ctx);

/* Drop unsaved changes in every open document: reload each modified
 * titled document from its file on the SD card and clear each modified
 * untitled document. Used by the user-initiated "sleep without saving"
 * path so the pre-sleep auto-save has nothing left to persist. If a
 * reload fails (e.g. an SD error) that document keeps its edits and its
 * modified flag, so a following auto-save still saves it -- edits are
 * never silently dropped on an error. */
void editor_discard_all_changes(void);

/* The same for the active document only: reload it from its file, or
 * clear it when untitled. Used by "sleep / quit without saving", which
 * is asked about the focused document; the pre-sleep auto-save still
 * saves the others. */
void editor_discard_changes(void);

/* Reload every open document whose file is path from the SD card, as
 * after something else rewrote the file (the web client's Files panel).
 * A document with unsaved changes is left alone and the call returns
 * ESP_ERR_INVALID_STATE; ESP_OK when nothing has path open. */
esp_err_t editor_reload_path(const char *path);

void editor_init(void);
esp_err_t editor_open_file(const char *path);
esp_err_t editor_save_file(void);
esp_err_t editor_save_file_as(const char *path);
/* Start a new untitled document in Markdown mode (see
 * editor_set_format() for another format). */
void editor_new_file(void);
void editor_close_file(void);

/* Document format. Each document is Markdown (the default), a
 * Fountain screenplay (https://fountain.io/) or plain text:
 * editor_open_file() picks the format from the file's extension
 * (".md", ".fountain", ".txt"), editor_save_file_as() switches it to
 * match a recognised extension, and editor_set_format() sets it
 * explicitly (e.g. for a new untitled document). The format only
 * changes how the UI renders and edits the text. */
typedef enum {
    EDITOR_DOC_MARKDOWN,
    EDITOR_DOC_FOUNTAIN,
    EDITOR_DOC_TEXT,
    EDITOR_DOC_NEO,       /* a NEO chapter, HTML on the card (neo_html.h) */
} editor_doc_format_t;

editor_doc_format_t editor_get_format(void);
void editor_set_format(editor_doc_format_t f);
/* True if path ends in a document extension; stores its format in
 * *out (when non-NULL). */
bool editor_path_format(const char *path, editor_doc_format_t *out);
/* A NEO chapter's name (".html"): opened as EDITOR_DOC_NEO. Not a
 * document of an ordinary project (editor_path_format() is false).
 * Always false in a build without the NEO feature pack
 * (CONFIG_DRAFTLING_FEATURE_NEO). */
bool editor_path_is_neo(const char *path);

/* ---- Books (EPUB) ----
 *
 * editor_open_file() on a .epub opens it as a book: the document holds
 * one chapter, converted to Markdown, and is read only -- every edit
 * function refuses (returns false / ESP_ERR_NOT_SUPPORTED) and it is
 * never saved. Only the reading position is kept, in the usual
 * metadata sidecar (chapter, cursor, scroll line). */
bool editor_path_is_book(const char *path);   /* a .epub name */
bool editor_is_read_only(void);               /* the active document is a book */
bool editor_doc_is_read_only(const editor_doc_t *doc);
int  editor_book_chapter(void);               /* 0-based, -1 if not a book */
int  editor_book_chapter_count(void);
const char *editor_book_title(void);          /* NULL if none */
const char *editor_book_chapter_title(int chapter);   /* NULL if untitled */
/* Load another chapter, the cursor at its start or end. On failure the
 * current chapter stays (editor_book_error() says why). */
esp_err_t editor_book_goto(int chapter, bool at_end);
/* Why the last book / chapter open failed. */
const char *editor_book_error(void);
/* A file of the active document's book (a picture of an image line),
 * in a new PSRAM buffer the caller frees with heap_caps_free(), or
 * NULL. */
void *editor_book_read_file(const char *name, size_t *len);
/* The file extension of a format, without the dot ("md", ...). */
const char *editor_format_ext(editor_doc_format_t f);

/* Rename a file on the SD card together with its metadata sidecar.
 * Any open document backed by old_path follows the file (and takes the
 * format of the new extension). Fails with ESP_ERR_INVALID_STATE if
 * new_path already exists. */
esp_err_t editor_rename_file(const char *old_path, const char *new_path);

/* Delete a file on the SD card together with its metadata sidecar.
 * Fails with ESP_ERR_INVALID_STATE while a document backed by path is
 * open. The caller decides whether deleting is safe (the file browser
 * only allows it for files already pushed to the Git server). */
esp_err_t editor_delete_file(const char *path);

/* Rename a folder on the SD card (a project); every open document
 * inside it follows. Fails with ESP_ERR_INVALID_STATE if new_dir
 * already exists. */
esp_err_t editor_rename_dir(const char *old_dir, const char *new_dir);

/* True if a document backed by a file inside dir is open. */
bool editor_dir_has_open_doc(const char *dir);
/* Persist per-file metadata (cursor, scroll line, ...) to the
 * sidecar next to the currently-open file. No-op if no file is
 * open. Safe to call repeatedly. */
void editor_save_meta(void);

/* Name of the keyboard layout last used in a document ("" = not known),
 * kept in the same sidecar. Written with the next metadata save. */
#define EDITOR_LAYOUT_NAME_MAX 16
const char *editor_doc_get_layout(const editor_doc_t *doc);
void editor_doc_set_layout(editor_doc_t *doc, const char *name);
const char *editor_get_file_path(void);
bool editor_is_modified(void);
size_t editor_get_cursor(void);
void editor_get_cursor_pos(int *line, int *col);
int editor_get_line_count(void);

/* Reading the text. There is no flat copy of the document: the text
 * stays in the gap buffer, split at the cursor.
 *
 * editor_get_line() returns line line_num (without its '\n') and its
 * length; editor_get_line_off() also its byte offset in the document.
 * The pointer usually points into the gap buffer; the cursor line,
 * which the gap splits, is copied to a per-document scratch buffer.
 * It stays valid until the next edit, cursor move or document switch
 * -- copy the line out before any of those. Do not use pointer
 * arithmetic between two lines: use the offsets. */
const char *editor_get_line(int line_num, size_t *out_len);
const char *editor_get_line_off(int line_num, size_t *out_len, size_t *out_off);
/* Length of the document in bytes. */
size_t editor_get_length(void);
/* Byte at offset off, '\0' at or past the end. */
char editor_char_at(size_t off);
/* The whole text as one contiguous block (not NUL-terminated), for a
 * rare whole-document job (Alt+I statistics). Moves the gap to the end
 * of the text -- a memmove of everything after the cursor -- so call
 * editor_text_end() as soon as possible, with no other editor call in
 * between, to put the cursor back. */
const char *editor_text_begin(size_t *out_len);
void editor_text_end(void);

/* Change marks for caches kept outside the editor (one per UI pane).
 * editor_change_mark_get(slot) returns the lowest byte offset of the
 * active document changed since editor_change_mark_reset(slot), or
 * SIZE_MAX if nothing changed; loading or clearing a document counts
 * as a change at 0. */
#define EDITOR_CHANGE_MARKS 2
void editor_change_mark_reset(int slot);
size_t editor_change_mark_get(int slot);
int editor_get_scroll_line(void);
void editor_set_scroll_line(int line);

/* Change tracking for a whole document, without making it active.
 * editor_doc_epoch() changes whenever the text is replaced as a whole
 * (open, new, close, discard, reload); editor_doc_generation() changes
 * with every edit as well. Used by the Ctrl+T word goal. */
uint32_t editor_doc_epoch(const editor_doc_t *doc);
uint32_t editor_doc_generation(const editor_doc_t *doc);
/* The text of doc as the two halves of its gap buffer (before and after
 * the cursor), without moving the gap. Valid until the next edit of
 * doc. Returns the total length. */
size_t editor_doc_text_parts(const editor_doc_t *doc,
                             const char **a, size_t *a_len,
                             const char **b, size_t *b_len);

/* Raw selection-anchor accessors (logical byte offset; < 0 = none).
 * Used by the split-screen UI to save / restore a per-pane selection. */
int editor_get_sel_anchor(void);
void editor_set_sel_anchor(int anchor);

void editor_move_left(void);
void editor_move_right(void);
void editor_move_up(void);
void editor_move_down(void);
void editor_move_home(void);
void editor_move_end(void);
void editor_move_page_up(int visible_lines);
void editor_move_page_down(int visible_lines);
void editor_move_doc_start(void);
void editor_move_doc_end(void);
void editor_move_word_left(void);
void editor_move_word_right(void);

/* Editing primitives. Return true on success, false if the operation
 * was rejected because the document would exceed the editor buffer. */
bool editor_insert_char(char c);
bool editor_insert_text(const char *text, size_t len);
bool editor_insert_newline(void);
/* Copy up to max bytes immediately before the cursor, stopping at a
 * line break; returns the count (for the input methods). */
size_t editor_peek_before(char *out, size_t max);
/* Replace the del bytes before the cursor with text (input methods). */
bool editor_replace_before(size_t del, const char *text);
void editor_delete_back(void);
/* Ctrl+Backspace / Ctrl+Delete: delete the spaces and the word (or
 * punctuation run) before / after the cursor, within the line. */
void editor_delete_word_back(void);
void editor_delete_word_forward(void);
void editor_delete_forward(void);

void editor_set_cursor(size_t pos);

/* Where editor_open_file() puts the cursor of a document it opens (a
 * reload of the file already shown keeps the cursor): where it was
 * left, where it was when the file was last saved, or at the end. */
typedef enum {
    EDITOR_OPEN_POS_LAST = 0,
    EDITOR_OPEN_POS_SAVED,
    EDITOR_OPEN_POS_END,
} editor_open_pos_t;
void editor_set_open_position(editor_open_pos_t pos);

/* Find / Replace */
int editor_find(const char *needle, size_t from_pos);
esp_err_t editor_replace_range(size_t start, size_t end, const char *replacement);

/* Selection */
bool editor_selection_active(void);
void editor_set_selection_anchor(void);
void editor_clear_selection(void);
void editor_get_selection_range(size_t *start, size_t *end);
bool editor_delete_selection(void);
void editor_select_all(void);

/* Clipboard */
bool editor_copy(void);
bool editor_cut(void);
bool editor_paste(void);
/* Replace the selection (if any) with text, as a paste does; false when
 * it does not fit the buffer (nothing is changed then). */
bool editor_paste_text(const char *text, size_t len);
/* The clipboard's text, or NULL when it is empty or kept in the
 * hidden file on the SD card (a copy too large for memory). Valid
 * until the next copy or cut. */
const char *editor_clipboard_data(size_t *len);

/* Undo / redo. Every edit made through the functions above is kept in
 * the active document's history, grouped into actions -- what one
 * editor_undo() takes back: a run of typing (ended by a line break, a
 * cursor move or editor_undo_seal()), a run of Backspace or Delete, a
 * paste, a cut, a replacement. The last 10 actions are kept, within a
 * memory budget; an edit too large for it clears the history.
 * Replacing the whole text (open, new, close, discard, reload) clears
 * it too. Undo restores the cursor and selection from before the
 * action, redo puts the cursor where the action left it; the modified
 * flag follows (undoing back to the saved text clears it). Both return
 * false when there is nothing to undo / redo, the document is read
 * only, or the text would no longer fit the buffer. */
bool editor_undo(void);
bool editor_redo(void);
bool editor_can_undo(void);
bool editor_can_redo(void);
/* End the current action: the next edit starts a new one (the UI calls
 * it after a pause in typing). */
void editor_undo_seal(void);
/* Make every edit until the matching _end() one action (nestable). */
void editor_undo_group_begin(void);
void editor_undo_group_end(void);

#ifdef __cplusplus
}
#endif
