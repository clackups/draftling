// Host test of neo_html.cpp and neo_json.cpp.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include "neo_html.h"
#include "neo_json.h"
#include "neo_lib.h"
#include "sd_card.h"
#include <unistd.h>
#include <sys/stat.h>

static int fails = 0;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "  CHECK failed %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static std::string to_text(const std::string &h, bool inl = false)
{
    size_t n = 0;
    char *t = neo_html_to_text(h.data(), h.size(), inl, &n);
    std::string r(t, n);
    free(t);
    return r;
}
static std::string to_html(const std::string &t)
{
    size_t n = 0;
    char *h = neo_text_to_html(t.data(), t.size(), &n);
    std::string r(h, n);
    free(h);
    return r;
}
static std::string plain(const std::string &t, const char *sep = NULL)
{
    size_t n = 0, *map = NULL;
    char *p = neo_text_to_plain(t.data(), t.size(), sep, &map, &n);
    std::string r(p, n);
    CHECK(map && map[n] == t.size());
    for (size_t i = 0; i < n; i++) CHECK(map[i] <= t.size());
    free(p);
    free(map);
    return r;
}
static void roundtrip(const std::string &h, const std::string &want_text)
{
    std::string t = to_text(h);
    if (t != want_text) fprintf(stderr, "  text:  [%s]\n  want:  [%s]\n", t.c_str(), want_text.c_str());
    CHECK(t == want_text);
    std::string h2 = to_html(t);
    if (h2 != h) fprintf(stderr, "  html:  [%s]\n  orig:  [%s]\n", h2.c_str(), h.c_str());
    CHECK(h2 == h);
}

