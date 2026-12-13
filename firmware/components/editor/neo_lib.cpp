/* A NEO library on the card -- see neo_lib.h. */

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cctype>
#include <ctime>
#include <string>
#include <vector>
#include <sys/time.h>
#include <esp_log.h>
#include "neo_lib.h"
#include "neo_json.h"
#include "neo_html.h"
#include "sd_card.h"

static const char *TAG = "neo";

#define PATH_MAX_LEN 320
#define ANCHOR_UNITS 60      /* NEO keeps 60 UTF-16 units each side of a cut */

/* ---- files -------------------------------------------------------- */

static bool join(char *out, size_t sz, const char *a, const char *b, const char *c = NULL)
{
    int n = c ? snprintf(out, sz, "%s/%s/%s", a, b, c) : snprintf(out, sz, "%s/%s", a, b);
    if (n < 0 || (size_t)n >= sz) { out[0] = '\0'; return false; }
    return true;
}

/* A file name NEO made: letters, digits, '-', '_', '.', no "..". Ids
 * come from JSON a sync brought in; they become paths. */
static bool id_ok(const char *id)
{
    if (!id || !id[0] || strlen(id) >= NEO_ID_MAX || id[0] == '.') return false;
    for (const char *p = id; *p; p++)
        if (!isalnum((unsigned char)*p) && *p != '-' && *p != '_' && *p != '.') return false;
    return strstr(id, "..") == NULL;
}

static esp_err_t read_json(const char *path, nj_t **out)
{
    *out = NULL;
    if (!sd_card_file_exists(path)) return ESP_ERR_NOT_FOUND;
    char *data = NULL;
    size_t len = 0;
    esp_err_t ret = sd_card_read_file(path, &data, &len);
    if (ret != ESP_OK) return ret;
    *out = nj_parse(data, len);
    free(data);
    if (!*out) {
        ESP_LOGE(TAG, "%s: not JSON NEO can read", path);
        return ESP_ERR_INVALID_RESPONSE;
    }
    return ESP_OK;
}

static esp_err_t write_json(const char *path, const nj_t *v)
{
    size_t n = 0;
    char *text = nj_dump(v, &n);
    if (!text) return ESP_ERR_NO_MEM;
    esp_err_t ret = sd_card_write_file(path, text, n);
    free(text);
    if (ret != ESP_OK) ESP_LOGE(TAG, "write %s failed", path);
    return ret;
}

static const char *err_why(esp_err_t ret, const char *what)
{
    if (ret == ESP_ERR_NO_MEM) return "Out of memory";
    if (ret == ESP_ERR_INVALID_RESPONSE) return "A NEO file is damaged";
    return what;
}

/* ---- ids and times ------------------------------------------------ */

static void base36(unsigned long long v, char *out, size_t sz)
{
    char tmp[24];
    int n = 0;
    do { tmp[n++] = "0123456789abcdefghijklmnopqrstuvwxyz"[v % 36]; v /= 36; } while (v && n < 23);
    size_t k = 0;
    while (n > 0 && k + 1 < sz) out[k++] = tmp[--n];
    out[k] = '\0';
}

static unsigned long long now_ms(void)
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (unsigned long long)tv.tv_sec * 1000ULL + (unsigned long long)(tv.tv_usec / 1000);
}

/* n random base-36 characters (NEO: Math.random().toString(36)) */
static void rand36(char *out, int n)
{
    static bool seeded;
    static unsigned counter;
    if (!seeded) {
        struct timeval tv;
        gettimeofday(&tv, NULL);
        srand((unsigned)(tv.tv_sec ^ tv.tv_usec));
        seeded = true;
    }
    for (int i = 0; i < n; i++)
        out[i] = "0123456789abcdefghijklmnopqrstuvwxyz"[(unsigned)(rand() + counter++) % 36];
    out[n] = '\0';
}

/* "2026-12-11T10:20:30.123Z" */
static void iso_now(char *out, size_t sz)
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    time_t t = tv.tv_sec;
    struct tm tm;
    gmtime_r(&t, &tm);
    char b[24];   /* 2026-12-11T10:20:30, 19 characters */
    if (strftime(b, sizeof(b), "%Y-%m-%dT%H:%M:%S", &tm) == 0) b[0] = '\0';
    snprintf(out, sz, "%.19s.%03dZ", b, (int)(tv.tv_usec / 1000) % 1000);
}

/* NEO's folder slug: accents off, lower case, runs of anything else one
 * '-', at most 30 characters. Latin-1 letters lose their accents here;
 * other letters become '-'. */
static void slug_of(const char *title, char *out, size_t sz)
{
    static const char latin1[] =   /* U+00C0 .. U+00FF without accents */
        "aaaaaaaceeeeiiiidnooooo-ouuuuyts"
        "aaaaaaaceeeeiiiidnooooo-ouuuuyty";
    size_t k = 0;
    bool dash = false;
    for (const unsigned char *p = (const unsigned char *)title; *p && k + 1 < sz && k < 30;) {
        char c = 0;
        if (*p < 0x80) {
            c = isalnum(*p) ? (char)tolower(*p) : 0;
            p++;
        } else {
            if (*p == 0xC3 && p[1] >= 0x80 && p[1] <= 0xBF) {
                char m = latin1[p[1] - 0x80 + 0];
                c = m == '-' ? 0 : m;
                p += 2;
            } else {
                p++;
                while ((*p & 0xC0) == 0x80) p++;
            }
        }
        if (c) {
            if (dash && k) out[k++] = '-';
            dash = false;
            if (k + 1 < sz && k < 30) out[k++] = c;
        } else {
            dash = true;
        }
    }
    out[k] = '\0';
    while (k && out[k - 1] == '-') out[--k] = '\0';
}

/* ---- library ------------------------------------------------------ */

static char *book_title(const char *dir, const char *id)
{
    char path[PATH_MAX_LEN];
    nj_t *b = NULL;
    const char *t = NULL;
    if (join(path, sizeof(path), dir, id, "book.json") && read_json(path, &b) == ESP_OK)
        t = nj_str(nj_get(b, "title"));
    char *r = strdup(t && t[0] ? t : id);
    nj_free(b);
    return r;
}

static bool add_ref(neo_shelf_t *s, const char *dir, const char *id)
{
    neo_book_ref_t *v = (neo_book_ref_t *)realloc(s->books, (size_t)(s->nbooks + 1) * sizeof(*v));
    if (!v) return false;
    s->books = v;
    snprintf(v[s->nbooks].id, sizeof(v[0].id), "%s", id);
    v[s->nbooks].title = book_title(dir, id);
    if (!v[s->nbooks].title) return false;
    s->nbooks++;
    return true;
}

