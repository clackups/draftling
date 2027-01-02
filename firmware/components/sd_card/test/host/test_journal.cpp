/* Saves a document and stops the program, or lets a file operation fail,
 * at every single operation in turn -- also during the recovery at the
 * next mount. The document must hold the whole old or the whole new text
 * afterwards. */
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <cerrno>
#include "linux_sd_hw.h"
#include "sd_card.h"

static int s_ops = 0, s_stop_at = 0;    /* 0 = never */
static bool s_fail = false;             /* fail instead of stopping */
static bool hit(void)
{
    if (++s_ops != s_stop_at) return false;
    if (!s_fail) _exit(7);
    errno = ENOSPC;
    return true;
}

extern "C" {
FILE *__real_fopen(const char *, const char *);
size_t __real_fwrite(const void *, size_t, size_t, FILE *);
int __real_fflush(FILE *);
int __real_fsync(int);
int __real_ftruncate(int, off_t);
int __real_fclose(FILE *);
int __real_rename(const char *, const char *);
int __real_remove(const char *);

FILE *__wrap_fopen(const char *p, const char *m) { return hit() ? NULL : __real_fopen(p, m); }
size_t __wrap_fwrite(const void *d, size_t s, size_t n, FILE *f)
{
    if (s_ops + 1 == s_stop_at) {   /* half of it reaches the card */
        __real_fwrite(d, 1, s * n / 2, f);
        __real_fflush(f);
    }
    return hit() ? 0 : __real_fwrite(d, s, n, f);
}
int __wrap_fflush(FILE *f) { return hit() ? EOF : __real_fflush(f); }
int __wrap_fsync(int fd) { return hit() ? -1 : __real_fsync(fd); }
int __wrap_ftruncate(int fd, off_t n) { return hit() ? -1 : __real_ftruncate(fd, n); }
int __wrap_fclose(FILE *f)
{
    bool h = hit();
    int r = __real_fclose(f);
    return h ? EOF : r;
}
int __wrap_rename(const char *a, const char *b) { return hit() ? -1 : __real_rename(a, b); }
int __wrap_remove(const char *p) { return hit() ? -1 : __real_remove(p); }

int linux_log_level = 0;
void linux_log(int, const char *, const char *, ...) {}
const char *esp_err_to_name(esp_err_t) { return "error"; }

/* the hardware */
static sdmmc_card_t s_dummy;
esp_err_t gpio_config(const gpio_config_t *) { return ESP_OK; }
esp_err_t gpio_set_level(gpio_num_t, uint32_t) { return ESP_OK; }
esp_err_t spi_bus_initialize(spi_host_device_t, const spi_bus_config_t *, int) { return ESP_OK; }
esp_err_t spi_bus_free(spi_host_device_t) { return ESP_OK; }
esp_err_t esp_vfs_fat_sdmmc_mount(const char *, const sdmmc_host_t *, const void *,
                                  const esp_vfs_fat_mount_config_t *, sdmmc_card_t **c)
{ *c = &s_dummy; return ESP_OK; }
esp_err_t esp_vfs_fat_sdspi_mount(const char *, const sdmmc_host_t *, const sdspi_device_config_t *,
                                  const esp_vfs_fat_mount_config_t *, sdmmc_card_t **c)
{ *c = &s_dummy; return ESP_OK; }
esp_err_t esp_vfs_fat_sdcard_unmount(const char *, sdmmc_card_t *) { return ESP_OK; }
esp_err_t esp_vfs_fat_sdcard_format_cfg(const char *, sdmmc_card_t *,
                                        const esp_vfs_fat_mount_config_t *) { return ESP_OK; }
esp_err_t esp_vfs_fat_info(const char *, uint64_t *, uint64_t *) { return ESP_OK; }
uint8_t ff_diskio_get_pdrv_card(const sdmmc_card_t *) { return 0; }
esp_err_t sdmmc_get_status(sdmmc_card_t *) { return ESP_OK; }
void sdmmc_card_print_info(FILE *, const sdmmc_card_t *) {}
esp_err_t sdmmc_read_sectors(sdmmc_card_t *, void *, size_t, size_t) { return ESP_OK; }
}

