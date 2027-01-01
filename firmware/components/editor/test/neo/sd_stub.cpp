// The SD card functions neo_lib.cpp uses, on the host's file system.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cerrno>
#include <string>
#include <vector>
#include <algorithm>
#include <dirent.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include "sd_card.h"

extern "C" bool sd_card_file_exists(const char *p) { struct stat st; return stat(p, &st) == 0; }
extern "C" bool sd_card_is_dir(const char *p) { struct stat st; return stat(p, &st) == 0 && S_ISDIR(st.st_mode); }
extern "C" esp_err_t sd_card_delete_file(const char *p) { return remove(p) == 0 ? ESP_OK : ESP_FAIL; }
extern "C" esp_err_t sd_card_read_file(const char *path, char **out, size_t *len)
{
    FILE *f = fopen(path, "rb");
    if (!f) return ESP_ERR_NOT_FOUND;
    std::string s;
    char b[4096];
    size_t r;
    while ((r = fread(b, 1, sizeof b, f)) > 0) s.append(b, r);
    fclose(f);
    *out = (char *)malloc(s.size() + 1);
    memcpy(*out, s.data(), s.size());
    (*out)[s.size()] = 0;
    if (len) *len = s.size();
    return ESP_OK;
}
extern "C" esp_err_t sd_card_write_file(const char *path, const char *d, size_t n)
{
    std::string tmp = std::string(path) + ".tmp";
    FILE *f = fopen(tmp.c_str(), "wb");
    if (!f) return ESP_FAIL;
    bool ok = fwrite(d, 1, n, f) == n;
    if (fclose(f)) ok = false;
    if (!ok || rename(tmp.c_str(), path) != 0) return ESP_FAIL;
    return ESP_OK;
}
extern "C" esp_err_t sd_card_update_file(const char *path, const char *d, size_t n)
{
    return sd_card_write_file(path, d, n);
}
extern "C" esp_err_t sd_card_mkdir(const char *path)
{
    std::string t(path);
    for (size_t i = 1; i < t.size(); i++)
        if (t[i] == '/') mkdir(t.substr(0, i).c_str(), 0777);
    return (mkdir(path, 0777) == 0 || errno == EEXIST) ? ESP_OK : ESP_FAIL;
}
struct list_entry { std::string name; bool is_dir; size_t size; };
extern "C" esp_err_t sd_card_list_dir(const char *path, sd_card_file_entry_t **out, int *count)
{
    *out = NULL;
    *count = 0;
    DIR *d = opendir(path);
    if (!d) return ESP_FAIL;
    std::vector<list_entry> v;
    struct dirent *e;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        list_entry x = { e->d_name, false, 0 };
        std::string full = std::string(path) + "/" + e->d_name;
        struct stat st;
        if (stat(full.c_str(), &st) == 0) { x.is_dir = S_ISDIR(st.st_mode); x.size = st.st_size; }
        v.push_back(x);
    }
    closedir(d);
    std::sort(v.begin(), v.end(), [](auto &a, auto &b) {
        if (a.is_dir != b.is_dir) return a.is_dir;
        return strcasecmp(a.name.c_str(), b.name.c_str()) < 0;
    });
    if (!v.empty()) {
        /* the names follow the entries in one block */
        size_t n = v.size() * sizeof(sd_card_file_entry_t), at = n;
        for (auto &x : v) n += x.name.size() + 1;
        char *b = (char *)malloc(n);
        *out = (sd_card_file_entry_t *)b;
        for (size_t i = 0; i < v.size(); i++) {
            memcpy(b + at, v[i].name.c_str(), v[i].name.size() + 1);
            (*out)[i] = { b + at, v[i].is_dir, v[i].size };
            at += v[i].name.size() + 1;
        }
    }
    *count = (int)v.size();
    return ESP_OK;
}
extern "C" void sd_card_free_list(sd_card_file_entry_t *l) { free(l); }

/* the Linux program's log functions (linux/shim/include/esp_log.h) */
#include <cstdarg>
int linux_log_level = 1;     /* errors only */
extern "C" void linux_log(int level, const char *tag, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    fprintf(stderr, "%d %s: ", level, tag);
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
    va_end(ap);
}