extern "C" void neo_library_free(neo_library_t *lib)
{
    for (int i = 0; i < lib->nshelves; i++) {
        for (int k = 0; k < lib->shelves[i].nbooks; k++) free(lib->shelves[i].books[k].title);
        free(lib->shelves[i].books);
        free(lib->shelves[i].name);
    }
    free(lib->shelves);
    lib->shelves = NULL;
    lib->nshelves = 0;
}

static neo_shelf_t *new_shelf(neo_library_t *lib, const char *name)
{
    neo_shelf_t *v = (neo_shelf_t *)realloc(lib->shelves, (size_t)(lib->nshelves + 1) * sizeof(*v));
    if (!v) return NULL;
    lib->shelves = v;
    neo_shelf_t *s = &v[lib->nshelves];
    memset(s, 0, sizeof(*s));
    if (name) {
        s->name = strdup(name);
        if (!s->name) return NULL;
    }
    lib->nshelves++;
    return s;
}

/* A book folder: "book-..." holding book.json or chapters/. */
static bool is_book_dir(const char *dir, const sd_card_file_entry_t *e)
{
    if (!e->is_dir || strncmp(e->name, "book-", 5) != 0 || !id_ok(e->name)) return false;
    char p[PATH_MAX_LEN];
    return (join(p, sizeof(p), dir, e->name, "book.json") && sd_card_file_exists(p)) ||
           (join(p, sizeof(p), dir, e->name, "chapters") && sd_card_is_dir(p));
}

extern "C" void neo_library_language(const char *dir, char *out, size_t out_sz)
{
    if (out_sz) out[0] = 0;
    char path[PATH_MAX_LEN];
    nj_t *root = NULL;
    if (!join(path, sizeof(path), dir, "library.json") || read_json(path, &root) != ESP_OK) return;
    const char *l = nj_str(nj_get(root, "spellLanguage"));
    /* a language tag: letters, digits, '-' (it picks quote styles only) */
    bool ok = l && l[0] && strlen(l) < out_sz;
    for (const char *p = l; ok && *p; p++)
        if (!isalnum((unsigned char)*p) && *p != '-' && *p != '_') ok = false;
    if (ok) snprintf(out, out_sz, "%s", l);
    nj_free(root);
}

extern "C" esp_err_t neo_library_load(const char *dir, neo_library_t *lib, const char **why)
{
    memset(lib, 0, sizeof(*lib));
    *why = NULL;
    char path[PATH_MAX_LEN];
    if (!join(path, sizeof(path), dir, "library.json")) { *why = "Path too long"; return ESP_ERR_INVALID_SIZE; }
    nj_t *root = NULL;
    esp_err_t ret = read_json(path, &root);
    if (ret != ESP_OK) {
        *why = ret == ESP_ERR_NOT_FOUND ? "No NEO library yet: add git.cfg and sync (Ctrl+G)"
                                        : err_why(ret, "Cannot read library.json");
        return ret;
    }
    std::vector<std::string> placed;
    nj_t *shelves = nj_get(root, "shelves");
    for (int i = 0; ret == ESP_OK && shelves && shelves->t == NJ_ARR && i < shelves->n; i++) {
        nj_t *sh = shelves->kids[i];
        const char *name = nj_str(nj_get(sh, "name"));
        neo_shelf_t *s = new_shelf(lib, name ? name : "Shelf");
        if (!s) { ret = ESP_ERR_NO_MEM; break; }
        nj_t *ids = nj_get(sh, "bookIds");
        for (int k = 0; ids && ids->t == NJ_ARR && k < ids->n; k++) {
            const char *id = nj_str(ids->kids[k]);
            if (!id_ok(id)) continue;
            char bp[PATH_MAX_LEN];
            if (!join(bp, sizeof(bp), dir, id) || !sd_card_is_dir(bp)) continue;
            if (!add_ref(s, dir, id)) { ret = ESP_ERR_NO_MEM; break; }
            placed.push_back(id);
        }
    }
    nj_free(root);

    /* books on no shelf (a shelf entry lost in a sync conflict, a book
     * made elsewhere): NEO's own recovery puts them on a shelf too */
    sd_card_file_entry_t *e = NULL;
    int n = 0;
    if (ret == ESP_OK && sd_card_list_dir(dir, &e, &n) == ESP_OK) {
        neo_shelf_t *loose = NULL;
        for (int i = 0; i < n && ret == ESP_OK; i++) {
            if (!is_book_dir(dir, &e[i])) continue;
            bool on = false;
            for (auto &p : placed) if (p == e[i].name) { on = true; break; }
            if (on) continue;
            if (!loose && !(loose = new_shelf(lib, NULL))) { ret = ESP_ERR_NO_MEM; break; }
            if (!add_ref(loose, dir, e[i].name)) ret = ESP_ERR_NO_MEM;
        }
        sd_card_free_list(e);
    }
    if (ret != ESP_OK) {
        neo_library_free(lib);
        *why = err_why(ret, "Cannot read the library");
    }
    return ret;
}

/* ---- books -------------------------------------------------------- */

extern "C" const char *const neo_chapter_kinds[NEO_CHAPTER_KINDS] = {
    "copyright", "dedication", "epigraph", "contents", "prologue", "part", "chapter",
    "unnumbered", "epilogue", "acknowledgments", "about",
};
extern "C" const char *const neo_chapter_kind_names[NEO_CHAPTER_KINDS] = {
    "Copyright", "Dedication", "Epigraph", "Contents", "Prologue", "Part", "Chapter",
    "Unnumbered chapter", "Epilogue", "Acknowledgments", "About the Author",
};

static const char *valid_kind(const char *k)
{
    if (k) for (int i = 0; i < NEO_CHAPTER_KINDS; i++) if (!strcmp(k, neo_chapter_kinds[i])) return neo_chapter_kinds[i];
    return NULL;
}

/* book.json's chapterKinds, made when missing */
static nj_t *kinds_of(nj_t *meta)
{
    nj_t *k = nj_get(meta, "chapterKinds");
    if (!k || k->t != NJ_OBJ) {
        nj_set(meta, "chapterKinds", nj_new(NJ_OBJ));
        k = nj_get(meta, "chapterKinds");
    }
    return k;
}

