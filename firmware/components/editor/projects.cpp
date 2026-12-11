/* projects.cpp -- project folders on the SD card. See projects.h. */
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <strings.h>
#include <string>
#include <vector>
#include <ctime>
#include <unistd.h>
#include <esp_log.h>
#include <esp_heap_caps.h>
#include <esp_random.h>

#include "projects.h"
#include "editor.h"
#include "sd_card.h"

static const char *TAG = "Projects";


/* Project and root metadata: hidden files, so neither the file browser
 * nor Git sync ever sees them. */
#define PROJECT_META_NAME ".project.meta"
#define ROOT_META_NAME    ".projects.meta"
/* Root documents to leave outside projects; see projects.h. */
#define ROOT_IGNORE_NAME  ".projects.ignore"
/* Kept in the root by reader firmware that shares the card. */
#define ROOT_KEEP_NAME    "My Clippings.txt"

extern "C" bool project_name_char_ok(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '-' || c == '_' || c == ' ';
}

extern "C" const char *project_name_problem(const char *name)
{
    size_t n = name ? strlen(name) : 0;
    if (n == 0) return "Enter a project name";
    if (n > PROJECT_NAME_MAX) return "Project name is too long";
    if (name[0] == ' ') return "Project name must not start with a space";
    if (name[n - 1] == ' ') return "Project name must not end with a space";
    for (size_t i = 0; i < n; i++) {
        if (!project_name_char_ok(name[i]))
            return "Use letters, digits, spaces, - and _ only";
    }
    /* Windows creates this folder on removable drives. */
    if (strcasecmp(name, "System Volume Information") == 0)
        return "This name is reserved";
    return NULL;
}

static const char *mount(void)
{
    const char *mp = sd_card_get_mount_point();
    return mp ? mp : "/sdcard";
}

static const char NEO_LIBRARY[] = "NEO Library";
static const char NEO_BOOK_PREFIX[] = "NEO Library/book-";

extern "C" bool project_is_neo_library(const char *name)
{
    return name && strcmp(name, NEO_LIBRARY) == 0;
}

extern "C" bool project_is_neo_book(const char *name)
{
    if (!name || strncmp(name, NEO_BOOK_PREFIX, sizeof(NEO_BOOK_PREFIX) - 1) != 0)
        return false;
    const char *book = name + sizeof(NEO_LIBRARY);
    if (!book[0] || strchr(book, '/') || strchr(book, '\\') ||
        strlen(name) > PROJECT_REF_MAX) return false;
    return true;
}

extern "C" bool project_is_neo_file(const char *path)
{
    if (!path) return false;
    const char *mp = mount();
    size_t ml = strlen(mp);
    if (strlen(path) <= ml) return false;
    if (strncmp(path, mp, ml) != 0 || path[ml] != '/') return false;
    const char *p = path + ml + 1;
    if (strncmp(p, NEO_LIBRARY, sizeof(NEO_LIBRARY) - 1) != 0 ||
        p[sizeof(NEO_LIBRARY) - 1] != '/') return false;
    p += sizeof(NEO_LIBRARY);
    const char *slash = strchr(p, '/');
    if (!slash || strncmp(p, "book-", 5) != 0 || slash == p + 5) return false;
    if (strncmp(slash, "/chapters/", 10) == 0) {
        const char *file = slash + 10;
        size_t n = strlen(file);
        return n > 5 && strcasecmp(file + n - 5, ".html") == 0 &&
               !strchr(file, '/');
    }
    return (strcmp(slash, "/notes.html") == 0 ||
            strcmp(slash, "/outline.html") == 0 ||
            strcmp(slash, "/darlings.json") == 0);
}

static bool json_write(FILE *file, const char *text, size_t len)
{
    return !len || fwrite(text, 1, len, file) == len;
}

static bool neo_title_valid(const char *title)
{
    if (!title) return false;
    size_t len = strnlen(title, 128);
    if (!len || len >= 128) return false;

    for (size_t i = 0; i < len;) {
        uint32_t cp;
        unsigned char c = (unsigned char)title[i++];
        if (c < 0x80) {
            cp = c;
        } else {
            unsigned continuation;
            if (c >= 0xC2 && c <= 0xDF) {
                cp = c & 0x1F;
                continuation = 1;
            } else if (c >= 0xE0 && c <= 0xEF) {
                cp = c & 0x0F;
                continuation = 2;
            } else if (c >= 0xF0 && c <= 0xF4) {
                cp = c & 0x07;
                continuation = 3;
            } else {
                return false;
            }
            if (i + continuation > len) return false;
            for (unsigned j = 0; j < continuation; j++) {
                unsigned char next = (unsigned char)title[i++];
                if ((next & 0xC0) != 0x80) return false;
                if (j == 0 && ((c == 0xE0 && next < 0xA0) ||
                               (c == 0xED && next >= 0xA0) ||
                               (c == 0xF0 && next < 0x90) ||
                               (c == 0xF4 && next >= 0x90)))
                    return false;
                cp = (cp << 6) | (next & 0x3F);
            }
        }
        if (cp < 0x20 || (cp >= 0x7F && cp <= 0x9F)) return false;
    }
    return true;
}

