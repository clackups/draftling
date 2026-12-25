#include "sdkconfig.h"
#if CONFIG_DRAFTLING_DISPLAY_SSD2683

/*
 * Monochrome SSD2683 over 3-wire SPI (the controller answers on the
 * data line). Two refresh methods (F1 -> Settings -> Display ->
 * "Refresh"):
 *
 *   - fast, the default: the shared pulse engine (epd_pulse.h) through
 *     the pulse_*() callbacks below, with the pulse waveform it shares
 *     with the SSD2677 (epd_ssd26xx.h) under the SSD2683's own
 *     voltages, VCOM and 85 Hz frame rate: 4 frames per drive, 4 drives
 *     per changed pixel. Repeated drives through a partial window leave
 *     edge artifacts (MichalZaniewicz/esphome-zectrix-note4-va
 *     e3e034a), so the whole mask is sent every time (full_mask).
 *   - standard: the OTP waveforms, a partial window (0x83) around what
 *     was drawn, and a full refresh every
 *     DRAFTLING_EPD_FULL_REFRESH_INTERVAL updates.
 *
 * Clean refreshes of either method are OTP full refreshes. Only one
 * task talks to the controller: the engine's in fast mode, the one
 * calling display_flush() (under the LVGL lock) in standard mode.
 *
 * The OTP commands, temperature buckets, analog settings and the
 * waveform set-up follow github.com/itopinion/zectrix-note4-epd-demo,
 * commit ca285c9:
 *
 * MIT License
 *
 * Copyright (c) 2026 Zectrix Lab
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */
#include "display.h"
#include "display_margins.h"
#include "display_refresh_mode.h"
#include "epd_fb.h"
#include "epd_pulse.h"
#include "epd_ssd26xx.h"

#include <cstring>
#include <initializer_list>
#include <driver/gpio.h>
#include <driver/spi_master.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