/* NEO's setChapterKind(): "chapter" is the absence of an entry */
static bool set_kind(nj_t *meta, const char *id, const char *kind)
{
    nj_t *k = nj_get(meta, "chapterKinds");
    if (!kind || !strcmp(kind, "chapter")) {
        for (int i = 0; k && k->t == NJ_OBJ && i < k->n; i++)
            if (!strcmp(k->keys[i], id)) { nj_remove(k, i); break; }
        return true;
    }
    k = kinds_of(meta);
    return k && nj_set(k, id, nj_new_str(kind));
}

static const char *kind_of(const nj_t *meta, const char *id)
{
    const char *k = valid_kind(nj_str(nj_get(nj_get(meta, "chapterKinds"), id)));
    if (k) return k;
    /* NEO 1.0: a prologue / epilogue as the first / last chapter's role */
    nj_t *order = nj_get(meta, "chapterOrder");
    if (order && order->t == NJ_ARR && order->n >= 2) {
        const char *pro = nj_str(nj_get(meta, "prologue"));
        const char *epi = nj_str(nj_get(meta, "epilogue"));
        if (pro && !strcmp(pro, id) && !strcmp(nj_str(order->kids[0]) ? nj_str(order->kids[0]) : "", id))
            return "prologue";
        const char *last = nj_str(order->kids[order->n - 1]);
        if (epi && !strcmp(epi, id) && last && !strcmp(last, id)) return "epilogue";
    }
    return "chapter";
}

/* NEO's kindCount(): chapters (restarting after a part when the book
 * says so) or parts up to and including id. */
static int kind_count(const nj_t *meta, const char *id, const char *kind)
{
    nj_t *order = nj_get(meta, "chapterOrder");
    nj_t *restart = nj_get(meta, "restartNumbering");
    bool rs = restart && ((restart->t == NJ_BOOL && restart->b) ||
                          (restart->t == NJ_NUM && strcmp(restart->s, "0") != 0) ||
                          (restart->t == NJ_STR && restart->s[0]));
    int n = 0;
    for (int i = 0; order && order->t == NJ_ARR && i < order->n; i++) {
        const char *c = nj_str(order->kids[i]);
        if (!c) continue;
        const char *k = kind_of(meta, c);
        if (!strcmp(k, kind)) n++;
        else if (!strcmp(kind, "chapter") && !strcmp(k, "part") && rs) n = 0;
        if (!strcmp(c, id)) break;
    }
    return n;
}

static std::string roman(int n)
{
    static const struct { int v; const char *s; } r[] = {
        { 1000, "M" }, { 900, "CM" }, { 500, "D" }, { 400, "CD" }, { 100, "C" }, { 90, "XC" },
        { 50, "L" }, { 40, "XL" }, { 10, "X" }, { 9, "IX" }, { 5, "V" }, { 4, "IV" }, { 1, "I" },
    };
    std::string out;
    for (auto &x : r) while (n >= x.v) { out += x.s; n -= x.v; }
    return out;
}

static std::string trimmed(const char *s)
{
    std::string t = s ? s : "";
    size_t a = t.find_first_not_of(" \t\n\r");
    if (a == std::string::npos) return "";
    size_t b = t.find_last_not_of(" \t\n\r");
    return t.substr(a, b - a + 1);
}

/* NEO's chapterName() (in English), with the title after it as in its
 * chapterHeading() ("Chapter 3 - The Storm"). */
static std::string chapter_name(const nj_t *meta, const char *id)
{
    const char *k = kind_of(meta, id);
    std::string title = trimmed(nj_str(nj_get(nj_get(meta, "chapterTitles"), id)));
    std::string name;
    if (!strcmp(k, "chapter")) name = "Chapter " + std::to_string(kind_count(meta, id, "chapter"));
    else if (!strcmp(k, "part")) name = "Part " + roman(kind_count(meta, id, "part"));
    else if (!strcmp(k, "unnumbered")) return title.empty() ? "Untitled" : title;
    else {
        static const struct { const char *k, *n; } names[] = {
            { "copyright", "Copyright" }, { "dedication", "Dedication" }, { "epigraph", "Epigraph" },
            { "contents", "Contents" }, { "prologue", "Prologue" }, { "epilogue", "Epilogue" },
            { "acknowledgments", "Acknowledgments" }, { "about", "About the Author" },
        };
        for (auto &x : names) if (!strcmp(k, x.k)) name = x.n;
    }
    if (!title.empty()) name += " - " + title;
    return name;
}

/* Text in the HTML other than spaces (NEO's hasWords()). */
static bool has_words(const char *h, size_t n)
{
    bool tag = false;
    for (size_t i = 0; i < n; i++) {
        char c = h[i];
        if (c == '<') { tag = true; continue; }
        if (c == '>') { tag = false; continue; }
        if (tag) continue;
        if (c == '&' && n - i >= 6 && memcmp(h + i, "&nbsp;", 6) == 0) { i += 5; continue; }
        if (!isspace((unsigned char)c)) return true;
    }
    return false;
}

static const char COPY_TAG[] = ".draftling-conflict";

/* Chapter files book.json does not list nor name as removed, with
 * text, added to the order. True when the order changed. */
static bool adopt_orphans(const char *dir, const char *book_id, nj_t *meta, int *adopted)
{
    *adopted = 0;
    nj_t *order = nj_get(meta, "chapterOrder");
    if (!order || order->t != NJ_ARR) {
        if (!nj_set(meta, "chapterOrder", nj_new(NJ_ARR))) return false;
        order = nj_get(meta, "chapterOrder");
    }
    nj_t *removed = nj_get(meta, "removedChapters");
    char cdir[PATH_MAX_LEN];
    if (!join(cdir, sizeof(cdir), dir, book_id, "chapters")) return false;
    sd_card_file_entry_t *e = NULL;
    int n = 0;
    if (sd_card_list_dir(cdir, &e, &n) != ESP_OK) return false;
    bool changed = false;
    for (int i = 0; i < n; i++) {
        size_t l = strlen(e[i].name);
        if (e[i].is_dir || l <= 5 || strcmp(e[i].name + l - 5, ".html") != 0) continue;
        char id[NEO_ID_MAX];
        if (l - 5 >= sizeof(id)) continue;
        memcpy(id, e[i].name, l - 5);
        id[l - 5] = '\0';
        if (!id_ok(id) || nj_find_str(order, id) >= 0 || nj_find_str(removed, id) >= 0) continue;
        char p[PATH_MAX_LEN];
        char *html = NULL;
        size_t hl = 0;
        if (!join(p, sizeof(p), cdir, e[i].name) || sd_card_read_file(p, &html, &hl) != ESP_OK) continue;
        bool words = has_words(html, hl);
        free(html);
        if (!words) continue;
        /* a conflict copy goes after its chapter, with a title saying so */
        int at = order->n;
        const char *tag = strstr(id, COPY_TAG);
        if (tag) {
            std::string orig(id, (size_t)(tag - id));
            int k = nj_find_str(order, orig.c_str());
            if (k >= 0) at = k + 1;
            /* named after its chapter, and unnumbered, so the chapters
             * after it keep their numbers */
            std::string t = (k >= 0 ? chapter_name(meta, orig.c_str()) : std::string("Chapter")) +
                            " (Draftling conflict copy)";
            nj_t *titles = nj_get(meta, "chapterTitles");
            if (!titles || titles->t != NJ_OBJ) {
                nj_set(meta, "chapterTitles", nj_new(NJ_OBJ));
                titles = nj_get(meta, "chapterTitles");
            }
            if (titles) nj_set(titles, id, nj_new_str(t.c_str()));
            set_kind(meta, id, "unnumbered");
        }
        if (nj_insert(order, at, nj_new_str(id))) {
            changed = true;
            (*adopted)++;
            ESP_LOGI(TAG, "%s: chapter %s added to the order", book_id, id);
        }
    }
    sd_card_free_list(e);
    return changed;
}