static bool json_append_codepoint(char *out, size_t out_sz, size_t *used,
                                  uint32_t cp)
{
    char bytes[4];
    size_t count;
    if (cp >= 0xD800 && cp <= 0xDFFF) return false;
    if (cp <= 0x7F) {
        bytes[0] = (char)cp;
        count = 1;
    } else if (cp <= 0x7FF) {
        bytes[0] = (char)(0xC0 | (cp >> 6));
        bytes[1] = (char)(0x80 | (cp & 0x3F));
        count = 2;
    } else if (cp <= 0xFFFF && !(cp >= 0xD800 && cp <= 0xDFFF)) {
        bytes[0] = (char)(0xE0 | (cp >> 12));
        bytes[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        bytes[2] = (char)(0x80 | (cp & 0x3F));
        count = 3;
    } else if (cp <= 0x10FFFF) {
        bytes[0] = (char)(0xF0 | (cp >> 18));
        bytes[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
        bytes[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
        bytes[3] = (char)(0x80 | (cp & 0x3F));
        count = 4;
    } else {
        return false;
    }
    if (*used + count >= out_sz) return false;
    memcpy(out + *used, bytes, count);
    *used += count;
    return true;
}

static bool json_read_hex4(FILE *file, uint32_t *value)
{
    uint32_t cp = 0;
    for (int i = 0; i < 4; i++) {
        int c = fgetc(file);
        unsigned digit;
        if (c >= '0' && c <= '9') digit = (unsigned)(c - '0');
        else if (c >= 'a' && c <= 'f') digit = (unsigned)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') digit = (unsigned)(c - 'A' + 10);
        else return false;
        cp = (cp << 4) | digit;
    }
    *value = cp;
    return true;
}

extern "C" bool project_neo_read_title(const char *book, char *out,
                                        size_t out_sz)
{
    if (!out || !out_sz) return false;
    out[0] = '\0';
    if (!project_is_neo_book(book)) return false;

    char dir[256], path[320];
    project_dir(book, dir, sizeof(dir));
    int n = snprintf(path, sizeof(path), "%s/book.json", dir);
    if (n < 0 || (size_t)n >= sizeof(path)) return false;
    FILE *file = fopen(path, "rb");
    if (!file) return false;

    char key[16];
    size_t key_len = 0, used = 0;
    bool in_key = false, key_escape = false, key_ok = true;
    bool title_key = false, title_value = false, value_escape = false;
    bool found = false;
    int c;
    while ((c = fgetc(file)) != EOF) {
        if (title_value) {
            if (value_escape) {
                value_escape = false;
                switch (c) {
                case '"': case '\\': case '/':
                    if (used + 1 >= out_sz) goto done;
                    out[used++] = (char)c;
                    break;
                case 'b': case 'f': case 'n': case 'r': case 't':
                    goto done;
                case 'u': {
                    uint32_t cp;
                    if (!json_read_hex4(file, &cp)) goto done;
                    if (cp >= 0xD800 && cp <= 0xDBFF) {
                        if (fgetc(file) != '\\' || fgetc(file) != 'u') goto done;
                        uint32_t low;
                        if (!json_read_hex4(file, &low) ||
                            low < 0xDC00 || low > 0xDFFF) goto done;
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                    }
                    if (!json_append_codepoint(out, out_sz, &used, cp)) goto done;
                    break;
                }
                default:
                    goto done;
                }
            } else if (c == '\\') {
                value_escape = true;
            } else if (c == '"') {
                out[used] = '\0';
                found = true;
                break;
            } else {
                if (used + 1 >= out_sz) goto done;
                out[used++] = (char)c;
            }
            continue;
        }

        if (title_key) {
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') continue;
            title_key = false;
            if (c == ':') {
                do {
                    c = fgetc(file);
                } while (c == ' ' || c == '\t' || c == '\r' || c == '\n');
                if (c == '"') title_value = true;
                else break;
                continue;
            }
        }

        if (in_key) {
            if (key_escape) {
                key_escape = false;
                key_ok = false;
            } else if (c == '\\') {
                key_escape = true;
                key_ok = false;
            } else if (c == '"') {
                in_key = false;
                title_key = key_ok && key_len == sizeof("title") - 1 &&
                            memcmp(key, "title", key_len) == 0;
            } else if (key_len < sizeof(key)) {
                key[key_len++] = (char)c;
            } else {
                key_ok = false;
            }
        } else if (c == '"') {
            in_key = true;
            key_escape = false;
            key_ok = true;
            key_len = 0;
        }
    }
done:
    if (fclose(file) != 0) found = false;
    if (found && !neo_title_valid(out)) found = false;
    if (!found) out[0] = '\0';
    return found;
}

static void base36_encode(uint64_t value, char *out, size_t out_sz)
{
    if (!out || !out_sz) return;
    static const char digits[] = "0123456789abcdefghijklmnopqrstuvwxyz";
    char reversed[16];
    size_t used = 0;
    do {
        reversed[used++] = digits[value % 36];
        value /= 36;
    } while (value && used < sizeof(reversed));
    size_t n = used < out_sz - 1 ? used : out_sz - 1;
    for (size_t i = 0; i < n; i++) out[i] = reversed[used - 1 - i];
    out[n] = '\0';
}

static esp_err_t json_insert_chapter(const char *path, const char *after_id,
                                     const char *new_id)
{
    FILE *src = fopen(path, "rb");
    if (!src) return ESP_FAIL;
    const char *base = strrchr(path, '/');
    char tmp[384];
    int n = base
        ? snprintf(tmp, sizeof(tmp), "%.*s/.%s.dtmp",
                   (int)(base - path), path, base + 1)
        : snprintf(tmp, sizeof(tmp), ".%s.dtmp", path);
    if (n < 0 || (size_t)n >= sizeof(tmp)) {
        fclose(src);
        return ESP_ERR_INVALID_SIZE;
    }
    FILE *dst = fopen(tmp, "wb");
    if (!dst) { fclose(src); return ESP_FAIL; }

    bool in_string = false, escaped = false, token_ok = true;
    bool waiting_array = false, in_order = false, order_string = false;
    bool order_escape = false, order_value_ok = true, found_array = false;
    bool has_items = false, found_after = after_id == NULL, inserted = false;
    char token[32], value[40];
    size_t token_len = 0, value_len = 0;
    int c;
    bool ok = true;
    while ((c = fgetc(src)) != EOF) {
        char ch = (char)c;
        if (!in_order) {
            if (waiting_array) {
                if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n' || ch == ':') {
                    ok = json_write(dst, &ch, 1);
                    if (!ok) break;
                    continue;
                }
                if (ch == '[') {
                    in_order = true;
                    found_array = true;
                    waiting_array = false;
                    ok = json_write(dst, &ch, 1);
                    if (!ok) break;
                    continue;
                }
                waiting_array = false;
            }
            if (in_string) {
                if (escaped) {
                    token_ok = false;
                    escaped = false;
                } else if (ch == '\\') {
                    escaped = true;
                    token_ok = false;
                } else if (ch == '"') {
                    in_string = false;
                    waiting_array = token_ok &&
                                    token_len == sizeof("chapterOrder") - 1 &&
                                    memcmp(token, "chapterOrder", token_len) == 0;
                } else if (token_len < sizeof(token)) {
                    token[token_len++] = ch;
                } else {
                    token_ok = false;
                }
            } else if (ch == '"') {
                in_string = true;
                token_len = 0;
                token_ok = true;
            }
            ok = json_write(dst, &ch, 1);
            if (!ok) break;
            continue;
        }

        if (order_string) {
            if (order_escape) {
                order_escape = false;
                order_value_ok = false;
            } else if (ch == '\\') {
                order_escape = true;
                order_value_ok = false;
            } else if (ch == '"') {
                order_string = false;
                ok = json_write(dst, &ch, 1);
                if (!ok) break;
                has_items = true;
                if (after_id && !found_after && order_value_ok &&
                    value_len == strlen(after_id) &&
                    memcmp(value, after_id, value_len) == 0) {
                    found_after = true;
                    inserted = true;
                    ok = json_write(dst, ", \"", 3) &&
                         json_write(dst, new_id, strlen(new_id)) &&
                         json_write(dst, "\"", 1);
                    if (!ok) break;
                }
                continue;
            } else if (value_len < sizeof(value) - 1) {
                value[value_len++] = ch;
            } else {
                order_value_ok = false;
            }
            ok = json_write(dst, &ch, 1);
            if (!ok) break;
            continue;
        }

        if (ch == '"') {
            order_string = true;
            order_escape = false;
            order_value_ok = true;
            value_len = 0;
            ok = json_write(dst, &ch, 1);
        } else if (ch == ']') {
            if (after_id && !found_after) { ok = false; break; }
            if (!after_id && !inserted) {
                if (has_items) ok = json_write(dst, ", ", 2);
                if (ok) ok = json_write(dst, "\"", 1) &&
                             json_write(dst, new_id, strlen(new_id)) &&
                             json_write(dst, "\"", 1);
                if (!ok) break;
                inserted = true;
            }
            in_order = false;
            ok = json_write(dst, &ch, 1);
        } else if (ch == ' ' || ch == '\t' || ch == '\r' ||
                   ch == '\n' || ch == ',') {
            ok = json_write(dst, &ch, 1);
        } else {
            ok = false;
        }
        if (!ok) break;
    }
    if (ferror(src)) ok = false;
    if (!found_array || in_order || order_string || !inserted) ok = false;
    if (fclose(src) != 0) ok = false;
    if (ok && (fflush(dst) != 0 || fsync(fileno(dst)) != 0)) ok = false;
    if (fclose(dst) != 0) ok = false;
    if (!ok) {
        unlink(tmp);
        return ESP_FAIL;
    }
    esp_err_t err = sd_card_replace_with(tmp, path);
    if (err != ESP_OK) unlink(tmp);
    return err;
}

extern "C" esp_err_t project_neo_create_book(const char *title, char *out,
                                               size_t out_sz)
{
    if (!neo_title_valid(title) || !out || out_sz == 0)
        return ESP_ERR_INVALID_ARG;
    char library[256];
    project_dir(NEO_LIBRARY, library, sizeof(library));
    if (!sd_card_is_dir(library)) {
        esp_err_t err = sd_card_mkdir(library);
        if (err != ESP_OK) return err;
    }

    char slug[31] = "";
    size_t at = 0;
    bool dash = true;
    for (const unsigned char *p = (const unsigned char *)title;
         *p && at < sizeof(slug) - 1; p++) {
        unsigned char c = *p;
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9')) {
            slug[at++] = (char)((c >= 'A' && c <= 'Z') ? c + ('a' - 'A') : c);
            dash = false;
        } else if (!dash && at > 0) {
            slug[at++] = '-';
            dash = true;
        }
    }
    while (at && slug[at - 1] == '-') at--;
    slug[at] = '\0';

    std::time_t now = std::time(NULL);
    char timestamp[16];
    base36_encode(now > 0 ? (uint64_t)now * 1000 : 0, timestamp, sizeof(timestamp));
    char folder[64], random_suffix[6];
    bool available = false;
    for (int attempt = 0; attempt < 8; attempt++) {
        static const char digits[] = "0123456789abcdefghijklmnopqrstuvwxyz";
        for (size_t i = 0; i < sizeof(random_suffix) - 1; i++)
            random_suffix[i] = digits[esp_random() % (sizeof(digits) - 1)];
        random_suffix[sizeof(random_suffix) - 1] = '\0';
        int folder_len = slug[0]
            ? snprintf(folder, sizeof(folder), "book-%s-%s-%s", slug, timestamp,
                       random_suffix)
            : snprintf(folder, sizeof(folder), "book-%s-%s", timestamp,
                       random_suffix);
        if (folder_len < 0 || (size_t)folder_len >= sizeof(folder))
            return ESP_ERR_INVALID_SIZE;
        char candidate[320];
        int candidate_len = snprintf(candidate, sizeof(candidate), "%s/%s",
                                     library, folder);
        if (candidate_len < 0 || (size_t)candidate_len >= sizeof(candidate))
            return ESP_ERR_INVALID_SIZE;
        if (!sd_card_file_exists(candidate)) {
            available = true;
            break;
        }
    }
    if (!available) return ESP_ERR_INVALID_STATE;

    char ref[PROJECT_REF_MAX + 1];
    int ref_len = snprintf(ref, sizeof(ref), "%s/%s", NEO_LIBRARY, folder);
    if (ref_len < 0 || (size_t)ref_len >= sizeof(ref) || (size_t)ref_len >= out_sz)
        return ESP_ERR_INVALID_SIZE;

    char book_dir[256], file[320];
    project_dir(ref, book_dir, sizeof(book_dir));
    int n = snprintf(file, sizeof(file), "%s/chapters", book_dir);
    if (n < 0 || (size_t)n >= sizeof(file)) return ESP_ERR_INVALID_SIZE;
    esp_err_t err = sd_card_mkdir(book_dir);
    if (err != ESP_OK) return err;
    err = sd_card_mkdir(file);
    if (err != ESP_OK) { sd_card_remove_tree(book_dir); return err; }

    struct tm utc = {};
    char created[32] = "1970-01-01T00:00:00.000Z";
    if (gmtime_r(&now, &utc)) strftime(created, sizeof(created), "%Y-%m-%dT%H:%M:%S.000Z", &utc);
    char meta[640];
    n = snprintf(meta, sizeof(meta), "{\"id\":\"%s\",\"title\":\"", folder);
    if (n < 0 || (size_t)n >= sizeof(meta)) {
        sd_card_remove_tree(book_dir);
        return ESP_ERR_INVALID_SIZE;
    }
    size_t meta_len = (size_t)n;
    size_t title_len = strlen(title);
    for (size_t i = 0; i < title_len; i++) {
        if (title[i] == '"' || title[i] == '\\') {
            if (meta_len + 1 >= sizeof(meta)) {
                sd_card_remove_tree(book_dir);
                return ESP_ERR_INVALID_SIZE;
            }
            meta[meta_len++] = '\\';
        }
        if (meta_len + 1 >= sizeof(meta)) {
            sd_card_remove_tree(book_dir);
            return ESP_ERR_INVALID_SIZE;
        }
        meta[meta_len++] = title[i];
    }
    n = snprintf(meta + meta_len, sizeof(meta) - meta_len,
        "\",\"subtitle\":\"\",\"series\":\"\",\"author\":\"Anonymous\","
        "\"wordGoal\":0,\"created\":\"%s\",\"modified\":\"%s\","
        "\"chapterOrder\":[],\"tabNames\":{\"notes\":\"Notes\",\"outline\":\"Outline\"}}",
        created, created);
    if (n < 0 || (size_t)n >= sizeof(meta) - meta_len) {
        sd_card_remove_tree(book_dir);
        return ESP_ERR_INVALID_SIZE;
    }
    n += (int)meta_len;
    snprintf(file, sizeof(file), "%s/book.json", book_dir);
    err = sd_card_write_file(file, meta, (size_t)n);
    if (err == ESP_OK) {
        snprintf(file, sizeof(file), "%s/notes.html", book_dir);
        err = sd_card_write_file(file, "", 0);
    }
    if (err == ESP_OK) {
        snprintf(file, sizeof(file), "%s/outline.html", book_dir);
        err = sd_card_write_file(file, "", 0);
    }
    if (err == ESP_OK) {
        snprintf(file, sizeof(file), "%s/darlings.json", book_dir);
        err = sd_card_write_file(file, "[]", 2);
    }
    if (err == ESP_OK) {
        snprintf(file, sizeof(file), "%s/stickies.json", book_dir);
        err = sd_card_write_file(file, "[]", 2);
    }
    if (err != ESP_OK) {
        sd_card_remove_tree(book_dir);
        return err;
    }
    memcpy(out, ref, (size_t)ref_len + 1);
    return ESP_OK;
}

extern "C" esp_err_t project_neo_create_chapter(const char *book,
                                                  const char *after_id,
                                                  char *out_path,
                                                  size_t out_sz)
{
    if (!project_is_neo_book(book) || !project_exists(book) || !out_path)
        return ESP_ERR_INVALID_ARG;
    if (out_sz == 0) return ESP_ERR_INVALID_SIZE;
    out_path[0] = '\0';
    char book_dir[256], meta_path[320], chapter_dir[320];
    project_dir(book, book_dir, sizeof(book_dir));
    snprintf(meta_path, sizeof(meta_path), "%s/book.json", book_dir);
    snprintf(chapter_dir, sizeof(chapter_dir), "%s/chapters", book_dir);

    char id[40], chapter_path[384];
    bool found = false;
    for (unsigned i = 0; i < 8; i++) {
        snprintf(id, sizeof(id), "ch-%08lx", (unsigned long)esp_random());
        int n = snprintf(chapter_path, sizeof(chapter_path), "%s/%s.html", chapter_dir, id);
        if (n < 0 || (size_t)n >= sizeof(chapter_path) || (size_t)n >= out_sz) {
            return ESP_ERR_INVALID_SIZE;
        }
        if (!sd_card_file_exists(chapter_path)) { found = true; break; }
    }
    if (!found) return ESP_ERR_INVALID_STATE;
    esp_err_t err = sd_card_write_file(chapter_path, "<p><br></p>", 11);
    if (err != ESP_OK) return err;
    err = json_insert_chapter(meta_path, after_id, id);
    if (err != ESP_OK) {
        sd_card_delete_file(chapter_path);
        return err;
    }
    snprintf(out_path, out_sz, "%s", chapter_path);
    return ESP_OK;
}

extern "C" void project_dir(const char *name, char *out, size_t out_sz)
{
    snprintf(out, out_sz, "%s/%s", mount(), name ? name : "");
}

/* Every entry of dir (sd_card_list_dir()); false when it cannot be
 * listed. Release *out with sd_card_free_list(). */
static bool scan_dir(const char *dir, sd_card_file_entry_t **out, int *count)
{
    return sd_card_list_dir(dir, out, count) == ESP_OK;
}

extern "C" project_name_t *project_list(int *out_count)
{
    *out_count = -1;
    int count = 0;
    sd_card_file_entry_t *e = NULL;
    if (!scan_dir(mount(), &e, &count)) return NULL;
    project_name_t *out = count ? (project_name_t *)malloc((size_t)count * sizeof(*out)) : NULL;
    if (count && !out) {
        ESP_LOGE(TAG, "project list: out of memory");
        sd_card_free_list(e);
        return NULL;
    }
    int n = 0;
    /* sd_card_list_dir() sorts case-insensitively by name. */
    for (int i = 0; out && i < count; i++) {
        if (!e[i].is_dir || project_name_problem(e[i].name)) continue;
        /* project_name_problem() limits the length: always fits */
        if (snprintf(out[n], sizeof(project_name_t), "%s", e[i].name)
                < (int)sizeof(project_name_t))
            n++;
    }
    sd_card_free_list(e);
    if (n == 0) { free(out); out = NULL; }
    *out_count = n;
    return out;
}

extern "C" bool project_any(void)
{
    int n = 0;
    project_name_t *all = project_list(&n);
    free(all);
    return n != 0;
}

extern "C" bool project_exists(const char *name)
{
    if (!name || !name[0]) return false;
    if (strchr(name, '/') && !project_is_neo_book(name)) return false;
    char dir[256];
    project_dir(name, dir, sizeof(dir));
    if (!sd_card_is_dir(dir)) return false;
    if (!project_is_neo_book(name)) return true;
    char meta[320];
    snprintf(meta, sizeof(meta), "%s/book.json", dir);
    return sd_card_file_exists(meta);
}

extern "C" esp_err_t project_create(const char *name)
{
    if (project_name_problem(name)) return ESP_ERR_INVALID_ARG;
    char dir[64];
    project_dir(name, dir, sizeof(dir));
    if (sd_card_file_exists(dir)) return ESP_ERR_INVALID_STATE;
    esp_err_t err = sd_card_mkdir(dir);
    if (err == ESP_OK) ESP_LOGI(TAG, "Created project %s", name);
    return err;
}

extern "C" esp_err_t project_delete(const char *name)
{
    if (project_is_neo_library(name)) return ESP_ERR_NOT_SUPPORTED;
    if (project_name_problem(name)) return ESP_ERR_INVALID_ARG;
    char dir[64];
    project_dir(name, dir, sizeof(dir));
    if (!sd_card_is_dir(dir)) return ESP_ERR_NOT_FOUND;
    esp_err_t err = sd_card_remove_tree(dir);
    ESP_LOGI(TAG, "Deleted project %s: %s", name, esp_err_to_name(err));
    return err;
}

extern "C" bool project_of_path(const char *path, char *out, size_t out_sz)
{
    if (!path) return false;
    const char *mp = mount();
    size_t ml = strlen(mp);
    if (strlen(path) <= ml) return false;
    if (strncmp(path, mp, ml) != 0 || path[ml] != '/') return false;
    const char *p = path + ml + 1;
    const char *slash = strchr(p, '/');
    if (!slash) return false;
    if (strncmp(p, NEO_LIBRARY, sizeof(NEO_LIBRARY) - 1) == 0 &&
        p[sizeof(NEO_LIBRARY) - 1] == '/') {
        const char *book = slash + 1;
        const char *book_end = strchr(book, '/');
        if (!book_end || strncmp(book, "book-", 5) != 0 ||
            book_end == book + 5 || book_end - book > PROJECT_REF_MAX ||
            !project_is_neo_file(path)) return false;
        size_t prefix = sizeof(NEO_LIBRARY);
        size_t book_len = (size_t)(book_end - book);
        if (prefix + book_len + 1 > out_sz) return false;
        memcpy(out, NEO_LIBRARY, prefix - 1);
        out[prefix - 1] = '/';
        memcpy(out + prefix, book, book_len);
        out[prefix + book_len] = '\0';
        return true;
    }
    if (strchr(slash + 1, '/')) return false;
    size_t n = (size_t)(slash - p);
    if (n == 0 || n > PROJECT_NAME_MAX || n >= out_sz) return false;
    memcpy(out, p, n);
    out[n] = '\0';
    return project_name_problem(out) == NULL;
}

typedef std::vector<std::string> name_list_t;

static void ignore_path(char *out, size_t out_sz)
{
    snprintf(out, out_sz, "%s/" ROOT_IGNORE_NAME, mount());
}

/* The ignore list; false when it exists but cannot be read. */
static bool ignore_load(name_list_t &out)
{
    out.clear();
    char path[96];
    ignore_path(path, sizeof(path));
    if (!sd_card_file_exists(path)) return true;
    char *data = NULL;
    size_t len = 0;
    esp_err_t err = sd_card_read_file(path, &data, &len);
    if (err != ESP_OK || !data) {
        ESP_LOGE(TAG, "Cannot read %s: %s", path, esp_err_to_name(err));
        free(data);
        return false;
    }
    const char *p = data, *end = data + len;
    while (p < end) {
        const char *nl = (const char *)memchr(p, '\n', (size_t)(end - p));
        size_t n = nl ? (size_t)(nl - p) : (size_t)(end - p);
        if (n && p[n - 1] == '\r') n--;
        if (n > 0 && n < sizeof(project_file_name_t) && !memchr(p, '/', n))
            out.emplace_back(p, n);
        p = nl ? nl + 1 : end;
    }
    free(data);
    return true;
}

static esp_err_t ignore_save(const name_list_t &names)
{
    char path[96];
    ignore_path(path, sizeof(path));
    if (names.empty())
        return sd_card_file_exists(path) ? sd_card_delete_file(path) : ESP_OK;
    std::string body;
    for (const std::string &n : names) {
        body += n;
        body += '\n';
    }
    return sd_card_write_file(path, body.data(), body.size());
}

static bool name_listed(const name_list_t &names, const char *name)
{
    for (const std::string &n : names)
        if (strcasecmp(n.c_str(), name) == 0) return true;
    return false;
}

/* A root entry the migration is about: a document, not the readers'
 * clippings file. */
static bool root_doc_candidate(const sd_card_file_entry_t &e)
{
    return !e.is_dir && editor_path_format(e.name, NULL) &&
           strcasecmp(e.name, ROOT_KEEP_NAME) != 0;
}

extern "C" int project_root_docs(project_root_doc_t *out, int max, int *total,
                                 int *unignored)
{
    if (total) *total = 0;
    if (unignored) *unignored = 0;
    if (!out) max = 0;
    name_list_t ignored;
    if (!ignore_load(ignored)) return -1;
    int count = 0;
    sd_card_file_entry_t *e = NULL;
    if (!scan_dir(mount(), &e, &count)) return -1;
    int n = 0, all = 0, free_docs = 0;
    /* sd_card_list_dir() sorts case-insensitively by name. */
    for (int i = 0; i < count; i++) {
        if (!root_doc_candidate(e[i])) continue;
        bool ign = name_listed(ignored, e[i].name);
        all++;
        if (!ign) free_docs++;
        if (n < max) {
            snprintf(out[n].name, sizeof(out[n].name), "%s", e[i].name);
            out[n].ignored = ign;
            n++;
        }
    }
    sd_card_free_list(e);
    if (total) *total = all;
    if (unignored) *unignored = free_docs;
    return n;
}

extern "C" esp_err_t project_root_doc_set_ignored(const char *name, bool ignored)
{
    if (!name || !name[0] || strchr(name, '/') ||
        strlen(name) >= sizeof(project_file_name_t))
        return ESP_ERR_INVALID_ARG;
    name_list_t list;
    if (!ignore_load(list)) return ESP_FAIL;
    /* Drop the entry for this name, and those of files that are gone. */
    name_list_t keep;
    char path[400];
    for (const std::string &n : list) {
        if (strcasecmp(n.c_str(), name) == 0) continue;
        snprintf(path, sizeof(path), "%s/%s", mount(), n.c_str());
        if (sd_card_file_exists(path) && !sd_card_is_dir(path)) keep.push_back(n);
    }
    if (ignored) keep.emplace_back(name);
    return ignore_save(keep);
}

extern "C" bool project_free_file_name(const char *dir, const char *name,
                                       char *out, size_t out_sz)
{
    char path[400];
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    if (!sd_card_file_exists(path)) {
        snprintf(out, out_sz, "%s", name);
        return strlen(name) < out_sz;
    }
    const char *dot = strrchr(name, '.');
    size_t base = dot ? (size_t)(dot - name) : strlen(name);
    const char *ext = dot ? dot : "";
    for (int i = 2; i < 100; i++) {
        snprintf(out, out_sz, "%.*s-%d%s", (int)base, name, i, ext);
        snprintf(path, sizeof(path), "%s/%s", dir, out);
        if (!sd_card_file_exists(path)) return true;
    }
    return false;
}

/* ".<name>.meta" next to a document (see editor.cpp's meta_path_for()). */
static void sidecar_path(const char *dir, const char *name, char *out, size_t out_sz)
{
    snprintf(out, out_sz, "%s/.%s.meta", dir, name);
}

extern "C" esp_err_t project_migrate_root(const char *name, int *moved)
{
    *moved = 0;
    if (project_name_problem(name)) return ESP_ERR_INVALID_ARG;
    name_list_t ignored;
    if (!ignore_load(ignored)) return ESP_FAIL;
    char dir[64];
    project_dir(name, dir, sizeof(dir));
    if (!sd_card_is_dir(dir)) {
        esp_err_t err = project_create(name);
        if (err != ESP_OK) return err;
    }

    int count = 0;
    sd_card_file_entry_t *e = NULL;
    if (!scan_dir(mount(), &e, &count)) return ESP_FAIL;
    esp_err_t ret = ESP_OK;
    for (int i = 0; i < count; i++) {
        if (!root_doc_candidate(e[i]) || name_listed(ignored, e[i].name)) continue;
        char dst_name[256];
        if (!project_free_file_name(dir, e[i].name, dst_name, sizeof(dst_name))) {
            ret = ESP_FAIL;
            continue;
        }
        char src[400], dst[400];
        snprintf(src, sizeof(src), "%s/%s", mount(), e[i].name);
        snprintf(dst, sizeof(dst), "%s/%s", dir, dst_name);
        if (sd_card_rename(src, dst) != ESP_OK) {
            ESP_LOGW(TAG, "Cannot move %s", src);
            ret = ESP_FAIL;
            continue;
        }
        (*moved)++;
        char ms[400], md[400];
        sidecar_path(mount(), e[i].name, ms, sizeof(ms));
        sidecar_path(dir, dst_name, md, sizeof(md));
        if (sd_card_file_exists(ms) && !sd_card_file_exists(md)) sd_card_rename(ms, md);
    }
    sd_card_free_list(e);

    /* The Git configuration and history go with the documents, unless
     * the project already has its own. */
    char src[96], dst[96];
    snprintf(src, sizeof(src), "%s/git.cfg", mount());
    snprintf(dst, sizeof(dst), "%s/git.cfg", dir);
    if (sd_card_file_exists(src) && !sd_card_file_exists(dst)) {
        if (sd_card_rename(src, dst) != ESP_OK) ret = ESP_FAIL;
    }
    snprintf(src, sizeof(src), "%s/.git", mount());
    snprintf(dst, sizeof(dst), "%s/.git", dir);
    if (sd_card_is_dir(src) && !sd_card_file_exists(dst)) {
        if (sd_card_rename(src, dst) != ESP_OK) ret = ESP_FAIL;
    }
    ESP_LOGI(TAG, "Moved %d document(s) into %s", *moved, name);
    return ret;
}

extern "C" void project_stats(const char *name, int *files, uint64_t *bytes)
{
    *files = 0;
    *bytes = 0;
    char dir[256];
    project_dir(name, dir, sizeof(dir));
    if (project_is_neo_book(name)) {
        size_t n = strlen(dir);
        if (n + sizeof("/chapters") > sizeof(dir)) return;
        memcpy(dir + n, "/chapters", sizeof("/chapters"));
    }
    int count = 0;
    sd_card_file_entry_t *e = NULL;
    if (!scan_dir(dir, &e, &count)) return;
    for (int i = 0; i < count; i++) {
        bool document = project_is_neo_book(name)
                      ? (!e[i].is_dir && strcasecmp(strrchr(e[i].name, '.') ? strrchr(e[i].name, '.') : "", ".html") == 0)
                      : (!e[i].is_dir && editor_path_format(e[i].name, NULL));
        if (!document) continue;
        (*files)++;
        *bytes += e[i].size;
    }
    sd_card_free_list(e);
}

/* "last=<value>" metadata files. */
static void meta_read(const char *path, char *out, size_t out_sz)
{
    out[0] = '\0';
    char *data = NULL;
    size_t len = 0;
    if (!sd_card_file_exists(path) || sd_card_read_file(path, &data, &len) != ESP_OK || !data)
        return;
    const char *p = data;
    while (p && *p) {
        const char *nl = strchr(p, '\n');
        size_t l = nl ? (size_t)(nl - p) : strlen(p);
        if (l > 5 && strncmp(p, "last=", 5) == 0) {
            size_t v = l - 5;
            while (v && (p[5 + v - 1] == '\r')) v--;
            if (v >= out_sz) v = out_sz - 1;
            memcpy(out, p + 5, v);
            out[v] = '\0';
            break;
        }
        p = nl ? nl + 1 : NULL;
    }
    free(data);
}

static void meta_write(const char *path, const char *value)
{
    char cur[256];
    meta_read(path, cur, sizeof(cur));
    if (strcmp(cur, value ? value : "") == 0) return;   /* spare the card */
    char body[300];
    int n = snprintf(body, sizeof(body), "last=%s\n", value ? value : "");
    if (n > 0 && n < (int)sizeof(body)) sd_card_write_file(path, body, (size_t)n);
}

extern "C" void project_get_last_file(const char *name, char *out, size_t out_sz)
{
    char path[256];
    snprintf(path, sizeof(path), "%s/%s/" PROJECT_META_NAME, mount(), name);
    meta_read(path, out, out_sz);
    if (strchr(out, '/')) out[0] = '\0';
}

extern "C" void project_set_last_file(const char *name, const char *file)
{
    if (!name || !name[0] || !project_exists(name)) return;
    char path[256];
    snprintf(path, sizeof(path), "%s/%s/" PROJECT_META_NAME, mount(), name);
    meta_write(path, file);
}

extern "C" void projects_get_last(char *out, size_t out_sz)
{
    char path[128];
    snprintf(path, sizeof(path), "%s/" ROOT_META_NAME, mount());
    meta_read(path, out, out_sz);
    if (project_is_neo_library(out) ||
        (project_name_problem(out) && !project_is_neo_book(out))) out[0] = '\0';
}

extern "C" void projects_set_last(const char *name)
{
    if (project_is_neo_library(name)) return;
    char path[64];
    snprintf(path, sizeof(path), "%s/" ROOT_META_NAME, mount());
    meta_write(path, name);
}
