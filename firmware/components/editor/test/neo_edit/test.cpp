/* Host test of NEO's editing gestures and typing rules (see run.sh). */
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include "editor.h"
#include "epub.h"
#include "sd_card.h"
#include "esp_heap_caps.h"
#include "editor_format.h"
#include "neo_editor.h"
#include "neo_typing.h"
#include "neo_html.h"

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

static bool g_story = true;
static int g_split = -1;
static const char *g_lang = "";
static bool g_glyphs = true;
static bool host_story(void) { return g_story; }
static void host_split(int line) { g_split = line; }
static const char *host_lang(void) { return g_lang; }
static bool host_glyph(uint32_t cp) { return g_glyphs || cp < 0x2000; }

static const editor_format_t &F = neo_editor_format;

static void set(const char *t, size_t cursor)
{
    editor_clear_selection();
    editor_replace_range(0, editor_get_length(), t);
    editor_set_cursor(cursor);
}

static void enter(bool shift = false)
{
    if (!F.handle_enter(shift, false)) editor_insert_newline();
}

static void key(const char *k)
{
    if (!F.typed(k, false)) editor_insert_text(k, strlen(k));
}

static void bs(bool fwd = false)
{
    if (!F.handle_delete(fwd, false)) {
        if (fwd) editor_delete_forward();
        else editor_delete_back();
    }
}

static bool rule(const char *before, const char *k, const char *lang, std::string *out,
                 size_t *del = NULL, unsigned flags = 0)
{
    neo_typed_t r;
    if (!neo_typing_rule(before, strlen(before), k, lang, NULL, 0, flags, &r)) return false;
    *out = r.out;
    if (del) *del = r.del;
    return true;
}