static int count_darlings(const char *dir, const char *book_id)
{
    char p[PATH_MAX_LEN];
    nj_t *d = NULL;
    if (!join(p, sizeof(p), dir, book_id, "darlings.json") || read_json(p, &d) != ESP_OK) return 0;
    int n = d->t == NJ_ARR ? d->n : 0;
    nj_free(d);
    return n;
}

extern "C" void neo_book_free(neo_book_t *b)
{
    for (int i = 0; i < b->nchapters; i++) {
        free(b->chapters[i].name);
        free(b->chapters[i].title);
    }
    free(b->chapters);
    free(b->title);
    memset(b, 0, sizeof(*b));
}

static esp_err_t load_meta(const char *dir, const char *book_id, nj_t **meta, char *path, size_t psz,
                           const char **why)
{
    *meta = NULL;
    if (!id_ok(book_id) || !join(path, psz, dir, book_id, "book.json")) {
        *why = "Not a NEO book";
        return ESP_ERR_INVALID_ARG;
    }
    esp_err_t ret = read_json(path, meta);
    if (ret == ESP_OK && (*meta)->t != NJ_OBJ) { nj_free(*meta); *meta = NULL; ret = ESP_ERR_INVALID_RESPONSE; }
    if (ret != ESP_OK) *why = ret == ESP_ERR_NOT_FOUND ? "The book has no book.json"
                                                       : err_why(ret, "Cannot read book.json");
    return ret;
}

/* book.json's "modified", as NEO sets it on every write */
static void touch_modified(nj_t *meta)
{
    char now[40];
    iso_now(now, sizeof(now));
    if (nj_get(meta, "modified")) nj_set(meta, "modified", nj_new_str(now));
}

extern "C" esp_err_t neo_book_load(const char *dir, const char *book_id, neo_book_t *b,
                                   const char **why)
{
    memset(b, 0, sizeof(*b));
    *why = NULL;
    char path[PATH_MAX_LEN];
    nj_t *meta = NULL;
    esp_err_t ret = load_meta(dir, book_id, &meta, path, sizeof(path), why);
    if (ret != ESP_OK) return ret;

    if (adopt_orphans(dir, book_id, meta, &b->adopted)) {
        touch_modified(meta);
        if (write_json(path, meta) != ESP_OK) {
            /* shown anyway; the next open tries again */
            ESP_LOGW(TAG, "%s: could not save the chapters it found", book_id);
        }
    }

    snprintf(b->id, sizeof(b->id), "%s", book_id);
    const char *t = nj_str(nj_get(meta, "title"));
    b->title = strdup(t && t[0] ? t : book_id);
    nj_t *order = nj_get(meta, "chapterOrder");
    int n = order && order->t == NJ_ARR ? order->n : 0;
    b->chapters = n ? (neo_chapter_t *)calloc((size_t)n, sizeof(neo_chapter_t)) : NULL;
    if (!b->title || (n && !b->chapters)) { ret = ESP_ERR_NO_MEM; goto out; }
    for (int i = 0; i < n; i++) {
        const char *id = nj_str(order->kids[i]);
        if (!id_ok(id)) continue;
        neo_chapter_t *c = &b->chapters[b->nchapters];
        snprintf(c->id, sizeof(c->id), "%s", id);
        c->name = strdup(chapter_name(meta, id).c_str());
        c->title = strdup(trimmed(nj_str(nj_get(nj_get(meta, "chapterTitles"), id))).c_str());
        c->kind = kind_of(meta, id);
        if (!c->name || !c->title) { b->nchapters++; ret = ESP_ERR_NO_MEM; goto out; }
        char cp[PATH_MAX_LEN];
        c->missing = !neo_chapter_path(dir, book_id, id, cp, sizeof(cp)) || !sd_card_file_exists(cp);
        b->nchapters++;
    }
    b->ndarlings = count_darlings(dir, book_id);
out:
    nj_free(meta);
    if (ret != ESP_OK) {
        neo_book_free(b);
        *why = err_why(ret, "Cannot read the book");
    }
    return ret;
}

extern "C" bool neo_chapter_path(const char *dir, const char *book_id, const char *chapter_id,
                                 char *out, size_t out_sz)
{
    char f[NEO_ID_MAX + 8];
    if (!id_ok(book_id) || !id_ok(chapter_id)) { out[0] = '\0'; return false; }
    snprintf(f, sizeof(f), "%s.html", chapter_id);
    char cd[PATH_MAX_LEN];
    return join(cd, sizeof(cd), dir, book_id, "chapters") && join(out, out_sz, cd, f);
}

/* the default author: library.json's current author, as NEO's
 * displayAuthor() */
static std::string default_author(const nj_t *lib)
{
    nj_t *authors = nj_get(lib, "authors");
    const char *cur = nj_str(nj_get(lib, "currentAuthorId"));
    if (authors && authors->t == NJ_ARR && authors->n > 0) {
        for (int i = 0; i < authors->n; i++) {
            const char *id = nj_str(nj_get(authors->kids[i], "id"));
            if (cur && id && !strcmp(cur, id)) {
                const char *nm = nj_str(nj_get(authors->kids[i], "name"));
                if (nm && nm[0]) return nm;
            }
        }
        const char *nm = nj_str(nj_get(authors->kids[0], "name"));
        if (nm && nm[0]) return nm;
    }
    const char *nm = nj_str(nj_get(lib, "authorName"));
    if (nm && nm[0]) return nm;
    nj_t *pens = nj_get(lib, "penNames");
    if (pens && pens->t == NJ_ARR && pens->n > 0 && nj_str(pens->kids[0]) && nj_str(pens->kids[0])[0])
        return nj_str(pens->kids[0]);
    return "Anonymous";
}

