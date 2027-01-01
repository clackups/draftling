/* Host test of Markdown typing (see run.sh). */
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include "editor.h"
#include "epub.h"
#include "sd_card.h"
#include "esp_heap_caps.h"
#include "editor_format.h"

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

static std::string text()
{
    size_t n;
    const char *p = editor_text_begin(&n);
    std::string s(p, n);
    editor_text_end();
    return s;
}

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s  text=[%s] cursor=%zu\n", __FILE__, __LINE__, \
    #c, text().c_str(), editor_get_cursor()); fails++; } } while (0)

#define NO "\xE2\x84\x96"

static void set(const char *t, size_t cursor)
{
    editor_clear_selection();
    editor_replace_range(0, editor_get_length(), t);
    editor_set_cursor(cursor);
}

static void key(const char *k, bool append_only = false)
{
    if (!md_editor_format.typed(k, append_only)) editor_insert_text(k, strlen(k));
}

/* t with the cursor at its end, then a space */
static std::string spaced(const char *t)
{
    set(t, strlen(t));
    key(" ");
    CHECK(editor_get_cursor() == editor_get_length());
    return text();
}

int main()
{
    editor_init();
    CHECK(spaced(NO) == "# ");
    CHECK(spaced(NO NO) == "## ");
    CHECK(spaced(NO NO NO) == "### ");
    CHECK(spaced(NO NO NO NO) == "#### ");
    CHECK(spaced("a\n" NO NO) == "a\n## ");
    CHECK(spaced("  " NO) == "  # ");
    /* no heading */
    CHECK(spaced(NO NO NO NO NO) == NO NO NO NO NO " ");
    CHECK(spaced("a " NO) == "a " NO " ");
    CHECK(spaced(NO "5") == NO "5 ");
    CHECK(spaced(NO "#") == NO "# ");
    CHECK(spaced("") == " ");
    CHECK(spaced("\xE2\x80\x94") == "\xE2\x80\x94 ");
    /* code blocks */
    CHECK(spaced("```c\n" NO) == "```c\n" NO " ");
    CHECK(spaced("```c\nx\n```\n" NO) == "```c\nx\n```\n# ");
    /* in front of existing text */
    set(NO "Title\nb", 3);
    key(" ");
    CHECK(text() == "# Title\nb" && editor_get_cursor() == 2);
    /* append-only editing */
    set("a\n" NO, 5);
    key(" ", true);
    CHECK(text() == "a\n# ");
    /* undo gives the signs back, redo the hashes */
    set("", 0);
    key(NO); key(NO); key(" "); key("T");
    CHECK(text() == "## T");
    editor_undo();
    CHECK(text() == "## ");
    editor_undo();
    CHECK(text() == NO NO " ");
    key("5");
    CHECK(text() == NO NO " 5");
    editor_undo(); editor_undo();
    CHECK(text() == "");
    printf(fails ? "%d FAILED\n" : "md_edit: all passed\n", fails);
    return fails != 0;
}
