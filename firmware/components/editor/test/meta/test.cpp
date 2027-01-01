/* Host test of the sidecar (see run.sh). */
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdarg>
#include <string>
#include <unistd.h>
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
esp_err_t sd_card_write_file_parts(const char *p, const char *a, size_t al, const char *b, size_t bl)
{
    FILE *f = fopen(p, "wb");
    if (!f) return ESP_FAIL;
    fwrite(a, 1, al, f);
    fwrite(b, 1, bl, f);
    fclose(f);
    return ESP_OK;
}
esp_err_t sd_card_write_file(const char *p, const char *d, size_t n) { return sd_card_write_file_parts(p, d, n, "", 0); }
esp_err_t sd_card_update_file(const char *p, const char *d, size_t n) { return sd_card_write_file_parts(p, d, n, "", 0); }
bool sd_card_file_exists(const char *p) { return access(p, F_OK) == 0; }
esp_err_t sd_card_read_file(const char *p, char **out, size_t *n)
{
    FILE *f = fopen(p, "rb");
    if (!f) return ESP_FAIL;
    *out = (char *)calloc(1, 4096);
    *n = fread(*out, 1, 4095, f);
    fclose(f);
    return ESP_OK;
}
esp_err_t sd_card_delete_file(const char *p) { return unlink(p) ? ESP_FAIL : ESP_OK; }
esp_err_t sd_card_rename(const char *a, const char *b) { return rename(a, b) ? ESP_FAIL : ESP_OK; }

}

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static std::string dir;
static std::string at(const char *n) { return dir + "/" + n; }
static void put(const std::string &p, const char *t) { sd_card_write_file(p.c_str(), t, strlen(t)); }
static std::string get(const std::string &p)
{
    char *d = NULL;
    size_t n = 0;
    if (sd_card_read_file(p.c_str(), &d, &n) != ESP_OK) return "(none)";
    std::string s(d, n);
    free(d);
    return s;
}
static std::string layout() { return editor_doc_get_layout(editor_get_active()); }

int main()
{
    char tmpl[] = "/tmp/metaXXXXXX";
    dir = mkdtemp(tmpl);
    std::string a = at("a.md"), b = at("b.md"), am = at(".a.md.meta"), bm = at(".b.md.meta");
    put(a, "hello\nworld");
    put(b, "text");
    editor_init();
    editor_doc_t *d = editor_get_active();
    CHECK(d && editor_open_file(a.c_str()) == ESP_OK && layout() == "");
    /* only looked at: no sidecar */
    editor_save_meta();
    CHECK(get(am) == "(none)");
    /* no layout known: no line */
    editor_set_cursor(3);
    editor_save_meta();
    CHECK(get(am).find("cursor=3\n") == 0);
    /* not written again until something changes, also after a reopen */
    put(am, "cursor=3\nscroll=0\nsaved_cursor=-1\nsaved_scroll=-1\n");
    CHECK(editor_open_file(a.c_str()) == ESP_OK && editor_get_cursor() == 3);
    unlink(am.c_str());
    editor_close_file();
    CHECK(get(am) == "(none)");
    CHECK(editor_open_file(a.c_str()) == ESP_OK);
    editor_set_cursor(4);
    editor_save_meta();
    CHECK(get(am).find("layout=") == std::string::npos);
    /* written, and read back with the cursor */
    editor_doc_set_layout(d, "UA");
    editor_set_cursor(7);
    editor_close_file();
    CHECK(layout() == "");
    CHECK(get(am).find("layout=UA\n") != std::string::npos);
    CHECK(editor_open_file(b.c_str()) == ESP_OK && layout() == "");
    CHECK(editor_open_file(a.c_str()) == ESP_OK && layout() == "UA" && editor_get_cursor() == 7);
    /* a reload keeps the one in use, saved or not */
    editor_doc_set_layout(d, "HR/SI");
    CHECK(editor_reload_path(a.c_str()) == ESP_OK && layout() == "HR/SI");
    editor_insert_text("x", 1);
    editor_discard_changes();
    CHECK(layout() == "HR/SI");
    CHECK(editor_save_file() == ESP_OK);
    CHECK(get(am).find("layout=HR/SI\n") != std::string::npos);
    /* two documents, each its own */
    editor_doc_t *e = editor_doc_acquire(b.c_str());
    CHECK(e && e != d && layout() == "");
    editor_doc_set_layout(e, "FR");
    editor_doc_release(e);
    CHECK(get(bm).find("layout=FR\n") != std::string::npos);
    CHECK(std::string(editor_doc_get_layout(d)) == "HR/SI");
    e = editor_doc_acquire(b.c_str());
    CHECK(layout() == "FR");
    /* a new document, and a sidecar with a name that is too long */
    editor_new_file();
    CHECK(layout() == "");
    editor_doc_set_layout(e, "a-name-longer-than-15");
    CHECK(layout() == "");
    put(bm, "cursor=2\nlayout=a-name-longer-than-15\n");
    CHECK(editor_open_file(b.c_str()) == ESP_OK && layout() == "" && editor_get_cursor() == 2);
    for (const std::string &p : { a, b, am, bm }) unlink(p.c_str());
    rmdir(dir.c_str());
    printf(fails ? "%d FAILED\n" : "meta: all passed\n", fails);
    return fails != 0;
}