static esp_err_t write_text(const char *path, const char *text)
{
    return sd_card_write_file(path, text, strlen(text));
}

extern "C" esp_err_t neo_book_create(const char *dir, const char *title, int shelf, char *out,
                                     size_t out_sz, const char **why)
{
    *why = NULL;
    char lp[PATH_MAX_LEN];
    nj_t *lib = NULL;
    if (!join(lp, sizeof(lp), dir, "library.json")) { *why = "Path too long"; return ESP_ERR_INVALID_SIZE; }
    esp_err_t ret = read_json(lp, &lib);
    if (ret == ESP_OK && lib->t != NJ_OBJ) ret = ESP_ERR_INVALID_RESPONSE;
    if (ret != ESP_OK) {
        nj_free(lib);
        *why = ret == ESP_ERR_NOT_FOUND ? "No NEO library yet: add git.cfg and sync (Ctrl+G)"
                                        : err_why(ret, "Cannot read library.json");
        return ret;
    }

    char slug[32], t36[16], r[8], id[NEO_ID_MAX];
    slug_of(title ? title : "", slug, sizeof(slug));
    base36(now_ms(), t36, sizeof(t36));
    rand36(r, 5);
    snprintf(id, sizeof(id), "book-%s%s%s-%s", slug, slug[0] ? "-" : "", t36, r);

    char bdir[PATH_MAX_LEN], cdir[PATH_MAX_LEN], p[PATH_MAX_LEN];
    if (!join(bdir, sizeof(bdir), dir, id) || !join(cdir, sizeof(cdir), bdir, "chapters")) {
        nj_free(lib);
        *why = "Path too long";
        return ESP_ERR_INVALID_SIZE;
    }
    if (sd_card_file_exists(bdir) || sd_card_mkdir(cdir) != ESP_OK) {
        nj_free(lib);
        *why = "Cannot make the book's folder";
        return ESP_FAIL;
    }

    char now[40];
    iso_now(now, sizeof(now));
    nj_t *b = nj_new(NJ_OBJ);
    nj_t *tabs = nj_new(NJ_OBJ);
    /* NEO's createBookOnShelf(): the library's tab names, else these */
    nj_t *defs = nj_get(lib, "tabDefaults");
    const char *tn = nj_str(nj_get(defs, "notes")), *to = nj_str(nj_get(defs, "outline"));
    bool ok = b && tabs &&
        nj_set(tabs, "notes", nj_new_str(tn && tn[0] ? tn : "Notes")) &&
        nj_set(tabs, "outline", nj_new_str(to && to[0] ? to : "Outline")) &&
        nj_set(b, "id", nj_new_str(id)) &&
        nj_set(b, "title", nj_new_str(title && title[0] ? title : "Untitled")) &&
        nj_set(b, "subtitle", nj_new_str("")) &&
        nj_set(b, "series", nj_new_str("")) &&
        nj_set(b, "author", nj_new_str(default_author(lib).c_str())) &&
        nj_set(b, "wordGoal", nj_new_int(0)) &&
        nj_set(b, "created", nj_new_str(now)) &&
        nj_set(b, "modified", nj_new_str(now)) &&
        nj_set(b, "chapterOrder", nj_new(NJ_ARR));
    if (ok) {
        ok = nj_set(b, "tabNames", tabs);   /* takes tabs, also on failure */
        tabs = NULL;
    }
    if (!ok) {
        nj_free(tabs);
        nj_free(b);
        nj_free(lib);
        *why = "Out of memory";
        return ESP_ERR_NO_MEM;
    }
    nj_t *empty = nj_new(NJ_ARR);
    ret = empty ? ESP_OK : ESP_ERR_NO_MEM;
    if (ret == ESP_OK && join(p, sizeof(p), bdir, "book.json")) ret = write_json(p, b);
    if (ret == ESP_OK && join(p, sizeof(p), bdir, "notes.html")) ret = write_text(p, "");
    if (ret == ESP_OK && join(p, sizeof(p), bdir, "outline.html")) ret = write_text(p, "");
    if (ret == ESP_OK && join(p, sizeof(p), bdir, "darlings.json")) ret = write_json(p, empty);
    if (ret == ESP_OK && join(p, sizeof(p), bdir, "stickies.json")) ret = write_json(p, empty);
    nj_free(empty);
    nj_free(b);

    /* on the shelf (NEO's placeTitle(): at the end) */
    if (ret == ESP_OK) {
        nj_t *shelves = nj_get(lib, "shelves");
        if (!shelves || shelves->t != NJ_ARR) {
            nj_set(lib, "shelves", nj_new(NJ_ARR));
            shelves = nj_get(lib, "shelves");
        }
        if (shelves && shelves->n == 0) {
            nj_t *s = nj_new(NJ_OBJ);
            if (s && nj_set(s, "id", nj_new_str("shelf-1")) && nj_set(s, "name", nj_new_str("Works in Progress")) &&
                nj_set(s, "bookIds", nj_new(NJ_ARR)))
                nj_insert(shelves, 0, s);
            else nj_free(s);
        }
        if (!shelves || shelves->n == 0) ret = ESP_ERR_NO_MEM;
        else {
            if (shelf < 0 || shelf >= shelves->n) shelf = 0;
            nj_t *ids = nj_get(shelves->kids[shelf], "bookIds");
            if (!ids || ids->t != NJ_ARR) {
                nj_set(shelves->kids[shelf], "bookIds", nj_new(NJ_ARR));
                ids = nj_get(shelves->kids[shelf], "bookIds");
            }
            if (!ids || !nj_insert(ids, ids->n, nj_new_str(id))) ret = ESP_ERR_NO_MEM;
            else ret = write_json(lp, lib);
        }
    }
    nj_free(lib);
    if (ret != ESP_OK) {
        *why = err_why(ret, "Cannot write the new book");
        return ret;
    }
    snprintf(out, out_sz, "%s", id);
    ESP_LOGI(TAG, "New book %s", id);
    return ESP_OK;
}

