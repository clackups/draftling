/* Random reads, writes, erases and read errors through the read-ahead:
 * every sector must read as the simulated card holds it. */
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include "diskio_impl.h"
#include "sd_read_ahead.h"

#define N 600
static uint8_t s_disk[N][512];
static const ff_diskio_impl_t *s_io = NULL;
static int s_cmds = 0;
static bool s_error = false;

BYTE ff_diskio_get_pdrv_card(const sdmmc_card_t *) { return 0; }
void ff_diskio_register(BYTE, const ff_diskio_impl_t *io) { s_io = io; }
esp_err_t sdmmc_get_status(sdmmc_card_t *) { return ESP_OK; }
esp_err_t sdmmc_read_sectors(sdmmc_card_t *, void *d, size_t s, size_t n)
{
    s_cmds++;
    if (s + n > N) return ESP_FAIL;
    memcpy(d, s_disk[s], n * 512);
    if (s_error && n > 1) { memset(d, 0xEE, n * 256); return ESP_FAIL; }
    return ESP_OK;
}
esp_err_t sdmmc_write_sectors(sdmmc_card_t *, const void *d, size_t s, size_t n)
{
    memcpy(s_disk[s], d, n * 512);
    return ESP_OK;
}
esp_err_t sdmmc_can_trim(sdmmc_card_t *) { return ESP_OK; }
esp_err_t sdmmc_can_discard(sdmmc_card_t *) { return ESP_FAIL; }
esp_err_t sdmmc_erase_sectors(sdmmc_card_t *, size_t s, size_t n, sdmmc_erase_arg_t)
{
    memset(s_disk[s], 0, n * 512);
    return ESP_OK;
}

int main(void)
{
    sdmmc_card_t card = { { N, 512 } };
    for (int i = 0; i < N; i++) memset(s_disk[i], i * 7 + 1, 512);
    sd_read_ahead_install(&card);
    if (!s_io) { printf("not installed\n"); return 1; }
    std::vector<uint8_t> b(40 * 512);
    int bad = 0;
    uint32_t pos = 0;
    srand(1);
    for (int i = 0; i < 400000; i++) {
        int k = rand() % 100;
        s_error = rand() % 50 == 0;
        uint32_t n = k < 85 ? 1 : 1 + rand() % 40;
        if (k >= 70) pos = rand() % N;
        if (pos >= N) pos = 0;
        if (pos + n > N) n = N - pos;
        if (k < 90) {
            bool want_error = s_error && n > 1;
            DRESULT r = s_io->read(0, b.data(), pos, n);
            if ((r != RES_OK) != want_error) bad++;
            if (r == RES_OK && memcmp(b.data(), s_disk[pos], n * 512) != 0) bad++;
            pos += n;
        } else if (k < 98) {
            for (auto &c : b) c = (uint8_t)rand();
            s_io->write(0, b.data(), pos, n);
            if (rand() % 2) pos = pos > 3 ? pos - 3 : 0;
        } else {
            DWORD r[2] = { pos, pos + n - 1 };
            s_io->ioctl(0, CTRL_TRIM, r);
        }
    }
    s_error = false;
    s_cmds = 0;
    for (uint32_t i = 0; i < N; i++) s_io->read(0, b.data(), i, 1);
    printf("read-ahead: %d wrong; %d sectors in %d commands\n", bad, N, s_cmds);
    return bad != 0 || s_cmds > N / 8;
}