int main()
{
    editor_init();
    editor_doc_acquire(NULL);
    static const neo_editor_host_t host = { host_story, host_split, host_lang, host_glyph };
    neo_editor_set_host(&host);

    /* 1. at the end: Enter, Enter = a section break, Enter = new chapter */
    set("Hello", 5);
    enter();
    CHECK(text() == "Hello\n" && editor_get_cursor() == 6);
    enter();
    CHECK(text() == "Hello\n***\n" && editor_get_cursor() == 10);
    g_split = -1;
    enter();
    CHECK(g_split == 2 && text() == "Hello\n***\n");

    /* 2. inside the text: the run of Enters counts */
    set("abcdef", 3);
    enter();
    CHECK(text() == "abc\ndef" && editor_get_cursor() == 4);
    enter();
    CHECK(text() == "abc\n***\ndef" && editor_get_cursor() == 8);
    g_split = -1;
    enter();
    CHECK(g_split == 2);

    /* 3. a fresh Enter at a paragraph's start is only a new line; the
     *    next one turns the empty paragraph above into a break */
    set("abc\ndef", 4);
    enter();
    CHECK(text() == "abc\n\ndef" && editor_get_cursor() == 5);
    enter();
    CHECK(text() == "abc\n***\ndef" && editor_get_cursor() == 8);

    /* 4. a moved cursor ends the run */
    set("abcdef", 3);
    enter();
    editor_set_cursor(1);
    editor_set_cursor(4);
    key("x");
    editor_delete_back();
    enter();
    CHECK(text() == "abc\n\ndef");

    /* 5. on a page (not a story chapter) Enter is a new line */
    g_story = false;
    set("To Mum", 6);
    enter();
    enter();
    CHECK(text() == "To Mum\n\n");
    g_story = true;

    /* 6. Enter on a section break does nothing */
    set("a\n***\nb", 3);
    enter();
    CHECK(text() == "a\n***\nb");

    /* 7. Shift+Enter: flush paragraphs */
    set("Hello", 5);
    enter(true);
    CHECK(text() == "Hello\n{class=\"flush\"}" && editor_get_cursor() == text().size());
    key("W");
    enter(true);
    CHECK(text() == "Hello\n{class=\"flush\"}W\n{class=\"flush\"}");
    set("Hello", 0);
    enter(true);
    CHECK(text() == "{class=\"flush\"}Hello" && editor_get_cursor() == 15);
    set("{style=\"x\"}Hello world", 16);
    enter(true);
    CHECK(text() == "{style=\"x\"}Hello\n{style=\"x\" class=\"flush\"} world");
    set("a\n***\nb", 3);
    enter(true);
    CHECK(text() == "a\n***\nb");

    /* 8. Enter in a flush / poetry paragraph steps back into prose */
    set("{class=\"flush\"}", 15);
    enter();
    CHECK(text() == "" && editor_get_cursor() == 0);
    set("{style=\"x\" class=\"poetry flush\"}", 32);
    enter();
    CHECK(text() == "{style=\"x\"}");
    set("{class=\"flush\"}abc", 18);
    enter();
    CHECK(text() == "{class=\"flush\"}abc\n");

    /* 9. Backspace at a flush paragraph's start makes it prose */
    set("x\n{class=\"flush\"}abc", 17);
    bs();
    CHECK(text() == "x\nabc" && editor_get_cursor() == 2);

    /* 10. section breaks go whole */
    set("a\n***\nb", 4);
    bs();
    CHECK(text() == "a\nb" && editor_get_cursor() == 1);
    set("a\n***\nb", 4);
    bs(true);
    CHECK(text() == "a\nb" && editor_get_cursor() == 2);
    set("a\n***\nb", 6);
    bs();
    CHECK(text() == "a\nb" && editor_get_cursor() == 2);
    set("a\n***\nb", 1);
    bs(true);
    CHECK(text() == "a\nb" && editor_get_cursor() == 1);
    set("a\nb", 2);
    bs();
    CHECK(text() == "ab");
    /* a "***" inside a paragraph (after a line break) is text */
    set("a\\\n***\nb", 7);
    bs();
    CHECK(text() == "a\\\n***b");

    /* 11. typing aids on the editor */
    set("a-", 2);
    key("-");
    CHECK(text() == "a\xE2\x80\x94");
    set("", 0);
    key("\"");
    CHECK(text() == "\xE2\x80\x9C");
    set("so i", 4);
    key(" ");
    CHECK(text() == "so I ");
    set("Done. ", 6);
    key("t");
    CHECK(text() == "Done. T");
    set("*word*", 6);
    key("\"");
    CHECK(text() == "*word*\xE2\x80\x9D");
    set("{class=\"poetry\"}", 16);
    key("h");
    CHECK(text() == "{class=\"poetry\"}h");
    set("x\\\nhe said ", 11);   /* the paragraph goes on from the line above */
    key("y");
    CHECK(text() == "x\\\nhe said y");
    set("Espere -", 8);
    enter();
    CHECK(text() == "Espere \xE2\x80\x93\n");
    g_glyphs = false;
    set("a-", 2);
    key("-");
    CHECK(text() == "a--");
    g_glyphs = true;
    g_lang = "de";
    set("", 0);
    key("\"");
    CHECK(text() == "\xC2\xBB");
    g_lang = "";

    /* 12. the rules alone */
    std::string o;
    size_t del = 0;
    CHECK(rule("wait..", ".", NULL, &o, &del) && o == "\xE2\x80\xA6" && del == 2);
    CHECK(rule("Ja-", "-", "de", &o) && o == "\xE2\x80\x93");
    CHECK(rule("Ja\xE2\x80\x93", "-", "de", &o, &del) && o == "\xE2\x80\x94" && del == 3);
    CHECK(rule("don", "'", NULL, &o) && o == "\xE2\x80\x99");
    CHECK(rule("He said \xE2\x80\x9CHi", "\"", NULL, &o) && o == "\xE2\x80\x9D");
    CHECK(!rule("Mr. ", "s", NULL, &o));
    CHECK(!rule("e.g. ", "x", NULL, &o));
    CHECK(rule("- ", "O", "pt", &o, &del) && o == "\xE2\x80\x94 O" && del == 2);
    CHECK(rule("-", "h", "es", &o) && o == "\xE2\x80\x94H");
    CHECK(rule("Oui ", "!", "fr", &o, &del) && o == "\xE2\x80\xAF!" && del == 1);
    CHECK(rule("", "\"", "fr", &o) && o == "\xC2\xAB\xE2\x80\xAF");
    CHECK(rule("", "i", "tr", &o) && o == "\xC4\xB0");
    CHECK(rule("", "\xD0\xB0", "ru", &o) && o == "\xD0\x90");
    CHECK(!rule("", "h", NULL, &o, NULL, NEO_TYPE_NO_CAPS));
    CHECK(!rule("1", "-", NULL, &o));
    CHECK(!rule("x", "\xFF", NULL, &o));
    {
        /* a book written in guillemets keeps them */
        neo_typed_t r;
        const char *ch = "\xC2\xBBHallo\xC2\xAB und \xC2\xBBJa\xC2\xAB";
        CHECK(neo_typing_rule("", 0, "\"", "en", ch, strlen(ch), 0, &r) &&
              !strcmp(r.out, "\xC2\xBB"));
    }


    /* 13. style keys */
    auto sel = [](size_t a, size_t b) {
        editor_clear_selection();
        editor_set_cursor(a);
        editor_set_selection_anchor();
        editor_set_cursor(b);
    };
    auto seltext = []() {
        size_t a, b;
        editor_get_selection_range(&a, &b);
        return text().substr(a, b - a);
    };
    set("one two three", 0);
    sel(4, 7);
    CHECK(!neo_toggle_style('b', false));
    CHECK(text() == "one **two** three" && seltext() == "two");
    CHECK(!neo_toggle_style('b', false));
    CHECK(text() == "one two three" && seltext() == "two");
    sel(0, 7);
    neo_toggle_style('i', false);
    CHECK(text() == "*one two* three");
    sel(5, 15);   /* "two three": partly italic -> all italic */
    neo_toggle_style('i', false);
    CHECK(text() == "*one two three*");
    sel(5, 8);    /* "two": remove italic from the middle */
    neo_toggle_style('i', false);
    CHECK(text() == "*one *two* three*");
    {   /* and the HTML says so */
        size_t hl;
        std::string t = text();
        char *h = neo_text_to_html(t.data(), t.size(), &hl);
        CHECK(h && std::string(h) == "<p><i>one </i>two<i> three</i></p>");
        free(h);
    }
    set("**bold** text", 0);
    sel(2, 6);
    neo_toggle_style('i', false);
    CHECK(text() == "***bold*** text");
    {
        size_t hl;
        std::string t = text();
        char *h = neo_text_to_html(t.data(), t.size(), &hl);
        CHECK(h && std::string(h) == "<p><b><i>bold</i></b> text</p>");
        free(h);
    }
    /* no selection: the word at the cursor */
    set("say hello now", 6);
    neo_toggle_style('u', false);
    CHECK(text() == "say _hello_ now");
    /* no word: a pair to type into, then out of it */
    set("x ", 2);
    neo_toggle_style('b', false);
    CHECK(text() == "x ****" && editor_get_cursor() == 4);
    key("y");
    neo_toggle_style('b', false);
    CHECK(text() == "x **y**" && editor_get_cursor() == 7);
    set("x ", 2);
    neo_toggle_style('i', false);
    CHECK(text() == "x **" && editor_get_cursor() == 3);
    neo_toggle_style('i', false);   /* the empty pair goes */
    CHECK(text() == "x " && editor_get_cursor() == 2);
    set("x ****", 4);
    neo_toggle_style('b', false);
    CHECK(text() == "x " && editor_get_cursor() == 2);
    set("x *y*", 4);                   /* out of an italic pair */
    neo_toggle_style('i', false);
    CHECK(text() == "x *y*" && editor_get_cursor() == 5);
    /* several paragraphs; the prefix and a section break are left alone */
    set("{class=\"flush\"}ab\n***\ncd", 0);
    sel(15, 24);
    neo_toggle_style('s', false);
    CHECK(text() == "{class=\"flush\"}~~ab~~\n***\n~~cd~~");
    /* a lone ~ next to a new marker is escaped */
    set("a~b", 0);
    sel(1, 3);
    neo_toggle_style('s', false);
    CHECK(text() == "a~~\\~b~~");
    /* a paragraph going on after a break keeps its state */
    set("*a\\\nb* c", 0);
    sel(4, 5);
    neo_toggle_style('i', false);
    CHECK(text() == "*a\\\n*b c");
    CHECK(neo_toggle_style('b', true) != NULL);
    /* undo takes the whole change back */
    set("one two", 0);
    editor_undo_seal();
    sel(0, 7);
    neo_toggle_style('b', false);
    CHECK(text() == "**one two**");
    CHECK(editor_undo() && text() == "one two");

    if (fails) {
        printf("%d check(s) failed\n", fails);
        return 1;
    }
    printf("neo_edit: all checks passed\n");
    return 0;
}