extern "C" esp_err_t neo_chapter_create(const char *dir, const char *book_id, int after,
                                        const char *kind, const char *html, char *out,
                                        size_t out_sz, const char **why)
{
    if (kind && !valid_kind(kind)) { *why = "Unknown kind of chapter"; return ESP_ERR_INVALID_ARG; }
    *why = NULL;
    char path[PATH_MAX_LEN];
    nj_t *meta = NULL;
    esp_err_t ret = load_meta(dir, book_id, &meta, path, sizeof(path), why);
    if (ret != ESP_OK) return ret;
    nj_t *order = nj_get(meta, "chapterOrder");
    if (!order || order->t != NJ_ARR) {
        nj_set(meta, "chapterOrder", nj_new(NJ_ARR));
        order = nj_get(meta, "chapterOrder");
    }
    char t36[16], r[8], id[NEO_ID_MAX], cp[PATH_MAX_LEN];
    base36(now_ms(), t36, sizeof(t36));
    rand36(r, 4);
    snprintf(id, sizeof(id), "ch-%s-%s", t36, r);
    if (!order || !neo_chapter_path(dir, book_id, id, cp, sizeof(cp))) {
        nj_free(meta);
        *why = order ? "Path too long" : "Out of memory";
        return order ? ESP_ERR_INVALID_SIZE : ESP_ERR_NO_MEM;
    }
    /* the chapters folder may be missing in a book NEO never wrote to */
    char cdir[PATH_MAX_LEN];
    if (join(cdir, sizeof(cdir), dir, book_id, "chapters") && !sd_card_is_dir(cdir)) sd_card_mkdir(cdir);
    /* the chapter file first, then book.json lists it (NEO's order) */
    ret = write_text(cp, html && html[0] ? html : "<p><br></p>");
    bool written = ret == ESP_OK;
    if (ret == ESP_OK) {
        int at = after + 1;
        if (at < 0) at = 0;
        if (at > order->n) at = order->n;
        ret = nj_insert(order, at, nj_new_str(id)) && set_kind(meta, id, kind) ? ESP_OK : ESP_ERR_NO_MEM;
    }
    if (ret == ESP_OK) {
        touch_modified(meta);
        ret = write_json(path, meta);
    }
    /* no file book.json does not list */
    if (ret != ESP_OK && written) sd_card_delete_file(cp);
    nj_free(meta);
    if (ret != ESP_OK) {
        *why = err_why(ret, "Cannot write the new chapter");
        return ret;
    }
    snprintf(out, out_sz, "%s", id);
    return ESP_OK;
}

extern "C" esp_err_t neo_chapter_set_title(const char *dir, const char *book_id,
                                           const char *chapter_id, const char *title,
                                           const char **why)
{
    *why = NULL;
    char path[PATH_MAX_LEN];
    nj_t *meta = NULL;
    esp_err_t ret = load_meta(dir, book_id, &meta, path, sizeof(path), why);
    if (ret != ESP_OK) return ret;
    nj_t *titles = nj_get(meta, "chapterTitles");
    if (!titles || titles->t != NJ_OBJ) {
        nj_set(meta, "chapterTitles", nj_new(NJ_OBJ));
        titles = nj_get(meta, "chapterTitles");
    }
    if (!titles) ret = ESP_ERR_NO_MEM;
    else if (title && title[0]) ret = nj_set(titles, chapter_id, nj_new_str(title)) ? ESP_OK : ESP_ERR_NO_MEM;
    else {
        for (int i = 0; i < titles->n; i++)
            if (!strcmp(titles->keys[i], chapter_id)) { nj_remove(titles, i); break; }
    }
    if (ret == ESP_OK) {
        touch_modified(meta);
        ret = write_json(path, meta);
    }
    nj_free(meta);
    if (ret != ESP_OK) *why = err_why(ret, "Cannot write book.json");
    return ret;
}

extern "C" esp_err_t neo_chapter_set_kind(const char *dir, const char *book_id,
                                          const char *chapter_id, const char *kind,
                                          const char **why)
{
    *why = NULL;
    if (!valid_kind(kind)) { *why = "Unknown kind of chapter"; return ESP_ERR_INVALID_ARG; }
    char path[PATH_MAX_LEN];
    nj_t *meta = NULL;
    esp_err_t ret = load_meta(dir, book_id, &meta, path, sizeof(path), why);
    if (ret != ESP_OK) return ret;
    ret = set_kind(meta, chapter_id, kind) ? ESP_OK : ESP_ERR_NO_MEM;
    if (ret == ESP_OK) {
        touch_modified(meta);
        ret = write_json(path, meta);
    }
    nj_free(meta);
    if (ret != ESP_OK) *why = err_why(ret, "Cannot write book.json");
    return ret;
}

/* ---- darlings ----------------------------------------------------- */

static esp_err_t load_darlings(const char *dir, const char *book_id, nj_t **d, char *path,
                               size_t psz, const char **why)
{
    *d = NULL;
    if (!id_ok(book_id) || !join(path, psz, dir, book_id, "darlings.json")) {
        *why = "Not a NEO book";
        return ESP_ERR_INVALID_ARG;
    }
    esp_err_t ret = read_json(path, d);
    if (ret == ESP_ERR_NOT_FOUND) {
        *d = nj_new(NJ_ARR);
        return *d ? ESP_OK : ESP_ERR_NO_MEM;
    }
    if (ret == ESP_OK && (*d)->t != NJ_ARR) { nj_free(*d); *d = NULL; ret = ESP_ERR_INVALID_RESPONSE; }
    if (ret != ESP_OK) *why = err_why(ret, "Cannot read darlings.json");
    return ret;
}

extern "C" void neo_darlings_free(neo_darling_t *d, int n)
{
    for (int i = 0; d && i < n; i++) {
        free(d[i].id);
        free(d[i].label);
        free(d[i].text);
        free(d[i].date);
    }
    free(d);
}

static char *dup_or_empty(const char *s) { return strdup(s ? s : ""); }