static const char *DOC = "./Proj/doc.md";
static std::string slurp(const char *p)
{
    FILE *f = __real_fopen(p, "rb");
    if (!f) return "(none)";
    std::string s;
    char b[4096];
    size_t n;
    while ((n = fread(b, 1, sizeof(b), f)) > 0) s.append(b, n);
    __real_fclose(f);
    return s;
}
static void put(const std::string &s)
{
    FILE *f = __real_fopen(DOC, "wb");
    __real_fwrite(s.data(), 1, s.size(), f);
    __real_fclose(f);
}
static std::string text(char c, size_t n)
{
    std::string s;
    for (size_t i = 0; i < n; i++) s += (char)(c + i % 23);
    return s;
}
static bool leftovers(void)
{
    return access("./.draftling-save.dtmp", F_OK) == 0 || access("./.draftling-save.journal", F_OK) == 0;
}

/* Run fn in a child that stops at operation n. Returns its exit code. */
template <class F> static int child(int n, bool fail, F fn)
{
    fflush(stdout);
    pid_t p = fork();
    if (p == 0) {
        fclose(stderr);
        s_ops = 0; s_stop_at = 0;
        _exit(fn(n, fail));
    }
    int st = 0;
    waitpid(p, &st, 0);
    return WIFEXITED(st) ? WEXITSTATUS(st) : 99;
}

static int s_bad = 0, s_checks = 0;
static void check(bool ok, const char *what, int i, int n, int m)
{
    s_checks++;
    if (!ok && s_bad++ < 20) printf("FAIL %s: case %d, operation %d / %d\n", what, i, n, m);
}

int main(void)
{
    char dir[] = "/tmp/sdjournalXXXXXX";
    if (!mkdtemp(dir) || chdir(dir) != 0) return 1;
    mkdir("./Proj", 0755);

    /* old size (-1 = no file), new size */
    static const int cases[][2] = { { 5000, 5200 }, { 5000, 4000 }, { 5000, 5000 }, { 0, 300 },
                                    { 300, 0 }, { -1, 700 }, { 100000, 131072 }, { 5000, 140000 },
                                    { -1, 140000 } };
    for (int i = 0; i < (int)(sizeof(cases) / sizeof(cases[0])); i++) {
        std::string was = cases[i][0] < 0 ? "(none)" : text('A', cases[i][0]);
        std::string now = text('a', cases[i][1]);
        size_t cut = now.size() / 3;
        auto reset = [&] { __real_remove(DOC); if (cases[i][0] >= 0) put(was); };
        auto save = [&](int n, bool fail) {
            if (sd_card_init(-1, -1, -1, ".") != ESP_OK) return 50;
            s_ops = 0; s_stop_at = n; s_fail = fail;
            return sd_card_write_file_parts(DOC, now.data(), cut, now.data() + cut,
                                            now.size() - cut) == ESP_OK ? 0 : 1;
        };
        auto mount = [&](int n, bool) {
            s_ops = 0; s_stop_at = n; s_fail = false;
            return sd_card_init(-1, -1, -1, ".") == ESP_OK ? 0 : 50;
        };
        reset();
        check(child(0, false, save) == 0 && slurp(DOC) == now && !leftovers(), "save", i, 0, 0);

        for (int fail = 0; fail < 2; fail++) {
            for (int n = 1; n < 200; n++) {
                int done = 0;
                for (int m = 0; m < 60; m++) {   /* the recovery is stopped too */
                    reset();
                    int r = child(n, fail, save);
                    done = r;
                    if (m == 0 && r == 1) {
                        /* A failed save says so; the text is not lost. */
                        std::string s = slurp(DOC);
                        check(s == was || leftovers() || access("./Proj/.doc.md.dnew", F_OK) == 0,
                              "failed save", i, n, 0);
                    }
                    int mr = m ? child(m, false, mount) : 0;
                    if (m && mr != 7) { m = 60; }
                    child(0, false, mount);
                    std::string s = slurp(DOC);
                    check(s == was || s == now ||
                          (cases[i][0] < 0 && s.empty() && r == 1), "whole text", i, n, m);
                    if (r == 0) check(s == now, "saved text", i, n, m);
                    check(!leftovers(), "leftovers", i, n, m);
                }
                if (!fail && done != 7) break;   /* past the last operation */
                if (fail && done == 0 && n > 40) break;
            }
        }
    }
    printf("%d checks, %d failed\n", s_checks, s_bad);
    std::string rm = std::string("rm -rf ") + dir;
    if (system(rm.c_str())) {}
    return s_bad != 0;
}
