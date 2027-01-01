/* Host test of the undo history in editor.cpp (see run.sh). */
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdarg>
#include <string>
#include "editor.h"
#include "epub.h"
#include "sd_card.h"
#include "esp_heap_caps.h"
extern "C" {
int linux_log_level = 0;
void linux_log(int, const char *, const char *, ...) {}
const char *esp_err_to_name(esp_err_t) { return "err"; }
size_t heap_caps_get_total_size(uint32_t) { return 16u << 20; }
size_t heap_caps_get_free_size(uint32_t) { return 8u << 20; }
epub_book_t *epub_open(const char *, const char **) { return NULL; }
void epub_close(epub_book_t *) {}
char *epub_read_file(epub_book_t *, const char *, size_t *, const char **) { return NULL; }
void epub_set_path(epub_book_t *, const char *) {}
const char *epub_title(const epub_book_t *) { return NULL; }
int epub_chapter_count(const epub_book_t *) { return 0; }
const char *epub_chapter_title(const epub_book_t *, int) { return NULL; }
long epub_chapter_markdown(epub_book_t *, int, char *, size_t, const char **) { return -1; }
esp_err_t sd_card_read_file(const char *, char **, size_t *) { return ESP_FAIL; }
esp_err_t sd_card_write_file(const char *, const char *, size_t) { return ESP_OK; }
esp_err_t sd_card_update_file(const char *, const char *, size_t) { return ESP_OK; }
esp_err_t sd_card_write_file_parts(const char *, const char *, size_t, const char *, size_t) { return ESP_OK; }
bool sd_card_file_exists(const char *) { return false; }
esp_err_t sd_card_delete_file(const char *) { return ESP_OK; }
esp_err_t sd_card_rename(const char *, const char *) { return ESP_OK; }

}
static std::string text() { size_t n; const char *p = editor_text_begin(&n); std::string s(p, n); editor_text_end(); return s; }
static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s  text=[%.40s] len=%zu undo=%d redo=%d\n", __FILE__, __LINE__, #c, text().c_str(), text().size(), editor_can_undo(), editor_can_redo()); fails++; } } while (0)
static void type(const char *s) { for (; *s; s++) { char b[2] = {*s, 0}; editor_insert_text(b, 1); } }