extern "C" esp_err_t neo_darlings_load(const char *dir, const char *book_id, neo_darling_t **out,
                                       int *n, const char **why)
{
    *out = NULL;
    *n = 0;
    *why = NULL;
    char path[PATH_MAX_LEN];
    nj_t *d = NULL;
    esp_err_t ret = load_darlings(dir, book_id, &d, path, sizeof(path), why);
    if (ret != ESP_OK) return ret;
    neo_darling_t *v = d->n ? (neo_darling_t *)calloc((size_t)d->n, sizeof(*v)) : NULL;
    if (d->n && !v) { nj_free(d); *why = "Out of memory"; return ESP_ERR_NO_MEM; }
    int k = 0;
    for (int i = 0; i < d->n; i++) {
        const char *id = nj_str(nj_get(d->kids[i], "id"));
        if (!id) continue;
        v[k].id = strdup(id);
        v[k].label = dup_or_empty(nj_str(nj_get(d->kids[i], "chapterLabel")));
        v[k].text = dup_or_empty(nj_str(nj_get(d->kids[i], "text")));
        const char *dt = nj_str(nj_get(d->kids[i], "date"));
        v[k].date = dt ? strdup(dt) : NULL;
        k++;
        if (!v[k - 1].id || !v[k - 1].label || !v[k - 1].text || (dt && !v[k - 1].date)) {
            neo_darlings_free(v, k);
            nj_free(d);
            *why = "Out of memory";
            return ESP_ERR_NO_MEM;
        }
    }
    nj_free(d);
    *out = v;
    *n = k;
    return ESP_OK;
}

static int darling_index(const nj_t *d, const char *id)
{
    for (int i = 0; i < d->n; i++) {
        const char *x = nj_str(nj_get(d->kids[i], "id"));
        if (x && !strcmp(x, id)) return i;
    }
    return -1;
}

/* UTF-16 units of the code point starting with byte c */
static int units_of(unsigned char c) { return c >= 0xF0 ? 2 : 1; }

/* The last / first ANCHOR_UNITS UTF-16 units of s, as JavaScript's
 * slice(-60) / slice(0, 60) count them. */
static std::string anchor_tail(const char *s)
{
    size_t n = strlen(s), i = n;
    int units = 0;
    while (i > 0) {
        size_t j = i - 1;
        while (j > 0 && ((unsigned char)s[j] & 0xC0) == 0x80) j--;
        int u = units_of((unsigned char)s[j]);
        if (units + u > ANCHOR_UNITS) break;
        units += u;
        i = j;
    }
    return std::string(s + i, n - i);
}

static std::string anchor_head(const char *s)
{
    size_t i = 0;
    int units = 0;
    while (s[i]) {
        size_t j = i + 1;
        while (s[j] && ((unsigned char)s[j] & 0xC0) == 0x80) j++;
        int u = units_of((unsigned char)s[i]);
        if (units + u > ANCHOR_UNITS) break;
        units += u;
        i = j;
    }
    return std::string(s, i);
}

extern "C" esp_err_t neo_darling_add(const char *dir, const char *book_id, const char *chapter_id,
                                     const char *label, const char *html, const char *text,
                                     const char *plain_before, const char *plain_after,
                                     const char **why)
{
    *why = NULL;
    char path[PATH_MAX_LEN];
    nj_t *d = NULL;
    esp_err_t ret = load_darlings(dir, book_id, &d, path, sizeof(path), why);
    if (ret != ESP_OK) return ret;
    char t36[16], id[32], now[40];
    base36(now_ms(), t36, sizeof(t36));
    snprintf(id, sizeof(id), "d-%s", t36);
    iso_now(now, sizeof(now));
    nj_t *o = nj_new(NJ_OBJ);
    bool ok = o &&
        nj_set(o, "id", nj_new_str(id)) &&
        nj_set(o, "html", nj_new_str(html)) &&
        nj_set(o, "text", nj_new_str(text)) &&
        nj_set(o, "chapterId", nj_new_str(chapter_id)) &&
        nj_set(o, "chapterLabel", nj_new_str(label)) &&
        nj_set(o, "anchorPrefix", nj_new_str(anchor_tail(plain_before ? plain_before : "").c_str())) &&
        nj_set(o, "anchorSuffix", nj_new_str(anchor_head(plain_after ? plain_after : "").c_str())) &&
        nj_set(o, "date", nj_new_str(now));
    if (!ok || !nj_insert(d, 0, o)) {
        if (!ok) nj_free(o);
        nj_free(d);
        *why = "Out of memory";
        return ESP_ERR_NO_MEM;
    }
    ret = write_json(path, d);
    nj_free(d);
    if (ret != ESP_OK) *why = err_why(ret, "Cannot write darlings.json");
    return ret;
}

extern "C" esp_err_t neo_darling_remove(const char *dir, const char *book_id, const char *id,
                                        const char **why)
{
    *why = NULL;
    char path[PATH_MAX_LEN];
    nj_t *d = NULL;
    esp_err_t ret = load_darlings(dir, book_id, &d, path, sizeof(path), why);
    if (ret != ESP_OK) return ret;
    int k = darling_index(d, id);
    if (k < 0) { nj_free(d); *why = "That darling is gone"; return ESP_ERR_NOT_FOUND; }
    nj_remove(d, k);
    ret = write_json(path, d);
    nj_free(d);
    if (ret != ESP_OK) *why = err_why(ret, "Cannot write darlings.json");
    return ret;
}

/* NEO's findDarlingPosition(): the byte offset in plain where the cut
 * was, or -1. */
static long find_spot(const char *plain, const char *pre, const char *suf)
{
    if (!pre && !suf) return -1;
    std::string p = pre ? pre : "", s = suf ? suf : "";
    if (!(p + s).empty()) {
        const char *at = strstr(plain, (p + s).c_str());
        if (at) return (long)(at - plain) + (long)p.size();
    }
    if (!p.empty()) {
        const char *at = strstr(plain, p.c_str());
        if (at) return (long)(at - plain) + (long)p.size();
    }
    if (!s.empty()) {
        const char *at = strstr(plain, s.c_str());
        if (at) return (long)(at - plain);
    }
    return -1;
}

/* Move a text offset off the inside of a token (forward). */
static size_t snap_forward(const char *t, size_t len, size_t off)
{
    size_t ls = off;
    while (ls > 0 && t[ls - 1] != '\n') ls--;
    const char *nl = (const char *)memchr(t + off, '\n', len - off);
    size_t le = nl ? (size_t)(nl - t) : len;
    if (neo_line_is_raw(t + ls, le - ls)) return off > ls ? le : off;
    size_t body = ls + neo_line_body(t + ls, le - ls);
    if (off < body) return body;
    size_t pos = body;
    neo_tok_t tk;
    while (neo_next_tok(t, le, &pos, &tk)) {
        if (tk.off >= off) break;
        if (tk.off + tk.len > off && tk.k != NEO_TOK_TEXT) return tk.off + tk.len;
    }
    return off;
}

/* The end of the paragraph holding off (its last continuation line). */
static size_t para_end(const char *t, size_t len, size_t off)
{
    size_t ls = off;
    while (ls > 0 && t[ls - 1] != '\n') ls--;
    for (;;) {
        const char *nl = (const char *)memchr(t + ls, '\n', len - ls);
        size_t le = nl ? (size_t)(nl - t) : len;
        if (!nl || !neo_line_continues(t + ls, le - ls)) return le;
        ls = le + 1;
    }
}

