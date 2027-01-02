#include "doc_names.h"

#include <cstdio>
#include <cstring>
#include <string>

static int s_fail;

static void name(const std::string &text, const char *want)
{
    /* Every place the gap can be in must give the same name. */
    size_t step = text.size() > 200 ? 997 : 1;
    for (size_t g = 0; g <= text.size(); g += step) {
        /* exact-size copies, so that ASan sees a read past the end */
        std::string a = text.substr(0, g), b = text.substr(g);
        char out[64];
        bool ok = doc_name_from_text(a.data(), a.size(), b.data(), b.size(), out, sizeof(out));
        if (strcmp(out, want) != 0 || ok != (want[0] != '\0')) {
            printf("FAIL gap %zu: \"%.40s\" -> \"%s\", want \"%s\"\n",
                   g, text.c_str(), out, want);
            s_fail++;
            return;
        }
    }
}

static void has(const char *n, const char *part, bool want)
{
    if (doc_name_contains(n, part) != want) {
        printf("FAIL \"%s\" contains \"%s\": want %d\n", n, part, want);
        s_fail++;
    }
}

int main()
{
    name("", "");
    name(" \n\n# ", "");
    name("# The History of the World in Six Glasses", "History_World_Six_Glasses");
    name("one two three four five", "one_two_three_four");
    name("Meeting", "Meeting");
    name("in the of AN A", "");
    name("**Don't** _stop_ me\nnow please", "Dont_stop_me_now");
    name("Don\xE2\x80\x99t stop", "Dont_stop");
    name("A well-known - fact -- here-- ok", "well-known_fact_here_ok");
    name("word\xE2\x80\x94joined by\xC2\xA0""dash\xE2\x80\xA6""end", "word_joined_dash_end");
    name("caf\xC3\xA9 na\xC3\xAFve", "caf_nave");
    name("\xD0\x9F\xD1\x80\xD0\xB8 hello \xD1\x8F world", "hello_world");
    name("\xD0\x9F\xD1\x80\xD0\xB8", "");
    name("a/b\\c: x|y*", "b_c_x_y");
    /* length limit: whole words, a first word that is too long is cut */
    name(std::string(60, 'x') + " y", std::string(40, 'x').c_str());
    name("internationalization characteristically uncharacteristic", "internationalization_characteristically");
    /* a word cut by the end of the part that is read does not count */
    name(std::string(16 * 1024 - 3, ' ') + "abcdef", "");
    name(std::string(16 * 1024 - 9, ' ') + "abcdef ghijkl", "abcdef");
    char tiny[4];
    if (!doc_name_from_text("abcdef", 6, NULL, 0, tiny, sizeof(tiny)) || strcmp(tiny, "abc")) {
        printf("FAIL small buffer\n");
        s_fail++;
    }

    has("Notes.md", "", true);
    has("Notes.md", "NOTE", true);
    has("Notes.md", "tes.M", true);
    has("Notes.md", "x", false);
    has("\xC3\x84rger.md", "\xC3\xA4r", true);
    has("\xC4\x8C\xC5\xBD.md", "\xC4\x8D\xC5\xBE", true);
    has("\xD0\x9F\xD0\xA0\xD0\x98.md", "\xD0\xBF\xD1\x80\xD0\xB8", true);
    has("\xD0\x84.md", "\xD1\x94", true);

    printf(s_fail ? "%d failed\n" : "all passed\n", s_fail);
    return s_fail != 0;
}