namespace {
constexpr char TAG[] = "SSD2683";
constexpr int WIDTH = CONFIG_DRAFTLING_DISPLAY_WIDTH;
constexpr int HEIGHT = CONFIG_DRAFTLING_DISPLAY_HEIGHT;
constexpr int STRIDE = WIDTH / 8;
constexpr size_t FRAME_BYTES = STRIDE * HEIGHT;
constexpr int WRITE_HZ = 20000000;
constexpr int READ_HZ = 2000000;
constexpr size_t CHUNK = STRIDE * 2 * 20;  // 20 full rows
static_assert(WIDTH % 8 == 0 && CHUNK <= 4092 && SSD26XX_LUT_BYTES <= CHUNK);

constexpr int PULSE_DRIVES = 4;
constexpr int PULSE_FRAMES = 4;
/* The first drive after the rails went off takes a reset, the waveform
 * and the power-up (~200 ms): keep them on between keystrokes. */
constexpr int PULSE_IDLE_MS = 2000;

gpio_num_t s_dc, s_rst, s_busy;
spi_device_handle_t s_spi;
uint8_t *s_tx;                 // DMA-capable transfer buffer
epd_fb_t s_fb = EPD_FB_INIT(WIDTH, HEIGHT);
uint8_t *s_prev;               // standard method: the frame on the glass
bool s_fast;
bool s_clean = true;           // next update is a clean refresh
int s_partials;
bool s_stopped = true;         // before display_init() / after sleep

/* Controller state. Switching the rails off ends the waveform's
 * validity: every operation after it starts with a hardware reset. */
bool s_powered;
bool s_lut_loaded;
bool s_mask_sent;

bool send(bool data, const uint8_t *bytes, size_t count)
{
    gpio_set_level(s_dc, data);
    spi_transaction_t t = {};
    t.length = count * 8;
    t.override_freq_hz = WRITE_HZ;
    if (count <= sizeof(t.tx_data)) {
        t.flags = SPI_TRANS_USE_TXDATA;
        memcpy(t.tx_data, bytes, count);
    } else {
        if (bytes != s_tx) memcpy(s_tx, bytes, count);
        t.tx_buffer = s_tx;
    }
    return spi_device_polling_transmit(s_spi, &t) == ESP_OK;
}

bool cmd(uint8_t op, std::initializer_list<uint8_t> args = {})
{
    return send(false, &op, 1) &&
           (!args.size() || send(true, args.begin(), args.size()));
}

bool ready(const char *what, int timeout_ms = 2000)
{
    const int64_t end = esp_timer_get_time() + timeout_ms * 1000LL;
    while (!gpio_get_level(s_busy)) {
        if (esp_timer_get_time() >= end) {
            ESP_LOGE(TAG, "BUSY timeout at %s", what);
            return false;
        }
        vTaskDelay(1);
    }
    return true;
}

bool reset()
{
    s_powered = s_lut_loaded = false;
    gpio_set_level(s_rst, 1);
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_set_level(s_rst, 0);
    vTaskDelay(pdMS_TO_TICKS(20));
    gpio_set_level(s_rst, 1);
    vTaskDelay(pdMS_TO_TICKS(10));
    return ready("reset");
}

bool power_on()
{
    if (s_powered) return true;
    if (!cmd(0x04) || !ready("power on")) return false;
    s_powered = true;
    return true;
}

bool power_off()
{
    if (!s_powered) return true;
    s_powered = s_lut_loaded = false;
    return cmd(0x02, {0x00}) && ready("power off");
}

/* A failed transfer or a missing BUSY pulse can leave the booster
 * running. Shut it down if the controller still listens, then hold it
 * in reset; the next operation resets it anyway. */
void give_up()
{
    if (s_powered && gpio_get_level(s_busy)) power_off();
    s_powered = s_lut_loaded = false;
    gpio_set_level(s_rst, 0);
}

/* One refresh of what is in RAM. No BUSY pulse means that it did not
 * run. */
bool drive(int timeout_ms)
{
    if (!cmd(0x12, {0x00})) return false;
    bool started = false;
    const bool done = ssd26xx_wait_refresh(s_busy, timeout_ms, &started);
    if (!started || !done) ESP_LOGE(TAG, "refresh: BUSY %s", started ? "timeout" : "did not assert");
    return started && done;
}

/* Rows [y0, y1], byte columns [c0, c1] through DTM1; pack(i, out)
 * makes the two bytes of frame byte i. */
template <typename Pack>
bool send_pixels(int c0, int c1, int y0, int y1, Pack pack)
{
    if (!cmd(0x10) || !ready("RAM")) return false;
    const size_t row = 2 * (c1 - c0 + 1);
    size_t used = 0;
    for (int y = y0; y <= y1; ++y) {
        for (int c = c0; c <= c1; ++c, used += 2) pack(y * STRIDE + c, s_tx + used);
        /* End each SPI transaction on a row boundary. */
        if (used + row > CHUNK || y == y1) {
            if (!send(true, s_tx, used)) return false;
            used = 0;
        }
    }
    return true;
}

/* ---- OTP waveforms: the standard method and every clean refresh ---- */

/* The controller returns the temperature on SDA (MOSI). Use a separate
 * half-duplex read at 2 MHz, with no dummy clocks. */
bool full_temperature()
{
    if (!cmd(0x40) || !ready("temperature")) return false;
    gpio_set_level(s_dc, 1);
    spi_transaction_t t = {};
    t.flags = SPI_TRANS_USE_RXDATA;
    t.rxlength = 8;
    t.override_freq_hz = READ_HZ;
    if (spi_device_polling_transmit(s_spi, &t) != ESP_OK) return false;
    const uint8_t temp = t.rx_data[0];
    const uint8_t bucket = temp <= 5 ? 232 : temp <= 10 ? 235 :
                           temp <= 20 ? 238 : temp <= 30 ? 241 : 244;
    return cmd(0xE0, {0x02}) && cmd(0xE6, {bucket});
}

bool otp_init()
{
    return power_off() && reset() && cmd(0x00, {0x2F, 0x0E}) &&
           cmd(0xE9, {0x01}) && ready("OTP init");
}

bool otp_activate()
{
    if (!cmd(0xA5) || !ready("OTP activate")) return false;
    vTaskDelay(pdMS_TO_TICKS(10));
    return true;
}

bool otp_full(const uint8_t *frame)
{
    /* The OTP full waveform takes 0 as the previous pixel. */
    return otp_init() && full_temperature() && otp_activate() &&
           send_pixels(0, STRIDE - 1, 0, HEIGHT - 1, [&](int i, uint8_t *out) {
               ssd26xx_pack(0, frame[i], out);
           }) &&
           power_on() && drive(5000) && power_off();
}

bool otp_partial(const uint8_t *prev, const uint8_t *frame,
                 int c0, int c1, int y0, int y1)
{
    uint8_t window[9];
    ssd26xx_window(window, c0, c1, y0, y1);
    return otp_init() && cmd(0x50, {0x77}) && cmd(0xE0, {0x00}) &&
           otp_activate() && cmd(0x83) && send(true, window, sizeof(window)) &&
           send_pixels(c0, c1, y0, y1, [&](int i, uint8_t *out) {
               ssd26xx_pack(prev[i], frame[i], out);
           }) &&
           power_on() && drive(5000) && power_off();
}

/* A second try starts from a controller held in reset. */
bool clean_refresh(const uint8_t *frame)
{
    for (int attempt = 0; attempt < 2; ++attempt) {
        if (otp_full(frame)) return true;
        give_up();
    }
    ESP_LOGE(TAG, "clean refresh failed");
    return false;
}

/* ---- Fast method: callbacks of the pulse engine, on its task ---- */

void pulse_load()
{
    static const uint8_t header[SSD26XX_LUT_HEADER] = {
        0x00, 0x2D, 0x2C, 0x78, 0x2D, 0x94, 0x05
    };
    static uint8_t lut[SSD26XX_LUT_BYTES];
    ssd26xx_pulse_lut(lut, header, PULSE_FRAMES);
    const bool ok = power_off() && reset() && cmd(0x00, {0x2F, 0x8E}) &&
        cmd(0x01, {0x07, header[0], header[1], header[2], header[3], header[4]}) &&
        cmd(0x30, {header[6]}) && cmd(0x82, {header[5]}) &&
        cmd(0x06, {0x0F, 0x8B, 0x9C, 0xAA}) &&
        cmd(0xE7, {0x98}) && cmd(0x50, {0x77}) &&  // border follows hold
        cmd(0x61, {WIDTH >> 8, WIDTH & 255, HEIGHT >> 8, HEIGHT & 255}) &&
        cmd(0x62, {0x64, 0x53}) && cmd(0x65, {0, 0, 0, 0}) &&
        cmd(0xE9, {0x01}) && ready("waveform init") &&
        cmd(0x20) && send(true, lut, sizeof(lut));
    s_lut_loaded = ok;
}

/* Runs before every activation (full_mask), so this is also where the
 * waveform comes back after the rails were off. */
void pulse_write_mask(const uint8_t *cur, const uint8_t *drv,
                      int c0, int c1, int y0, int y1)
{
    if (!s_lut_loaded) pulse_load();
    s_mask_sent = s_lut_loaded &&
        send_pixels(c0, c1, y0, y1, [&](int i, uint8_t *out) {
            ssd26xx_pack_drive(cur[i], drv[i], out);
        });
}

bool pulse_activate()
{
    const bool was_on = s_powered;
    bool ok = s_mask_sent && power_on();
    if (ok && !was_on) vTaskDelay(pdMS_TO_TICKS(10));
    ok = ok && drive(2000);
    if (!ok) give_up();
    return ok;
}

void pulse_power_off()
{
    if (!power_off()) give_up();
}

void pulse_clean(const uint8_t *frame)
{
    (void)clean_refresh(frame);
}

bool pulse_start()
{
    epd_pulse_ops_t ops = {};
    ops.width = WIDTH;
    ops.height = HEIGHT;
    ops.drives = PULSE_DRIVES;
    ops.row_align = 1;
    ops.full_mask = true;
    ops.idle_ms = PULSE_IDLE_MS;
    ops.load = pulse_load;
    ops.write_mask = pulse_write_mask;
    ops.activate = pulse_activate;
    ops.power_off = pulse_power_off;
    ops.clean = pulse_clean;
    return epd_pulse_start(&ops);
}

/* ---- Standard method ---- */

void show_standard(bool clean)
{
    if (!clean && memcmp(s_prev, s_fb.buf, FRAME_BYTES) == 0) return;
    if (!clean && s_partials < CONFIG_DRAFTLING_EPD_FULL_REFRESH_INTERVAL) {
        if (otp_partial(s_prev, s_fb.buf, s_fb.x0 / 8, s_fb.x1 / 8, s_fb.y0, s_fb.y1)) {
            ++s_partials;
            memcpy(s_prev, s_fb.buf, FRAME_BYTES);
            return;
        }
        ESP_LOGW(TAG, "partial refresh failed, clean refresh");
        give_up();
    }
    s_partials = 0;
    /* Nothing known on the glass: the next update is a clean one. */
    if (!clean_refresh(s_fb.buf)) s_clean = true;
    memcpy(s_prev, s_fb.buf, FRAME_BYTES);
}
} // namespace