static esp_err_t read_chapter_text(const char *path, std::string &text)
{
    char *html = NULL;
    size_t hl = 0;
    esp_err_t ret = sd_card_read_file(path, &html, &hl);
    if (ret != ESP_OK) return ret;
    size_t tl = 0;
    char *t = neo_html_to_text(html, hl, false, &tl);
    free(html);
    if (!t) return ESP_ERR_NO_MEM;
    text.assign(t, tl);
    free(t);
    return ESP_OK;
}

static esp_err_t write_chapter_text(const char *path, const std::string &text)
{
    size_t hl = 0;
    char *html = neo_text_to_html(text.data(), text.size(), &hl);
    if (!html) return ESP_ERR_NO_MEM;
    esp_err_t ret = sd_card_write_file(path, html, hl);
    free(html);
    return ret;
}

/* Text with HTML's special characters escaped. */
static std::string html_text(const std::string &s)
{
    std::string o;
    for (char c : s) {
        if (c == '&') o += "&amp;";
        else if (c == '<') o += "&lt;";
        else if (c == '>') o += "&gt;";
        else o += c;
    }
    return o;
}

extern "C" esp_err_t neo_darling_restore(const char *dir, const char *book_id, const char *id,
                                         char *chapter_path, size_t path_sz, bool *at_spot,
                                         const char **why)
{
    *why = NULL;
    *at_spot = false;
    chapter_path[0] = '\0';
    char dpath[PATH_MAX_LEN], mpath[PATH_MAX_LEN];
    nj_t *d = NULL, *meta = NULL;
    esp_err_t ret = load_darlings(dir, book_id, &d, dpath, sizeof(dpath), why);
    if (ret != ESP_OK) return ret;
    int k = darling_index(d, id);
    if (k < 0) { nj_free(d); *why = "That darling is gone"; return ESP_ERR_NOT_FOUND; }
    ret = load_meta(dir, book_id, &meta, mpath, sizeof(mpath), why);
    if (ret != ESP_OK) { nj_free(d); return ret; }

    nj_t *dl = d->kids[k];
    const char *html = nj_str(nj_get(dl, "html"));
    const char *text = nj_str(nj_get(dl, "text"));
    const char *chid = nj_str(nj_get(dl, "chapterId"));
    nj_t *order = nj_get(meta, "chapterOrder");
    bool listed = chid && id_ok(chid) && nj_find_str(order, chid) >= 0;
    std::string ch = listed ? chid : "";
    std::string body;

    if (listed && neo_chapter_path(dir, book_id, chid, chapter_path, path_sz) &&
        sd_card_file_exists(chapter_path) && read_chapter_text(chapter_path, body) == ESP_OK) {
        size_t pl = 0, *map = NULL;
        char *plain = neo_text_to_plain(body.data(), body.size(), NULL, &map, &pl);
        if (!plain) { ret = ESP_ERR_NO_MEM; goto out; }
        nj_t *pre = nj_get(dl, "anchorPrefix"), *suf = nj_get(dl, "anchorSuffix");
        long pos = find_spot(plain, nj_str(pre), nj_str(suf));
        if (pos >= 0) {
            /* NEO puts the caret at the end of the text before pos */
            size_t off = pos > 0 ? map[pos - 1] + 1 : map[0];
            off = snap_forward(body.data(), body.size(), off);
            bool block = html && (strstr(html, "<p>") || strstr(html, "<p ") || strstr(html, "<P"));
            size_t fl = 0;
            const char *src = html ? html : (text ? text : "");
            char *frag = neo_html_to_text(src, strlen(src), !block, &fl);
            if (!frag) { free(plain); free(map); ret = ESP_ERR_NO_MEM; goto out; }
            if (block) {
                size_t pe = para_end(body.data(), body.size(), off);
                body.insert(pe, "\n" + std::string(frag, fl));
            } else {
                body.insert(off, frag, fl);
            }
            free(frag);
            *at_spot = true;
        }
        free(plain);
        free(map);
    }
    if (!*at_spot) {
        /* NEO's fallback: the end of its chapter, or of the last one */
        if (!listed) {
            const char *last = order && order->t == NJ_ARR && order->n ? nj_str(order->kids[order->n - 1]) : NULL;
            ch = last && id_ok(last) ? last : "";
        }
        if (ch.empty()) {
            char nid[NEO_ID_MAX];
            nj_free(meta);
            meta = NULL;
            ret = neo_chapter_create(dir, book_id, 1 << 30, NULL, NULL, nid, sizeof(nid), why);
            if (ret != ESP_OK) goto out;
            ch = nid;
        }
        if (!neo_chapter_path(dir, book_id, ch.c_str(), chapter_path, path_sz)) {
            ret = ESP_ERR_INVALID_SIZE;
            goto out;
        }
        char *old = NULL;
        size_t ol = 0;
        std::string h;
        if (sd_card_file_exists(chapter_path) && sd_card_read_file(chapter_path, &old, &ol) == ESP_OK) {
            h.assign(old, ol);
            free(old);
        }
        if (html) {
            bool block = strstr(html, "<p>") || strstr(html, "<p ") || strstr(html, "<P");
            h += block ? std::string(html) : "<p>" + std::string(html) + "</p>";
        } else {
            /* '<p>' + text.replace(/\n+/g, '</p><p>') + '</p>' */
            std::string t = text ? text : "", out = "<p>";
            for (size_t i = 0; i < t.size();) {
                if (t[i] == '\n') { while (i < t.size() && t[i] == '\n') i++; out += "</p><p>"; }
                else { size_t j = t.find('\n', i); if (j == std::string::npos) j = t.size();
                       out += html_text(t.substr(i, j - i)); i = j; }
            }
            h += out + "</p>";
        }
        ret = sd_card_write_file(chapter_path, h.data(), h.size());
        if (ret != ESP_OK) goto out;
    } else {
        ret = write_chapter_text(chapter_path, body);
        if (ret != ESP_OK) goto out;
    }
    /* the chapter holds it again: now it leaves the darlings */
    nj_remove(d, k);
    ret = write_json(dpath, d);
    if (ret != ESP_OK) *why = "Put back, but still listed in darlings.json";
out:
    nj_free(d);
    nj_free(meta);
    if (ret != ESP_OK && !*why) *why = err_why(ret, "Cannot put the darling back");
    return ret;
}
