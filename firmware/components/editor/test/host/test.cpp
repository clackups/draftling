/* Host test of projects.cpp: the documents outside projects, their
 * ignore list and the migration into a project. The SD card is a
 * temporary folder; the sd_card_* functions projects.cpp uses are
 * implemented on it below. See run.sh. */
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <algorithm>
#include <dirent.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include "projects.h"
#include "editor.h"
#include "sd_card.h"

static std::string s_root;

/* ---- SD card on a folder ---- */

extern "C" const char *esp_err_to_name(esp_err_t err)
{
    return err == ESP_OK ? "ESP_OK" : "error";
}

extern "C" const char *sd_card_get_mount_point(void) { return s_root.c_str(); }

extern "C" bool sd_card_file_exists(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0;
}

extern "C" bool sd_card_is_dir(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

extern "C" esp_err_t sd_card_mkdir(const char *path)
{
    return mkdir(path, 0755) == 0 ? ESP_OK : ESP_FAIL;
}

extern "C" esp_err_t sd_card_rename(const char *src, const char *dst)
{
    return rename(src, dst) == 0 ? ESP_OK : ESP_FAIL;
}

extern "C" esp_err_t sd_card_delete_file(const char *path)
{
    return unlink(path) == 0 ? ESP_OK : ESP_FAIL;
}

extern "C" esp_err_t sd_card_remove_tree(const char *path)
{
    std::string cmd = "rm -rf '" + std::string(path) + "'";
    return system(cmd.c_str()) == 0 ? ESP_OK : ESP_FAIL;
}

extern "C" esp_err_t sd_card_read_file(const char *path, char **out, size_t *len)
{
    FILE *f = fopen(path, "rb");
    if (!f) return ESP_FAIL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    *out = (char *)malloc((size_t)n + 1);
    *len = fread(*out, 1, (size_t)n, f);
    (*out)[*len] = '\0';
    fclose(f);
    return ESP_OK;
}

extern "C" esp_err_t sd_card_write_file(const char *path, const char *data, size_t len)
{
    FILE *f = fopen(path, "wb");
    if (!f) return ESP_FAIL;
    fwrite(data, 1, len, f);
    fclose(f);
    return ESP_OK;
}

extern "C" esp_err_t sd_card_replace_with(const char *tmp, const char *path)
{
    return rename(tmp, path) == 0 ? ESP_OK : ESP_FAIL;
}

extern "C" esp_err_t sd_card_list_dir(const char *path, sd_card_file_entry_t **out, int *count)
{
    *out = NULL;
    *count = 0;
    DIR *d = opendir(path);
    if (!d) return ESP_FAIL;
    std::vector<sd_card_file_entry_t> v;
    while (struct dirent *de = readdir(d)) {
        if (de->d_name[0] == '.') continue;
        sd_card_file_entry_t e = {};
        snprintf(e.name, sizeof(e.name), "%s", de->d_name);
        e.is_dir = sd_card_is_dir((std::string(path) + "/" + de->d_name).c_str());
        v.push_back(e);
    }
    closedir(d);
    std::sort(v.begin(), v.end(), [](const sd_card_file_entry_t &a, const sd_card_file_entry_t &b) {
        if (a.is_dir != b.is_dir) return a.is_dir;
        return strcasecmp(a.name, b.name) < 0;
    });
    if (v.empty()) return ESP_OK;
    *out = (sd_card_file_entry_t *)malloc(v.size() * sizeof(sd_card_file_entry_t));
    memcpy(*out, v.data(), v.size() * sizeof(sd_card_file_entry_t));
    *count = (int)v.size();
    return ESP_OK;
}

extern "C" void sd_card_free_list(sd_card_file_entry_t *list) { free(list); }

extern "C" bool editor_path_format(const char *path, editor_doc_format_t *out)
{
    (void)out;
    const char *dot = strrchr(path, '.');
    return dot && (!strcasecmp(dot, ".md") || !strcasecmp(dot, ".fountain") ||
                   !strcasecmp(dot, ".txt"));
}

/* ---- helpers ---- */

static std::string at(const std::string &rel) { return s_root + "/" + rel; }

static void touch(const std::string &rel)
{
    assert(sd_card_write_file(at(rel).c_str(), "x", 1) == ESP_OK);
}

static void chapter_id(const char *path, char *out, size_t out_sz)
{
    const char *name = strrchr(path, '/') + 1;
    size_t len = strlen(name);
    assert(len > 5 && len - 5 < out_sz);
    snprintf(out, out_sz, "%.*s", (int)(len - 5), name);
}

static std::string read_all(const std::string &rel)
{
    char *d = NULL;
    size_t n = 0;
    if (sd_card_read_file(at(rel).c_str(), &d, &n) != ESP_OK) return "";
    std::string s(d, n);
    free(d);
    return s;
}

static int counts(int *total, int *unignored)
{
    return project_root_docs(NULL, 0, total, unignored);
}

int main(void)
{
    char tmpl[] = "/tmp/projects_test.XXXXXX";
    assert(mkdtemp(tmpl));
    s_root = tmpl;

    touch("notes.md");
    touch("keep.txt");
    touch("My Clippings.txt");          /* readers' file: never listed */
    touch("newspaper-clippings.md");    /* a document like any other */
    touch("image.png");                 /* not a document */
    assert(sd_card_mkdir(at("Work").c_str()) == ESP_OK);

    /* Listing, with and without an output array. */
    int total = -1, unignored = -1;
    assert(counts(&total, &unignored) == 0);
    assert(total == 3 && unignored == 3);
    project_root_doc_t docs[PROJECT_ROOT_DOCS_MAX];
    int n = project_root_docs(docs, PROJECT_ROOT_DOCS_MAX, &total, &unignored);
    assert(n == 3);
    assert(!strcmp(docs[0].name, "keep.txt") && !docs[0].ignored);
    assert(!strcmp(docs[1].name, "newspaper-clippings.md"));
    assert(!strcmp(docs[2].name, "notes.md"));

    /* Ignore one; the match is case-insensitive. */
    assert(project_root_doc_set_ignored("KEEP.TXT", true) == ESP_OK);
    n = project_root_docs(docs, PROJECT_ROOT_DOCS_MAX, &total, &unignored);
    assert(n == 3 && total == 3 && unignored == 2 && docs[0].ignored);
    assert(project_root_doc_set_ignored("a/b.md", true) == ESP_ERR_INVALID_ARG);
    assert(project_root_doc_set_ignored("", true) == ESP_ERR_INVALID_ARG);

    /* Migration leaves the ignored file and the clippings file. */
    int moved = 0;
    assert(project_migrate_root("Work", &moved) == ESP_OK);
    assert(moved == 2);
    assert(sd_card_file_exists(at("Work/notes.md").c_str()));
    assert(sd_card_file_exists(at("Work/newspaper-clippings.md").c_str()));
    assert(sd_card_file_exists(at("keep.txt").c_str()));
    assert(sd_card_file_exists(at("My Clippings.txt").c_str()));
    assert(counts(&total, &unignored) == 0 && total == 1 && unignored == 0);

    /* Names of files that are gone are dropped on the next change. */
    touch("other.md");
    assert(project_root_doc_set_ignored("other.md", true) == ESP_OK);
    assert(sd_card_delete_file(at("keep.txt").c_str()) == ESP_OK);
    touch("third.md");
    assert(project_root_doc_set_ignored("third.md", true) == ESP_OK);
    std::string list = read_all(".projects.ignore");
    assert(list.find("keep.txt") == std::string::npos);
    assert(list.find("other.md\n") != std::string::npos);
    assert(list.find("third.md\n") != std::string::npos);

    /* Un-ignoring every file removes the list. */
    assert(project_root_doc_set_ignored("other.md", false) == ESP_OK);
    assert(project_root_doc_set_ignored("third.md", false) == ESP_OK);
    assert(!sd_card_file_exists(at(".projects.ignore").c_str()));

    /* More documents than the array: only max are stored, the counts
     * cover all of them (AddressSanitizer checks the bounds). */
    for (int i = 0; i < PROJECT_ROOT_DOCS_MAX + 10; i++) {
        char name[32];
        snprintf(name, sizeof(name), "bulk-%03d.txt", i);
        touch(name);
    }
    assert(project_root_doc_set_ignored("bulk-137.txt", true) == ESP_OK);
    project_root_doc_t *few = (project_root_doc_t *)malloc(4 * sizeof(project_root_doc_t));
    n = project_root_docs(few, 4, &total, &unignored);
    assert(n == 4);
    assert(total == PROJECT_ROOT_DOCS_MAX + 12 && unignored == total - 1);
    free(few);
    n = project_root_docs(docs, PROJECT_ROOT_DOCS_MAX, &total, &unignored);
    assert(n == PROJECT_ROOT_DOCS_MAX && total > n);

    /* An ignore list longer than PROJECT_ROOT_DOCS_MAX still works. */
    for (int i = 0; i < PROJECT_ROOT_DOCS_MAX + 10; i++) {
        char name[32];
        snprintf(name, sizeof(name), "bulk-%03d.txt", i);
        assert(project_root_doc_set_ignored(name, true) == ESP_OK);
    }
    assert(counts(&total, &unignored) == 0 && unignored == 2);   /* other, third */

    /* A NEO library contains book folders, each a project reference,
     * while its chapter and sidecar paths resolve back to that book. */
    assert(sd_card_mkdir(at("NEO Library").c_str()) == ESP_OK);
    assert(project_delete("NEO Library") == ESP_ERR_NOT_SUPPORTED);
    assert(sd_card_is_dir(at("NEO Library").c_str()));
    char neo_book[PROJECT_REF_MAX + 1];
    assert(project_neo_create_book("The Test", neo_book, sizeof(neo_book)) == ESP_OK);
    assert(!strncmp(neo_book, "NEO Library/book-the-test-", 26));
    assert(project_is_neo_library("NEO Library"));
    assert(project_is_neo_book(neo_book));
    assert(project_exists(neo_book));
    char neo_title[128];
    assert(project_neo_read_title(neo_book, neo_title, sizeof(neo_title)));
    assert(!strcmp(neo_title, "The Test"));
    std::string neo_rel = neo_book;
    std::string neo_dir = at(neo_rel);
    std::string neo_meta_rel = neo_rel + "/book.json";
    std::string neo_meta_path = at(neo_meta_rel);
    assert(sd_card_is_dir(at(neo_rel + "/chapters").c_str()));
    assert(read_all(neo_rel + "/notes.html").empty());
    assert(read_all(neo_rel + "/outline.html").empty());
    assert(read_all(neo_rel + "/darlings.json") == "[]");
    assert(read_all(neo_rel + "/stickies.json") == "[]");
    std::string large_meta = read_all(neo_meta_rel);
    size_t order_key = large_meta.find("\"chapterOrder\"");
    assert(order_key != std::string::npos);
    large_meta.insert(order_key, "\"extra\":\"" + std::string(40000, 'x') + "\",");
    assert(sd_card_write_file(neo_meta_path.c_str(),
                              large_meta.data(), large_meta.size()) == ESP_OK);
    assert(project_neo_read_title(neo_book, neo_title, sizeof(neo_title)));
    assert(!strcmp(neo_title, "The Test"));
    char special_book[PROJECT_REF_MAX + 1];
    const char *special_title = "A \"Quoted\" Café";
    assert(project_neo_create_book(special_title, special_book,
                                   sizeof(special_book)) == ESP_OK);
    assert(project_neo_read_title(special_book, neo_title, sizeof(neo_title)));
    assert(!strcmp(neo_title, special_title));
    char chapter1[256], chapter2[256], chapter3[256], chapter4[256];
    char book_ref[PROJECT_REF_MAX + 1];
    char failed_chapter[256] = "";
    assert(project_neo_create_chapter(neo_book, "missing-id", failed_chapter,
                                      sizeof(failed_chapter)) == ESP_FAIL);
    assert(failed_chapter[0] == '\0');
    assert(project_neo_create_chapter(neo_book, NULL, chapter1, sizeof(chapter1)) == ESP_OK);
    char id1_copy[40], id2_copy[40], id3_copy[40], id4_copy[40];
    chapter_id(chapter1, id1_copy, sizeof(id1_copy));
    assert(project_neo_create_chapter(neo_book, id1_copy, chapter2, sizeof(chapter2)) == ESP_OK);
    chapter_id(chapter2, id2_copy, sizeof(id2_copy));
    assert(project_neo_create_chapter(neo_book, id1_copy, chapter3, sizeof(chapter3)) == ESP_OK);
    chapter_id(chapter3, id3_copy, sizeof(id3_copy));
    assert(project_neo_create_chapter(neo_book, id2_copy, chapter4, sizeof(chapter4)) == ESP_OK);
    chapter_id(chapter4, id4_copy, sizeof(id4_copy));
    assert(project_is_neo_file(chapter1));
    assert(project_is_neo_file((neo_dir + "/notes.html").c_str()));
    assert(project_of_path(chapter1, book_ref, sizeof(book_ref)));
    assert(!strcmp(book_ref, neo_book));
    const char *chapter1_name = strrchr(chapter1, '/') + 1;
    project_set_last_file(neo_book, chapter1_name);
    char remembered[256];
    project_get_last_file(neo_book, remembered, sizeof(remembered));
    assert(!strcmp(remembered, chapter1_name));

    char *neo_meta = NULL;
    size_t neo_meta_len = 0;
    assert(sd_card_read_file(neo_meta_path.c_str(),
                             &neo_meta, &neo_meta_len) == ESP_OK);
    char expected_order[256];
    snprintf(expected_order, sizeof(expected_order),
             "\"chapterOrder\":[\"%s\", \"%s\", \"%s\", \"%s\"]",
             id1_copy, id3_copy, id2_copy, id4_copy);
    assert(strstr(neo_meta, expected_order));
    free(neo_meta);
    assert(sd_card_file_exists(chapter1) && sd_card_file_exists(chapter2) &&
           sd_card_file_exists(chapter3) && sd_card_file_exists(chapter4));

    std::string cmd = "rm -rf '" + s_root + "'";
    if (system(cmd.c_str()) != 0) return 1;
    printf("projects host test: OK\n");
    return 0;
}