/* ---- display.h public API ---- */

void display_init(int mosi, int sck, int dc, int cs, int rst, int busy,
                  int width, int height)
{
    ESP_ERROR_CHECK(width == WIDTH && height == HEIGHT ? ESP_OK : ESP_ERR_INVALID_ARG);
    s_dc = (gpio_num_t)dc;
    s_rst = (gpio_num_t)rst;
    s_busy = (gpio_num_t)busy;
    gpio_config_t io = {};
    io.pin_bit_mask = (1ULL << dc) | (1ULL << rst);
    io.mode = GPIO_MODE_OUTPUT;
    ESP_ERROR_CHECK(gpio_config(&io));
    gpio_set_level(s_rst, 1);
    gpio_set_level(s_dc, 1);
    io.pin_bit_mask = 1ULL << busy;
    io.mode = GPIO_MODE_INPUT;
    io.pull_up_en = GPIO_PULLUP_ENABLE;
    ESP_ERROR_CHECK(gpio_config(&io));

    spi_bus_config_t bus = {};
    bus.mosi_io_num = mosi;
    bus.miso_io_num = -1;
    bus.sclk_io_num = sck;
    bus.quadwp_io_num = bus.quadhd_io_num = -1;
    bus.max_transfer_sz = CHUNK;
    ESP_ERROR_CHECK(spi_bus_initialize(SPI3_HOST, &bus, SPI_DMA_CH_AUTO));
    spi_device_interface_config_t dev = {};
    dev.clock_speed_hz = WRITE_HZ;
    dev.spics_io_num = cs;
    dev.flags = SPI_DEVICE_HALFDUPLEX | SPI_DEVICE_3WIRE | SPI_DEVICE_NO_DUMMY;
    dev.queue_size = 1;
    ESP_ERROR_CHECK(spi_bus_add_device(SPI3_HOST, &dev, &s_spi));

    s_tx = (uint8_t *)heap_caps_malloc(CHUNK, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
    s_fb.buf = (uint8_t *)heap_caps_malloc(FRAME_BYTES, MALLOC_CAP_SPIRAM);
    ESP_ERROR_CHECK(s_tx && s_fb.buf ? ESP_OK : ESP_ERR_NO_MEM);
    memset(s_fb.buf, 0xFF, FRAME_BYTES);

    s_fast = display_refresh_fast() && pulse_start();
    if (!s_fast) {
        s_prev = (uint8_t *)heap_caps_malloc(FRAME_BYTES, MALLOC_CAP_SPIRAM);
        ESP_ERROR_CHECK(s_prev ? ESP_OK : ESP_ERR_NO_MEM);
    }
    s_stopped = false;
}

void display_clear(uint8_t color)
{
    if (s_stopped) return;
    memset(s_fb.buf, color ? 0xFF : 0, FRAME_BYTES);
    s_clean = true;
}

void display_set_pixel(uint16_t x, uint16_t y, uint8_t color)
{
    if (s_stopped) return;
    const int px = x + display_margin_left(), py = y + display_margin_top();
    epd_fb_set_pixel(&s_fb, px, py, !color);
    epd_fb_mark_dirty(&s_fb, px, py, 1, 1);
}

bool display_push_rgb565(int x, int y, int w, int h, const void *map)
{
    if (s_stopped || !map || w <= 0 || h <= 0) return false;
    epd_fb_push_rgb565(&s_fb, x + display_margin_left(), y + display_margin_top(), w, h, map);
    return true;
}

void display_flush(void)
{
    if (s_stopped || (!s_clean && s_fb.x0 < 0)) return;
    const bool clean = s_clean;
    s_clean = false;
    if (s_fast) epd_pulse_submit(s_fb.buf, clean);
    else        show_standard(clean);
    epd_fb_clear_dirty(&s_fb);
}

void display_request_full_refresh(void) { s_clean = true; }
void display_full_refresh(void) { s_clean = true; display_flush(); }

/* The board's pre-sleep hook calls this before it cuts the panel's
 * supply, and standby_enter_sleep() once more after it. */
void display_deep_sleep_prepare(void)
{
    if (s_stopped) return;
    s_stopped = true;
    if (s_fast) epd_pulse_drain();
    power_off();
    gpio_set_level(s_rst, 0);
}

void display_set_partial_clip(int, int, int, int) {}
void display_sleep(void) {}
void display_wake(void) {}
void display_set_backlight(int) {}
bool display_fast_refresh_supported(void) { return true; }
const char *display_controller_name(void) { return "SSD2683"; }

#endif /* CONFIG_DRAFTLING_DISPLAY_SSD2683 */
