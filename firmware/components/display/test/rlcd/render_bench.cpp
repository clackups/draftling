/* Compare real LVGL FULL/legacy conversion and PARTIAL/packed updates
 * on the host. CPU timings exclude BLE, SPI, panel scan and optics;
 * they are NOT on-device key-to-visible latency measurements. */
#include "lvgl.h"
#include "../../rlcd_rgb565.h"
#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstdint>
#include <string>
#include <vector>

constexpr int W = 400, H = 300, FRAMES = 100;
using Clock = std::chrono::steady_clock;
struct Context {
    bool partial;
    std::vector<uint8_t> fb = std::vector<uint8_t>(W * H / 8, 0xFF);
    std::vector<uint16_t> index;
    std::vector<uint8_t> bit;
    uint64_t pixels = 0;
};

static void flush(lv_display_t *d, const lv_area_t *a, uint8_t *map)
{
    auto &c = *static_cast<Context *>(lv_display_get_user_data(d));
    int w = a->x2 - a->x1 + 1, h = a->y2 - a->y1 + 1;
    auto src = reinterpret_cast<const uint16_t *>(map);
    c.pixels += (uint64_t)w * h;
    if (c.partial) {
        rlcd_blit_rgb565(c.fb.data(), W, H, a->x1, a->y1, w, h, src);
    } else {
        for (int y = a->y1; y <= a->y2; y++) {
            for (int x = a->x1; x <= a->x2; x++) {
                size_t pos = (size_t)x * H + y;
                uint16_t idx = c.index[pos];
                if (*src++ < 0x7FFF) c.fb[idx] &= (uint8_t)~c.bit[pos];
                else c.fb[idx] |= c.bit[pos];
            }
        }
    }
    lv_display_flush_ready(d);
}

static std::vector<std::vector<uint8_t>> run(bool partial)
{
    Context c;
    c.partial = partial;
    if (!partial) {
        c.index.resize(W * H);
        c.bit.resize(W * H);
        for (int x = 0; x < W; x++) for (int y = 0; y < H; y++) {
            size_t pos = (size_t)x * H + y;
            c.index[pos] = (uint16_t)((x / 2) * (H / 4) + (H - 1 - y) / 4);
            c.bit[pos] = (uint8_t)(1u << (7 - ((H - 1 - y) % 4) * 2 - x % 2));
        }
    }
    auto d = lv_display_create(W, H);
    lv_display_set_user_data(d, &c);
    lv_display_set_color_format(d, LV_COLOR_FORMAT_RGB565);
    lv_display_set_flush_cb(d, flush);
    size_t bytes = W * H * 2 / (partial ? 8 : 1);
    std::vector<uint8_t> b1(bytes), b2(bytes);
    lv_display_set_buffers(d, b1.data(), b2.data(), bytes,
                          partial ? LV_DISPLAY_RENDER_MODE_PARTIAL : LV_DISPLAY_RENDER_MODE_FULL);
    auto screen = lv_display_get_screen_active(d);
    lv_obj_set_style_bg_color(screen, lv_color_white(), 0);
    lv_obj_set_style_text_color(screen, lv_color_black(), 0);
    lv_obj_set_style_text_font(screen, &lv_font_montserrat_14, 0);
    lv_obj_t *rows[15];
    for (int i = 0; i < 15; i++) {
        rows[i] = lv_label_create(screen);
        lv_obj_set_pos(rows[i], 3, 3 + i * 19);
        lv_obj_set_width(rows[i], W - 6);
        lv_label_set_long_mode(rows[i], LV_LABEL_LONG_CLIP);
        lv_label_set_text(rows[i], "An unchanged line in the writing window.");
    }
    lv_refr_now(d);
    c.pixels = 0;
    std::vector<std::vector<uint8_t>> frames;
    uint64_t total_us = 0, max_us = 0;
    for (int i = 0; i < FRAMES; i++) {
        std::string text = "Typing: " + std::string(i % 36 + 1, 'a');
        std::string status = "Candidates / characters: " + std::to_string(i);
        auto start = Clock::now();
        lv_label_set_text(rows[5], text.c_str());
        lv_label_set_text(rows[14], status.c_str());
        lv_refr_now(d);
        auto us = (uint64_t)std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - start).count();
        total_us += us;
        max_us = std::max(max_us, us);
        frames.push_back(c.fb);
    }
    std::printf("{\"mode\":\"%s\",\"frames\":%d,\"pixels_per_update\":%llu,"
                "\"host_mean_cpu_us\":%llu,\"host_max_cpu_us\":%llu,\"draw_buffers_bytes\":%zu}\n",
                partial ? "partial_packed" : "full_legacy", FRAMES,
                (unsigned long long)(c.pixels / FRAMES),
                (unsigned long long)(total_us / FRAMES), (unsigned long long)max_us,
                bytes * 2);
    if (!partial) assert(c.pixels == (uint64_t)W * H * FRAMES);
    else assert(c.pixels < (uint64_t)W * H * FRAMES / 2);
    lv_display_delete(d);
    return frames;
}

int main()
{
    lv_init();
    auto before = run(false);
    auto after = run(true);
    assert(before == after);
    puts("All 100 updated display frames are byte-identical.");
    lv_deinit();
}