int main()
{
    fprintf(stderr, "== chapters\n");
    roundtrip("<p>One</p><p><br></p><p>Two</p>", "One\n\nTwo");
    roundtrip("<p class=\"scene-break\">***</p>", "***");
    roundtrip("<p>a <i>b</i> <b>c</b> <u>d</u> <s>e</s></p>", "a *b* **c** _d_ ~~e~~");
    roundtrip("<p><b><i>both</i></b></p>", "***both***");
    roundtrip("<p>line<br>next</p>", "line\\\nnext");
    roundtrip("<p>a<br></p>", "a\\\n");
    roundtrip("<p>5 * 3 = x_y ~ {z} \\ &amp; &lt;&gt;&nbsp;</p>",
              "5 \\* 3 = x\\_y \\~ \\{z} \\\\ & <>\xC2\xA0");
    roundtrip("<p>***</p>", "\\*\\*\\*");
    roundtrip("<p class=\"poetry\">verse</p>", "{class=\"poetry\"}verse");
    roundtrip("<p style=\"text-align: center;\" data-sec-id=\"x\">mid</p>",
              "{style=\"text-align: center;\" data-sec-id=\"x\"}mid");
    roundtrip("<p class=\"scene-break\" data-sec-id=\"s1\">***</p>", "{class=\"scene-break\" data-sec-id=\"s1\"}***");
    roundtrip("<p>Note<span class=\"fn\" contenteditable=\"false\" data-note=\"a &quot;b&quot; }\">\xE2\x80\x8B</span>.</p>",
              "Note{^a \"b\" \\}}.");
    roundtrip("<p>x<span class=\"ph-mark\" data-sid=\"s-abc\" contenteditable=\"false\">\xE2\x9A\x91</span> y</p>",
              "x{!s-abc} y");
    roundtrip("<p>a <span style=\"color: red;\">red</span> b</p>", "a {<span style=\"color: red;\">}red{</span>} b");
    roundtrip("<p><i style=\"x\">odd</i></p>", "{<i style=\"x\">}odd{</i>}");
    roundtrip("<p>&copy;</p>", "{&copy;}");
    roundtrip("<div class=\"x\"><p>in</p></div><p>out</p>", "{=html}<div class=\"x\"><p>in</p></div>\nout");
    roundtrip("<p><br></p>", "");
    roundtrip("<p><br></p><p><br></p>", "\n");

    /* normalised forms */
    CHECK(to_text("<p><strong>s</strong> <em>e</em> <del>d</del></p>") == "**s** *e* ~~d~~");
    CHECK(to_html("**s** *e* ~~d~~") == "<p><b>s</b> <i>e</i> <s>d</s></p>");
    CHECK(to_text("<p><b><b>x</b></b></p>") == "**x**");
    CHECK(to_text("<p>a\nb</p>") == "a{&#10;}b");
    CHECK(to_html("a{&#10;}b") == "<p>a&#10;b</p>");
    CHECK(to_text("<p></p>") == "");
    CHECK(to_text("\n<p>a</p>\n<p>b</p>\n") == "a\nb");
    CHECK(to_text("") == "");
    CHECK(to_html("") == "<p><br></p>");
    CHECK(to_html("a\n") == "<p>a</p><p><br></p>");
    /* styles crossing each other come out nested */
    CHECK(to_html("**a *b** c*") == "<p><b>a <i>b</i></b><i> c</i></p>");
    /* unclosed markers end with the paragraph */
    CHECK(to_html("**open\nnext") == "<p><b>open</b></p><p>next</p>");
    /* a lone { or \ stays */
    CHECK(to_html("{x \\q") == "<p>{x \\q</p>");
    /* malformed HTML does not crash */
    CHECK(!to_text("<p><b>x</i>").empty());
    to_text("<p");
    to_text("<p>a<span class=\"fn\" data-note=\"x\">");
    to_text("<<<>>>&&&;;<!--");
    to_text("<p>&#xFFFFFFFF;&#0;&#;</p>");
    std::string deep;
    for (int i = 0; i < 100; i++) deep += "<span>";
    to_text("<p>" + deep + "x</p>");

    fprintf(stderr, "== fragments and cuts\n");
    {
        std::string t = "Hello **big wide** world\nNext *para* here";
        size_t s = t.find("wide"), e = t.find("world") + 5;
        size_t n;
        char *f = neo_text_fragment_html(t.data(), t.size(), &s, &e, &n);
        CHECK(std::string(f) == "<b>wide</b> world");
        free(f);
        char glue[12];
        neo_text_cut_glue(t.data(), t.size(), s, e, glue);
        CHECK(std::string(glue) == "**");
        /* the cut text with the glue keeps "big" bold */
        std::string cut = t.substr(0, s) + glue + t.substr(e);
        CHECK(to_html(cut) == "<p>Hello <b>big </b></p><p>Next <i>para</i> here</p>");

        s = t.find("world");
        e = t.find("para") + 2;
        f = neo_text_fragment_html(t.data(), t.size(), &s, &e, &n);
        CHECK(std::string(f) == "<p>world</p><p>Next <i>pa</i></p>");
        free(f);
        /* an end inside a marker moves past it */
        s = 0;
        e = t.find("**") + 1;
        f = neo_text_fragment_html(t.data(), t.size(), &s, &e, &n);
        CHECK(e == t.find("**") + 2);
        free(f);

        std::string a = "{class=\"poetry\"}verse one\nverse two";
        s = a.find("one");
        e = a.size();
        f = neo_text_fragment_html(a.data(), a.size(), &s, &e, &n);
        CHECK(std::string(f) == "<p class=\"poetry\">one</p><p>verse two</p>");
        free(f);
    }
    /* inline darling html back to text */
    CHECK(to_text("<b>wide</b> world", true) == "**wide** world");
    CHECK(to_text("a<br>b", true) == "a\\\nb");

    fprintf(stderr, "== plain text\n");
    CHECK(plain("One *two*\n***\n{class=\"p\"}x{^n}y{!s}\\*") ==
          "One two***x\xE2\x80\x8By\xE2\x9A\x91*");
    CHECK(plain("a\\\nb\nc", "\n") == "ab\nc");
    CHECK(plain("{=html}<div>a &amp; b</div>") == "a & b");
    CHECK(plain("") == "");
    {
        std::string t = "ab\n**cd**";
        size_t n, *map;
        char *p = neo_text_to_plain(t.data(), t.size(), NULL, &map, &n);
        CHECK(std::string(p) == "abcd");
        CHECK(map[2] == t.find("cd") && map[3] == t.find("cd") + 1);
        free(p);
        free(map);
    }

    fprintf(stderr, "== json\n");
    {
        const char *src =
            "{\n  \"id\": \"book-x\",\n  \"title\": \"T\\u00e9 \\\"q\\\" \\ud83d\\ude00\",\n"
            "  \"wordGoal\": 0,\n  \"ratio\": 1.5e3,\n  \"chapterOrder\": [\n    \"ch-1\",\n    \"ch-2\"\n  ],\n"
            "  \"tabNames\": {},\n  \"x\": [],\n  \"t\": true,\n  \"n\": null,\n  \"ctl\": \"a\\u0001\\n\"\n}";
        nj_t *v = nj_parse(src, strlen(src));
        CHECK(v != NULL);
        if (v) {
            CHECK(std::string(nj_str(nj_get(v, "title"))) == "T\xC3\xA9 \"q\" \xF0\x9F\x98\x80");
            size_t n;
            char *out = nj_dump(v, &n);
            const char *want =
                "{\n  \"id\": \"book-x\",\n  \"title\": \"T\xC3\xA9 \\\"q\\\" \xF0\x9F\x98\x80\",\n"
                "  \"wordGoal\": 0,\n  \"ratio\": 1.5e3,\n  \"chapterOrder\": [\n    \"ch-1\",\n    \"ch-2\"\n  ],\n"
                "  \"tabNames\": {},\n  \"x\": [],\n  \"t\": true,\n  \"n\": null,\n  \"ctl\": \"a\\u0001\\n\"\n}";
            if (strcmp(out, want)) fprintf(stderr, "%s\n", out);
            CHECK(strcmp(out, want) == 0);
            free(out);
            nj_t *ord = nj_get(v, "chapterOrder");
            CHECK(nj_find_str(ord, "ch-2") == 1);
            CHECK(nj_insert(ord, 1, nj_new_str("ch-new")));
            CHECK(nj_find_str(ord, "ch-2") == 2);
            nj_remove(ord, 0);
            CHECK(nj_find_str(ord, "ch-new") == 0);
            CHECK(nj_set(v, "wordGoal", nj_new_int(500)));
            CHECK(nj_set(v, "added", nj_new_str("y")));
            out = nj_dump(v, &n);
            CHECK(strstr(out, "\"wordGoal\": 500,") && strstr(out, "\"added\": \"y\"\n}"));
            free(out);
            nj_free(v);
        }
        const char *bad[] = { "", "{", "[1,]", "{\"a\" 1}", "\"\\x\"", "01x", "[\"a\"\n", "{\"a\":1}x", "\"\x01\"" };
        for (auto b : bad) CHECK(nj_parse(b, strlen(b)) == NULL);
        std::string deepj(200, '[');
        CHECK(nj_parse(deepj.data(), deepj.size()) == NULL);
        nj_t *dup = nj_parse("{\"a\":1,\"b\":2,\"a\":3}", 19);
        CHECK(dup && dup->n == 2 && !strcmp(nj_get(dup, "a")->s, "3") && !strcmp(dup->keys[0], "a"));
        nj_free(dup);
        nj_t *bom = nj_parse("\xEF\xBB\xBF[]", 5);
        CHECK(bom && bom->t == NJ_ARR);
        nj_free(bom);
    }

    fprintf(stderr, "== library\n");
    {
        char tmpl[] = "/tmp/neo_test.XXXXXX";
        CHECK(mkdtemp(tmpl) != NULL);
        std::string L = tmpl;
        auto put = [&](const std::string &rel, const std::string &data) {
            std::string p = L + "/" + rel;
            FILE *f = fopen(p.c_str(), "wb");
            if (f) { fwrite(data.data(), 1, data.size(), f); fclose(f); }
        };
        auto get = [&](const std::string &rel) {
            char *d = NULL; size_t n = 0;
            std::string p = L + "/" + rel;
            FILE *f = fopen(p.c_str(), "rb");
            if (!f) return std::string("<missing>");
            fclose(f);
            sd_card_read_file(p.c_str(), &d, &n);
            std::string r(d, n);
            free(d);
            return r;
        };
        const char *why = NULL;
        neo_library_t lib;
        CHECK(neo_library_load(L.c_str(), &lib, &why) == ESP_ERR_NOT_FOUND && why);

        put("library.json", "{\n  \"authorName\": \"Ann\",\n  \"shelves\": [\n    {\n      \"id\": \"shelf-1\",\n"
            "      \"name\": \"Works\",\n      \"bookIds\": [\n        \"book-a-1\",\n        \"book-gone\",\n"
            "        \"../evil\"\n      ]\n    }\n  ]\n}");
        mkdir((L + "/book-a-1").c_str(), 0777);
        mkdir((L + "/book-a-1/chapters").c_str(), 0777);
        put("book-a-1/book.json", "{\n  \"id\": \"book-a-1\",\n  \"title\": \"Alpha\",\n  \"chapterOrder\": [\n"
            "    \"ch-p\",\n    \"ch-1\",\n    \"ch-part\",\n    \"ch-2\",\n    \"ch-u\",\n    \"ch-gone\"\n  ],\n"
            "  \"chapterKinds\": {\n    \"ch-p\": \"prologue\",\n    \"ch-part\": \"part\",\n    \"ch-u\": \"unnumbered\"\n  },\n"
            "  \"chapterTitles\": {\n    \"ch-2\": \"Storm\",\n    \"ch-u\": \"Interlude\"\n  },\n"
            "  \"restartNumbering\": true,\n  \"removedChapters\": [\n    \"ch-old\"\n  ]\n}");
        for (const char *c : { "ch-p", "ch-1", "ch-part", "ch-2", "ch-u" })
            put(std::string("book-a-1/chapters/") + c + ".html", std::string("<p>") + c + " text here</p>");
        put("book-a-1/chapters/ch-old.html", "<p>removed on purpose</p>");
        put("book-a-1/chapters/ch-empty.html", "<p><br></p>");
        put("book-a-1/chapters/ch-new.html", "<p>written elsewhere</p>");
        put("book-a-1/chapters/ch-2.draftling-conflict.html", "<p>my version</p>");
        mkdir((L + "/book-loose-2").c_str(), 0777);
        put("book-loose-2/book.json", "{\"title\":\"Loose\",\"chapterOrder\":[]}");
        mkdir((L + "/notabook").c_str(), 0777);

        CHECK(neo_library_load(L.c_str(), &lib, &why) == ESP_OK);
        CHECK(lib.nshelves == 2);
        if (lib.nshelves == 2) {
            CHECK(!strcmp(lib.shelves[0].name, "Works") && lib.shelves[0].nbooks == 1);
            CHECK(!strcmp(lib.shelves[0].books[0].title, "Alpha"));
            CHECK(lib.shelves[1].name == NULL && lib.shelves[1].nbooks == 1);
            CHECK(!strcmp(lib.shelves[1].books[0].id, "book-loose-2"));
        }
        neo_library_free(&lib);

        neo_book_t b;
        CHECK(neo_book_load(L.c_str(), "book-a-1", &b, &why) == ESP_OK);
        CHECK(b.adopted == 2);
        const char *want[] = { "Prologue", "Chapter 1", "Part I", "Chapter 1 - Storm",
                               "Chapter 1 - Storm (Draftling conflict copy)", "Interlude", "Chapter 2",
                               "Chapter 3" };
        CHECK(b.nchapters == 8);
        for (int i = 0; i < b.nchapters && i < 8; i++) {
            if (strcmp(b.chapters[i].name, want[i])) fprintf(stderr, "  [%d] %s\n", i, b.chapters[i].name);
            CHECK(!strcmp(b.chapters[i].name, want[i]));
        }
        if (b.nchapters == 8) {
            CHECK(!strcmp(b.chapters[4].id, "ch-2.draftling-conflict"));
            CHECK(b.chapters[6].missing && !b.chapters[0].missing);
            CHECK(!strcmp(b.chapters[7].id, "ch-new"));
        }
        neo_book_free(&b);
        /* adopted once: a second load finds nothing new */
        CHECK(neo_book_load(L.c_str(), "book-a-1", &b, &why) == ESP_OK && b.adopted == 0);
        neo_book_free(&b);
        CHECK(get("book-a-1/book.json").find("\"ch-old\"\n  ]") != std::string::npos);
        CHECK(neo_book_load(L.c_str(), "../x", &b, &why) != ESP_OK);

        /* a new book and chapters */
        char id[NEO_ID_MAX];
        CHECK(neo_book_create(L.c_str(), "Ca\xC3\xB1on Tale!", 0, id, sizeof(id), &why) == ESP_OK);
        CHECK(strncmp(id, "book-canon-tale-", 16) == 0);
        std::string bj = get(std::string(id) + "/book.json");
        CHECK(bj.find("\"author\": \"Ann\"") != std::string::npos);
        CHECK(bj.find("\"tabNames\": {\n    \"notes\": \"Notes\",\n    \"outline\": \"Outline\"\n  }\n}") != std::string::npos);
        CHECK(get(std::string(id) + "/darlings.json") == "[]");
        CHECK(get(std::string(id) + "/notes.html") == "");
        CHECK(get("library.json").find(std::string("\"") + id + "\"\n      ]") != std::string::npos);
        char c1[NEO_ID_MAX], c2[NEO_ID_MAX], c0[NEO_ID_MAX];
        CHECK(neo_chapter_create(L.c_str(), id, 99, NULL, NULL, c1, sizeof(c1), &why) == ESP_OK);
        CHECK(neo_chapter_create(L.c_str(), id, 99, NULL, NULL, c2, sizeof(c2), &why) == ESP_OK);
        CHECK(neo_chapter_create(L.c_str(), id, -1, "part", NULL, c0, sizeof(c0), &why) == ESP_OK);
        CHECK(get(std::string(id) + "/chapters/" + c1 + ".html") == "<p><br></p>");
        CHECK(neo_book_load(L.c_str(), id, &b, &why) == ESP_OK);
        CHECK(b.nchapters == 3 && !strcmp(b.chapters[0].id, c0) && !strcmp(b.chapters[2].id, c2));
        neo_book_free(&b);
        CHECK(neo_chapter_set_title(L.c_str(), id, c1, "Dawn", &why) == ESP_OK);
        CHECK(neo_book_load(L.c_str(), id, &b, &why) == ESP_OK && !strcmp(b.chapters[1].name, "Chapter 1 - Dawn"));
        CHECK(b.nchapters == 3 && !strcmp(b.chapters[0].name, "Part I") && !strcmp(b.chapters[0].kind, "part"));
        neo_book_free(&b);
        CHECK(neo_chapter_set_kind(L.c_str(), id, c0, "chapter", &why) == ESP_OK);
        CHECK(neo_chapter_set_kind(L.c_str(), id, c0, "bogus", &why) == ESP_ERR_INVALID_ARG);
        CHECK(neo_book_load(L.c_str(), id, &b, &why) == ESP_OK && !strcmp(b.chapters[1].name, "Chapter 2 - Dawn"));
        CHECK(get(std::string(id) + "/book.json").find("\"chapterKinds\": {}") != std::string::npos);
        neo_book_free(&b);

        /* darlings: cut from a chapter, then put back at the spot */
        std::string ch = "First paragraph here.\nThe **bold** middle sentence goes away. Then the end.\nLast one.";
        size_t s = ch.find("sentence"), e = ch.find("Then");
        size_t hn;
        char *frag = neo_text_fragment_html(ch.data(), ch.size(), &s, &e, &hn);
        std::string before = ch.substr(0, s), after = ch.substr(e);
        char *pb = neo_text_to_plain(before.data(), before.size(), NULL, NULL, &hn);
        char *pa = neo_text_to_plain(after.data(), after.size(), NULL, NULL, &hn);
        CHECK(neo_darling_add(L.c_str(), id, c1, "Chapter 2", frag, "sentence goes away. ", pb, pa, &why) == ESP_OK);
        free(frag); free(pb); free(pa);
        char cp[300];
        CHECK(neo_chapter_path(L.c_str(), id, c1, cp, sizeof(cp)));
        std::string cut = ch.substr(0, s) + ch.substr(e);
        size_t hl;
        char *h = neo_text_to_html(cut.data(), cut.size(), &hl);
        put(std::string(id) + "/chapters/" + c1 + ".html", std::string(h, hl));
        free(h);
        neo_darling_t *dv;
        int dn;
        CHECK(neo_darlings_load(L.c_str(), id, &dv, &dn, &why) == ESP_OK && dn == 1);
        std::string did = dn ? dv[0].id : "";
        if (dn) CHECK(!strcmp(dv[0].label, "Chapter 2") && dv[0].date);
        neo_darlings_free(dv, dn);
        std::string dj = get(std::string(id) + "/darlings.json");
        CHECK(dj.find("\"anchorPrefix\": \"First paragraph here.The bold middle \"") != std::string::npos);
        CHECK(dj.find("\"anchorSuffix\": \"Then the end.Last one.\"") != std::string::npos);
        bool at = false;
        char path[300];
        CHECK(neo_darling_restore(L.c_str(), id, did.c_str(), path, sizeof(path), &at, &why) == ESP_OK);
        CHECK(at && std::string(path) == cp);
        std::string back = get(std::string(id) + "/chapters/" + c1 + ".html");
        CHECK(back == "<p>First paragraph here.</p><p>The <b>bold</b> middle sentence goes away. Then the end.</p><p>Last one.</p>");
        CHECK(get(std::string(id) + "/darlings.json") == "[]");

        /* a block darling whose spot is gone: the end of the chapter */
        put(std::string(id) + "/darlings.json",
            "[{\"id\":\"d-x\",\"html\":\"<p>Gone <i>spot</i></p>\",\"text\":\"Gone spot\",\"chapterId\":\"" +
            std::string(c1) + "\",\"anchorPrefix\":\"nowhere\",\"anchorSuffix\":\"to be found\"}]");
        CHECK(neo_darling_restore(L.c_str(), id, "d-x", path, sizeof(path), &at, &why) == ESP_OK && !at);
        back = get(std::string(id) + "/chapters/" + c1 + ".html");
        const std::string gone = "<p>Last one.</p><p>Gone <i>spot</i></p>";
        CHECK(back.size() > gone.size() && back.substr(back.size() - gone.size()) == gone);
        /* a darling of a chapter no longer in the book: the last chapter */
        put(std::string(id) + "/darlings.json",
            "[{\"id\":\"d-y\",\"html\":null,\"text\":\"a < b\\n\\nc\",\"chapterId\":\"ch-nope\"}]");
        CHECK(neo_darling_restore(L.c_str(), id, "d-y", path, sizeof(path), &at, &why) == ESP_OK && !at);
        back = get(std::string(id) + "/chapters/" + c2 + ".html");
        CHECK(back == "<p><br></p><p>a &lt; b</p><p>c</p>");
        CHECK(neo_darling_remove(L.c_str(), id, "d-y", &why) == ESP_ERR_NOT_FOUND);
        put(std::string(id) + "/darlings.json", "[{\"id\":\"d-z\",\"text\":\"t\"},{\"id\":\"d-w\",\"text\":\"u\"}]");
        CHECK(neo_darling_remove(L.c_str(), id, "d-z", &why) == ESP_OK);
        CHECK(get(std::string(id) + "/darlings.json") == "[\n  {\n    \"id\": \"d-w\",\n    \"text\": \"u\"\n  }\n]");
        put(std::string(id) + "/darlings.json", "not json");
        CHECK(neo_darlings_load(L.c_str(), id, &dv, &dn, &why) == ESP_ERR_INVALID_RESPONSE && why);

        std::string cmd = "rm -rf '" + L + "'";
        if (system(cmd.c_str()) != 0) fails++;
    }

    fprintf(stderr, fails ? "\n%d check(s) FAILED\n" : "\nall checks passed\n", fails);
    return fails ? 1 : 0;
}
