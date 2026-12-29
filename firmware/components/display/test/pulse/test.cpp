/* Host test of epd_pulse.cpp on a simulated panel, and of the pixel
 * codes and pulse waveform in epd_ssd26xx.h. See run.sh. */
#include "epd_pulse.h"
#include "epd_ssd26xx.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include <unistd.h>
#include <vector>

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#define CHECK(c) do { if (!(c)) { \
    fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); _exit(1); } } while (0)

extern "C" { int linux_log_level = 0; }
extern "C" void linux_log(int, const char *, const char *, ...) {}
static std::atomic<bool> suspended{false};
extern "C" void vTaskSuspend(TaskHandle_t) { suspended = true; }

/* ---- epd_ssd26xx.h ---- */

static uint32_t fnv(const uint8_t *p, size_t n)
{
    uint32_t h = 2166136261u;
    while (n--) h = (h ^ *p++) * 16777619u;
    return h;
}

static void test_codes()
{
    for (int a = 0; a < 256; a++) for (int b = 0; b < 256; b++) {
        uint8_t p[2], d[2];
        ssd26xx_pack(a, b, p);
        ssd26xx_pack_drive(a, b, d);
        for (int x = 0; x < 8; x++) {
            const int ha = (a >> (7 - x)) & 1, hb = (b >> (7 - x)) & 1;
            const int shift = 6 - 2 * (x % 4);
            CHECK(((p[x / 4] >> shift) & 3) == ha * 2 + hb);
            CHECK(((d[x / 4] >> shift) & 3) == (hb ? (ha ? 1 : 2) : 0));
        }
    }
    uint8_t w[9];
    ssd26xx_window(w, 1, 49, 2, 299);
    const uint8_t want[9] = { 0, 8, 1, 0x8F, 0, 2, 1, 0x2B, 1 };
    CHECK(memcmp(w, want, 9) == 0);

    /* The waveforms the panels were tuned with. */
    uint8_t lut[SSD26XX_LUT_BYTES];
    const uint8_t h2677[7] = { 0x00, 0x78, 0x78, 0x78, 0x78, 0x2C, 0x08 };
    const uint8_t h2683[7] = { 0x00, 0x2D, 0x2C, 0x78, 0x2D, 0x94, 0x05 };
    ssd26xx_pulse_lut(lut, h2677, 4);
    CHECK(fnv(lut, sizeof(lut)) == 0x53C9ABA9u);
    ssd26xx_pulse_lut(lut, h2683, 4);
    CHECK(fnv(lut, sizeof(lut)) == 0x962E1D48u);
}

/* ---- The engine on a simulated panel ---- */

static const int W = 64, H = 40, STRIDE = W / 8, DRIVES = 4, IDLE_MS = 150;
static const size_t BYTES = STRIDE * H;
using Clock = std::chrono::steady_clock;

static std::mutex mu;                       /* the panel, below */
static uint8_t ram_cur[BYTES], ram_drv[BYTES], glass[BYTES];
static int drives[W * H];                   /* per pixel, since reset */
static int activations, cleans, offs, writes, fail_next;
static int settles, pauses, unit = 1;
static Clock::time_point last_settle;
static bool full, loaded, on, fresh_mask;
static Clock::time_point last_drive, last_off;

static void p_load() { std::lock_guard<std::mutex> l(mu); loaded = true; }

static void p_write(const uint8_t *cur, const uint8_t *drv, int c0, int c1, int y0, int y1)
{
    std::lock_guard<std::mutex> l(mu);
    CHECK(loaded);
    CHECK(c0 >= 0 && c1 < STRIDE && c0 <= c1 && y0 >= 0 && y1 < H && y0 <= y1);
    if (full) CHECK(c0 == 0 && c1 == STRIDE - 1 && y0 == 0 && y1 == H - 1);
    for (int y = y0; y <= y1; y++) for (int c = c0; c <= c1; c++) {
        ram_cur[y * STRIDE + c] = cur[y * STRIDE + c];
        ram_drv[y * STRIDE + c] = drv[y * STRIDE + c];
    }
    fresh_mask = true;
    writes++;
}