int main() {
    editor_init();
    editor_doc_t *d = editor_doc_acquire(NULL); (void)d;
    /* 1. a typing run is one action */
    type("hello");
    CHECK(text() == "hello" && editor_is_modified());
    CHECK(editor_undo()); CHECK(text() == "" && !editor_is_modified());
    CHECK(!editor_undo());
    CHECK(editor_redo()); CHECK(text() == "hello" && editor_get_cursor() == 5 && editor_is_modified());
    CHECK(!editor_redo());
    /* 2. a line break starts a new action */
    type("\nworld");
    CHECK(editor_undo()); CHECK(text() == "hello");
    CHECK(editor_redo()); CHECK(text() == "hello\nworld");
    /* 3. a cursor move starts a new action */
    editor_set_cursor(5); type("!!");
    CHECK(text() == "hello!!\nworld");
    CHECK(editor_undo()); CHECK(text() == "hello\nworld" && editor_get_cursor() == 5);
    /* 4. new edit drops the redo */
    type("?"); CHECK(!editor_can_redo());
    CHECK(editor_undo()); CHECK(text() == "hello\nworld");
    /* 5. a Backspace run, then a Delete run */
    editor_set_cursor(5);
    editor_delete_back(); editor_delete_back(); editor_delete_back();
    CHECK(text() == "he\nworld");
    editor_delete_forward(); editor_delete_forward();
    CHECK(text() == "heorld");
    CHECK(editor_undo()); CHECK(text() == "he\nworld" && editor_get_cursor() == 2);
    CHECK(editor_undo()); CHECK(text() == "hello\nworld" && editor_get_cursor() == 5);
    CHECK(editor_redo()); CHECK(text() == "he\nworld");
    CHECK(editor_redo()); CHECK(text() == "heorld");
    CHECK(editor_undo()); CHECK(editor_undo());
    /* 6. typing over a selection is one action, undo restores the selection */
    editor_set_cursor(0); editor_set_selection_anchor(); editor_set_cursor(5);
    editor_delete_selection(); type("HEY");
    CHECK(text() == "HEY\nworld");
    CHECK(editor_undo()); CHECK(text() == "hello\nworld" && editor_selection_active());
    { size_t a, b; editor_get_selection_range(&a, &b); CHECK(a == 0 && b == 5); }
    editor_clear_selection();
    /* 7. paste replacing a selection is one action and is not merged with typing */
    editor_set_cursor(6); editor_set_selection_anchor(); editor_set_cursor(11);
    editor_paste_text("there", 5);
    type("!");
    CHECK(text() == "hello\nthere!");
    CHECK(editor_undo()); CHECK(text() == "hello\nthere");
    CHECK(editor_undo()); CHECK(text() == "hello\nworld");
    /* 8. replace_range is its own action */
    editor_replace_range(0, 5, "howdy");
    CHECK(text() == "howdy\nworld");
    CHECK(editor_undo()); CHECK(text() == "hello\nworld");
    /* 9. save state */
    editor_set_cursor(11);
    type(" x");
    editor_save_file_as("/sdcard/t.md");
    CHECK(!editor_is_modified());
    type("y");
    CHECK(editor_is_modified());
    CHECK(editor_undo()); CHECK(!editor_is_modified() && text() == "hello\nworld x");
    CHECK(editor_undo()); CHECK(editor_is_modified() && text() == "hello\nworld");
    CHECK(editor_redo()); CHECK(!editor_is_modified());
    /* 10. only the last 10 actions */
    editor_new_file();
    CHECK(!editor_can_undo());
    for (int i = 0; i < 12; i++) { type("\n"); type("a"); }   /* 12 lines: 12 actions */
    int n = 0; while (editor_undo()) n++;
    CHECK(n == 10); CHECK(text() == "\na\na");
    while (editor_redo()) {}
    CHECK(text().size() == 24);
    /* 11. input method: replace_before inside a typing run */
    editor_new_file();
    type("x"); editor_replace_before(1, "\xC3\xA9"); type("t"); editor_replace_before(1, "u");
    CHECK(text() == "\xC3\xA9u");
    CHECK(editor_undo()); CHECK(text() == "");
    CHECK(editor_redo()); CHECK(text() == "\xC3\xA9u");
    /* 12. cut, then undo */
    editor_new_file(); type("abcdef");
    editor_set_cursor(1); editor_set_selection_anchor(); editor_set_cursor(4);
    editor_cut(); type("Z");
    CHECK(text() == "aZef");
    CHECK(editor_undo()); CHECK(text() == "aef");
    CHECK(editor_undo()); CHECK(text() == "abcdef");
    /* 13. too large for the history: cleared, the text stays */
    editor_new_file();
    std::string big(700 * 1024, 'q');
    editor_insert_text(big.c_str(), big.size());   /* one insertion too large */
    CHECK(text().size() == big.size() && !editor_can_undo() && editor_is_modified());
    type("k");
    CHECK(editor_undo()); CHECK(text().size() == big.size() && editor_is_modified());
    CHECK(!editor_can_undo());
    /* a large deletion of a smaller document that does fit */
    editor_new_file();
    std::string mid(200 * 1024, 'm');
    editor_paste_text(mid.c_str(), mid.size());
    editor_select_all(); editor_delete_selection();
    CHECK(text() == "");
    CHECK(editor_undo()); CHECK(text() == mid);
    CHECK(editor_undo()); CHECK(text() == "");
    /* 14. Ctrl+Backspace: word and spaces before the cursor, line break */
    editor_new_file(); type("one two  \n th\xC3\xA9");
    editor_delete_word_back(); CHECK(text() == "one two  \n ");
    editor_delete_word_back(); CHECK(text() == "one two  \n");
    editor_delete_word_back(); CHECK(text() == "one two  ");
    editor_delete_word_back(); CHECK(text() == "one ");
    editor_delete_back();      CHECK(text() == "one");
    editor_delete_word_back(); CHECK(text() == "");
    editor_delete_word_back(); CHECK(text() == "");
    CHECK(editor_undo()); CHECK(text() == "one two  \n th\xC3\xA9" && editor_get_cursor() == 15);
    /* 15. Ctrl+Left / Right stop at word and punctuation runs, as in
     * desktop text fields (issue 124) */
    struct { const char *t; size_t from; bool right; size_t to; } mv[] = {
        { "hello world",      0, true,  5 },
        { "hello world",     11, false, 6 },
        { "Hello! World!",    0, true,  5 },
        { "Hello! World!",    5, true,  6 },
        { "Hello! World!",    6, true, 12 },
        { "Hello! World!",   13, false, 12 },
        { "Hello! World!!!", 15, false, 12 },
        { "Hello! World!!!", 12, false,  7 },
        { "Hello! World!!!",  7, false,  5 },
        { "foo_bar2 x",       0, true,  8 },
        { "a-b",              0, true,  1 },
        { "a-b",              1, true,  2 },
        { "one\n  two",       3, true,  9 },
        { "one\n  two",       6, false, 0 },
        { "\xD1\x81\xD0\xBB\xD0\xBE\xD0\xB2\xD0\xBE, x", 0, true, 10 },
    };
    for (auto &m : mv) {
        editor_new_file(); type(m.t); editor_set_cursor(m.from);
        if (m.right) editor_move_word_right(); else editor_move_word_left();
        if (editor_get_cursor() != m.to) {
            printf("FAIL word %s [%s] from %zu: %zu, want %zu\n", m.right ? "right" : "left",
                   m.t, m.from, editor_get_cursor(), m.to);
            fails++;
        }
    }
    /* 16. Ctrl+Backspace / Ctrl+Delete delete what the moves pass over,
     * within the line */
    editor_new_file(); type("Hello! World!!!");
    editor_delete_word_back(); CHECK(text() == "Hello! World");
    editor_delete_word_back(); CHECK(text() == "Hello! ");
    editor_delete_word_back(); CHECK(text() == "Hello");
    editor_new_file(); type("Hello! World\n  next"); editor_set_cursor(0);
    editor_delete_word_forward(); CHECK(text() == "! World\n  next" && editor_get_cursor() == 0);
    editor_delete_word_forward(); CHECK(text() == " World\n  next");
    editor_delete_word_forward(); CHECK(text() == "\n  next");
    editor_delete_word_forward(); CHECK(text() == "  next");
    editor_delete_word_forward(); CHECK(text() == "");
    editor_delete_word_forward(); CHECK(text() == "");
    CHECK(editor_undo()); CHECK(text() == "Hello! World\n  next" && editor_get_cursor() == 0);
    editor_new_file(); type("ab  \ncd"); editor_set_cursor(2);
    editor_delete_word_forward(); CHECK(text() == "ab\ncd");
    /* long Backspace / Delete runs (the operation's buffer grows in
     * front / behind, past 64 KB), mixed, then typing into the run */
    {
        std::string big;
        for (int i = 0; big.size() < 300000; i++) big += (char)('a' + i % 26), big += (i % 61 ? "" : "\n");
        editor_new_file(); editor_insert_text(big.data(), big.size()); editor_undo_seal();
        editor_set_cursor(200000);
        for (int i = 0; i < 100000; i++) editor_delete_back();
        CHECK(text() == big.substr(0, 100000) + big.substr(200000));
        CHECK(editor_undo()); CHECK(text() == big && editor_get_cursor() == 200000);
        CHECK(editor_redo()); CHECK(text() == big.substr(0, 100000) + big.substr(200000));
        CHECK(editor_undo());
        editor_set_cursor(50000);
        for (int i = 0; i < 90000; i++) editor_delete_forward();
        CHECK(text() == big.substr(0, 50000) + big.substr(140000));
        CHECK(editor_undo()); CHECK(text() == big && editor_get_cursor() == 50000);
        /* Backspaces, then typing, then Backspace into the typed text */
        editor_set_cursor(1000); editor_undo_seal();
        for (int i = 0; i < 300; i++) editor_delete_back();
        type("xyz"); editor_delete_back(); editor_delete_back();
        for (int i = 0; i < 200; i++) editor_delete_back();
        CHECK(text() == big.substr(0, 501) + big.substr(1000));
        CHECK(editor_undo()); CHECK(text() == big.substr(0, 700) + "xyz" + big.substr(1000));
        CHECK(editor_undo()); CHECK(text() == big.substr(0, 700) + big.substr(1000));
        CHECK(editor_undo()); CHECK(text() == big && editor_get_cursor() == 1000);
    }
    printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails != 0;
}