static bool p_activate()
{
    std::this_thread::sleep_for(std::chrono::milliseconds(3));
    std::lock_guard<std::mutex> l(mu);
    if (full) CHECK(fresh_mask);
    fresh_mask = false;
    if (fail_next) { fail_next--; on = false; return false; }
    on = true;
    activations++;
    for (int i = 0; i < W * H; i++) {
        const uint8_t m = 0x80 >> (i % 8);
        if (!(ram_drv[i / 8] & m)) continue;
        drives[i] += unit;
        glass[i / 8] = (glass[i / 8] & ~m) | (ram_cur[i / 8] & m);
    }
    last_drive = Clock::now();
    return true;
}

static void p_off()
{
    std::lock_guard<std::mutex> l(mu);
    if (on) { offs++; last_off = Clock::now(); }
    on = false;
}

static void p_clean(const uint8_t *f)
{
    std::lock_guard<std::mutex> l(mu);
    CHECK(!on);
    memcpy(glass, f, BYTES);
    cleans++;
    loaded = false;
}

template <typename F> static void wait_for(F cond)
{
    for (int ms = 0; ms < 5000; ms++) {
        { std::lock_guard<std::mutex> l(mu); if (cond()) return; }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    CHECK(!"timeout");
}

static void sleep_ms(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

static void test_engine(bool full_mask)
{
    full = full_mask;
    epd_pulse_ops_t ops = {};
    ops.width = W; ops.height = H; ops.drives = DRIVES; ops.row_align = 1;
    ops.full_mask = full; ops.idle_ms = full ? IDLE_MS : 0;
    ops.load = p_load; ops.write_mask = p_write; ops.activate = p_activate;
    ops.power_off = p_off; ops.clean = p_clean;
    CHECK(epd_pulse_start(&ops));

    std::vector<uint8_t> f(BYTES, 0xFF);
    epd_pulse_submit(f.data(), false);
    wait_for([] { return cleans == 1; });

    /* One change: exactly DRIVES drives of the changed pixels. */
    std::vector<uint8_t> g = f;
    g[3 * STRIDE + 2] = 0x5A;
    epd_pulse_submit(g.data(), false);
    wait_for([] { return offs == 1; });
    CHECK(activations == DRIVES && cleans == 1);
    CHECK(writes == (full ? DRIVES : 1));
    for (int i = 0; i < W * H; i++)
        CHECK(drives[i] == ((f[i / 8] ^ g[i / 8]) & (0x80 >> (i % 8)) ? DRIVES : 0));
    CHECK(memcmp(glass, g.data(), BYTES) == 0);
    if (full) CHECK(last_off - last_drive >= std::chrono::milliseconds(IDLE_MS - 5));

    /* The same frame again drives nothing. */
    epd_pulse_submit(g.data(), false);
    sleep_ms(30);
    CHECK(activations == DRIVES);

    /* Rails: with idle_ms a second key finds them on, and identical
     * frames do not keep them on. */
    if (full) {
        g[0] ^= 0x01;
        epd_pulse_submit(g.data(), false);
        wait_for([] { return activations == 2 * DRIVES; });
        sleep_ms(IDLE_MS / 3);
        CHECK(on && offs == 1);
        g[0] ^= 0x01;
        epd_pulse_submit(g.data(), false);
        wait_for([] { return activations == 3 * DRIVES; });
        CHECK(offs == 1);
        for (int i = 0; i < 20; i++) { epd_pulse_submit(g.data(), false); sleep_ms(IDLE_MS / 10); }
        { std::lock_guard<std::mutex> l(mu); CHECK(offs == 2 && !on); }
    }

    /* Typing, reversals included, faster than the panel. */
    std::mt19937 rng(1);
    for (int i = 0; i < 200; i++) {
        const size_t at = rng() % BYTES;
        g[at] ^= (uint8_t)rng();
        if (i & 1) epd_pulse_submit(g.data(), false);
        else epd_pulse_submit_rows(g.data(), false, at / STRIDE, at / STRIDE);
        if (i % 3 == 0) sleep_ms(rng() % 8);
    }
    wait_for([&] { return !on && memcmp(glass, g.data(), BYTES) == 0; });

    /* A panel that does not answer gets a clean refresh. */
    int before = cleans;
    { std::lock_guard<std::mutex> l(mu); fail_next = 1; }
    g[7] ^= 0xFF;
    epd_pulse_submit(g.data(), false);
    wait_for([&] { return cleans == before + 1; });
    CHECK(memcmp(glass, g.data(), BYTES) == 0);

    /* Requested clean refresh, then drain: on the glass, rails off. */
    std::vector<uint8_t> white(BYTES, 0xFF);
    before = cleans;
    g[9] ^= 0xFF;
    epd_pulse_submit(g.data(), false);
    wait_for([] { return on; });
    epd_pulse_submit(white.data(), true);
    epd_pulse_drain();
    CHECK(suspended && !on && cleans == before + 1);
    CHECK(memcmp(glass, white.data(), BYTES) == 0);
}

/* Drain while the rails idle: off at once, not after idle_ms. */
static void test_drain_idle()
{
    full = true;
    epd_pulse_ops_t ops = {};
    ops.width = W; ops.height = H; ops.drives = DRIVES; ops.row_align = 1;
    ops.full_mask = true; ops.idle_ms = 60000;
    ops.load = p_load; ops.write_mask = p_write; ops.activate = p_activate;
    ops.power_off = p_off; ops.clean = p_clean;
    CHECK(epd_pulse_start(&ops));
    std::vector<uint8_t> f(BYTES, 0xFF);
    epd_pulse_submit(f.data(), false);
    wait_for([] { return cleans == 1; });
    f[5] = 0;
    epd_pulse_submit(f.data(), false);
    wait_for([] { return activations == DRIVES; });
    sleep_ms(30);
    CHECK(on);
    const auto t0 = Clock::now();
    epd_pulse_drain();
    CHECK(!on && offs == 1 && Clock::now() - t0 < std::chrono::seconds(2));
}

static void p_settle(const uint8_t *f, bool pause)
{
    std::lock_guard<std::mutex> l(mu);
    for (size_t i = 0; i < BYTES; i++) CHECK(f[i] == ram_cur[i] || on || ram_drv[i] == 0);
    on = true;
    settles++;
    if (pause) pauses++;
    last_settle = Clock::now();
}

/* The touch-up: once after a pause, during long typing every
 * settle_frames frames, not before sleep; rails off afterwards. */
static void test_settle()
{
    full = false;
    epd_pulse_ops_t ops = {};
    ops.width = W; ops.height = H; ops.drives = DRIVES; ops.row_align = 1;
    ops.own_core = true; ops.settle_ms = 100; ops.settle_frames = 5;
    ops.load = p_load; ops.write_mask = p_write; ops.activate = p_activate;
    ops.power_off = p_off; ops.clean = p_clean; ops.settle = p_settle;
    CHECK(epd_pulse_start(&ops));
    std::vector<uint8_t> f(BYTES, 0xFF);
    epd_pulse_submit(f.data(), false);
    wait_for([] { return cleans == 1; });
    sleep_ms(200);
    CHECK(settles == 0);
    f[5] = 0;
    epd_pulse_submit(f.data(), false);
    wait_for([] { return settles == 1 && !on; });
    CHECK(last_settle - last_drive >= std::chrono::milliseconds(95));
    CHECK(activations == DRIVES);
    sleep_ms(250);
    CHECK(settles == 1);
    for (int i = 0; i < 10; i++) {
        f[20 + i] = 0;
        epd_pulse_submit(f.data(), false);
        sleep_ms(30);
    }
    { std::lock_guard<std::mutex> l(mu); CHECK(settles == 3 && pauses == 1); }
    f[40] = 0;
    epd_pulse_submit(f.data(), false);
    epd_pulse_drain();
    CHECK(!on && settles == 3 && memcmp(glass, f.data(), BYTES) == 0);
}

/* Large changes count as several drives per activation; every pixel
 * still gets its DRIVES. */
static void test_units()
{
    full = false;
    epd_pulse_ops_t ops = {};
    ops.width = W; ops.height = H; ops.drives = DRIVES; ops.row_align = 1;
    ops.units = [](size_t n) {
        std::lock_guard<std::mutex> l(mu);
        return unit = n > 100 ? DRIVES / 2 : 1;
    };
    ops.clean_large = true;
    ops.load = p_load; ops.write_mask = p_write; ops.activate = p_activate;
    ops.power_off = p_off; ops.clean = p_clean;
    CHECK(epd_pulse_start(&ops));
    std::vector<uint8_t> f(BYTES, 0xFF);
    epd_pulse_submit(f.data(), false);
    wait_for([] { return cleans == 1; });
    for (int i = 0; i < 50; i++) f[i] = 0;          /* 400 pixels */
    epd_pulse_submit(f.data(), false);
    wait_for([] { return offs == 1; });
    CHECK(activations == 2 && memcmp(glass, f.data(), BYTES) == 0);
    f[200] = 0;
    epd_pulse_submit(f.data(), false);
    wait_for([] { return offs == 2; });
    CHECK(activations == 2 + DRIVES && memcmp(glass, f.data(), BYTES) == 0);
    for (int i = 0; i < W * H; i++)
        CHECK(drives[i] == (f[i / 8] ? 0 : DRIVES));
    /* clean_large: over 1/6 of the frame, a clean refresh instead. */
    for (int i = 0; i < 60; i++) f[i] ^= 0xFF;
    epd_pulse_submit(f.data(), false);
    wait_for([] { return cleans == 2; });
    CHECK(activations == 2 + DRIVES && memcmp(glass, f.data(), BYTES) == 0);
}

/* Pixels that turn white get drives_white, also when they reverse. */
static void test_white()
{
    full = false;
    epd_pulse_ops_t ops = {};
    ops.width = W; ops.height = H; ops.row_align = 1;
    ops.drives = DRIVES; ops.drives_white = DRIVES + 3;
    ops.load = p_load; ops.write_mask = p_write; ops.activate = p_activate;
    ops.power_off = p_off; ops.clean = p_clean;
    CHECK(epd_pulse_start(&ops));
    std::vector<uint8_t> f(BYTES, 0xFF);
    f[5] = 0;
    epd_pulse_submit(f.data(), false);
    wait_for([] { return cleans == 1; });
    f[5] = 0xFF; f[6] = 0;
    epd_pulse_submit(f.data(), false);
    wait_for([] { return offs == 1; });
    CHECK(activations == DRIVES + 3 && memcmp(glass, f.data(), BYTES) == 0);
    for (int i = 0; i < W * H; i++)
        CHECK(drives[i] == (i / 8 == 5 ? DRIVES + 3 : i / 8 == 6 ? DRIVES : 0));
}

int main(int argc, char **argv)
{
    const std::string mode = argc > 1 ? argv[1] : "";
    if (mode == "codes") test_codes();
    else if (mode == "drain") test_drain_idle();
    else if (mode == "white") test_white();
    else if (mode == "units") test_units();
    else if (mode == "settle") test_settle();
    else test_engine(mode == "full");
    printf("pulse %s OK\n", mode.c_str());
    fflush(stdout);
    _exit(0);
}
