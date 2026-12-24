#include "sdkconfig.h"
#if CONFIG_DRAFTLING_DISPLAY_SSD2683

/*
 * Monochrome SSD2683. OTP commands, temperature buckets and the RAM
 * waveform setup follow Zectrix Lab's reference (MIT, see
 * ssd2683_waveform.h). The fast path uses that driver's 0.3 s table
 * as in github.com/csloz/macau-bus-note4, with the corrections from
 * MichalZaniewicz/esphome-zectrix-note4-va e3e034a: differential
 * codes even for a full screen, no fast windows (cumulative edge
 * artifacts). Only the OTP partial method uses a hardware window.
 *
 * LVGL can submit new frames while BUSY is low. The worker keeps only
 * the latest pending frame and compares it with the last completed
 * one. No queue of stale cursor positions builds up while typing.
 */
#include "display.h"
#include "display_margins.h"
#include "display_refresh_mode.h"
#include "epd_fb.h"
#include "ssd2683_pixels.h"
#include "ssd2683_waveform.h"

#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <driver/gpio.h>
#include <driver/spi_master.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

namespace {
using ssd2683::Window;
constexpr char TAG[] = "SSD2683";
constexpr int WIDTH = CONFIG_DRAFTLING_DISPLAY_WIDTH;
constexpr int HEIGHT = CONFIG_DRAFTLING_DISPLAY_HEIGHT;
constexpr int STRIDE = WIDTH / 8;
constexpr size_t FRAME_BYTES = STRIDE * HEIGHT;
constexpr Window SCREEN = {0, STRIDE - 1, 0, HEIGHT - 1};
constexpr int WRITE_HZ = 20000000;
constexpr int READ_HZ = 2000000;
constexpr int IDLE_MS = 2000;
constexpr size_t CHUNK = STRIDE * 2 * 20;  // 20 full rows
static_assert(WIDTH % 8 == 0 && CHUNK <= 4092);

static gpio_num_t s_dc, s_rst, s_busy;
static spi_device_handle_t s_spi;
static uint8_t *s_tx;
static epd_fb_t s_fb = EPD_FB_INIT(WIDTH, HEIGHT);
static bool s_clean = true;   // LVGL side, consumed on flush

/* Hand-off. Only hold the lock for a copy or pointer swap. */
static TaskHandle_t s_worker;
static SemaphoreHandle_t s_lock, s_done;
static uint8_t *s_next;
static bool s_pending, s_force, s_stopping;
static unsigned s_last_ms;
static const char *s_method;  // last non-clean update, under s_lock

/* Only the worker accesses the controller and these buffers. */
static uint8_t *s_frame, *s_prev;
static bool s_valid, s_fast, s_powered;
static int64_t s_power_off_at;
static int s_partials;

static bool send(bool data, const uint8_t *bytes, size_t count)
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

static bool cmd(uint8_t op, std::initializer_list<uint8_t> args = {})
{
    return send(false, &op, 1) &&
           (!args.size() || send(true, args.begin(), args.size()));
}

static bool ready(const char *what, int timeout_ms = 2000)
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

static bool reset()
{
    gpio_set_level(s_rst, 1);
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_set_level(s_rst, 0);
    vTaskDelay(pdMS_TO_TICKS(20));
    gpio_set_level(s_rst, 1);
    vTaskDelay(pdMS_TO_TICKS(10));
    return ready("reset");
}

static bool power_off()
{
    if (!s_powered) return true;
    s_powered = false;  // next operation must start with a hardware reset
    return cmd(0x02, {0x00}) && ready("power off");
}

static void abort_refresh()
{
    /* A failed SPI transfer or missing BUSY pulse can leave the
     * booster running. Shut it down if the controller is idle. A
     * stuck-low controller cannot accept 0x02, so hold it in reset. */
    if (s_powered && gpio_get_level(s_busy)) power_off();
    s_powered = false;
    s_valid = false;
    gpio_set_level(s_rst, 0);
}

/* The controller returns the temperature on SDA (MOSI). Use a separate
 * half-duplex read at 2 MHz, with no dummy clocks. */
static bool full_temperature()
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

static bool setup_otp(bool full, Window w)
{
    if (!reset() || !cmd(0x00, {0x2F, 0x0E}) ||
        !cmd(0xE9, {0x01}) || !ready("OTP init")) return false;
    if (full) {
        if (!full_temperature()) return false;
    } else if (!cmd(0x50, {0x77}) || !cmd(0xE0, {0x00})) {
        return false;
    }
    if (!cmd(0xA5) || !ready("OTP activate")) return false;
    vTaskDelay(pdMS_TO_TICKS(10));
    if (full) return true;
    const int x0 = w.c0 * 8, x1 = w.c1 * 8 + 7;
    return cmd(0x83, {(uint8_t)(x0 >> 8), (uint8_t)x0,
                      (uint8_t)(x1 >> 8), (uint8_t)x1,
                      (uint8_t)(w.y0 >> 8), (uint8_t)w.y0,
                      (uint8_t)(w.y1 >> 8), (uint8_t)w.y1, 0x01});
}

static bool setup_fast()
{
    constexpr auto &lut = ssd2683_waveform::kFastBwWaveform;
    static_assert(lut.size() <= CHUNK);
    return reset() && cmd(0x00, {0x2F, 0x8E}) &&
           cmd(0x01, {0x07, lut[0], lut[1], lut[2], lut[3], lut[4]}) &&
           cmd(0x30, {lut[6]}) && cmd(0x82, {lut[5]}) &&
           cmd(0x06, {0x0F, 0x8B, 0x9C, 0xAA}) &&
           cmd(0xE7, {0x98}) && cmd(0x50, {0x37}) &&
           cmd(0x61, {WIDTH >> 8, WIDTH & 255, HEIGHT >> 8, HEIGHT & 255}) &&
           cmd(0x62, {0x64, 0x53}) && cmd(0x65, {0, 0, 0, 0}) &&
           cmd(0xE9, {0x01}) && ready("waveform init") &&
           cmd(0x20) && send(true, lut.data(), lut.size());
}

static bool write_frame(bool full, Window w)
{
    if (!cmd(0x10) || !ready("RAM")) return false;
    size_t used = 0;
    for (int y = w.y0; y <= w.y1; ++y) {
        for (int c = w.c0; c <= w.c1; ++c) {
            const int i = y * STRIDE + c;
            ssd2683::pack(s_tx + used, full ? 0 : s_prev[i], s_frame[i]);
            used += 2;
        }
        /* End each SPI transaction on a row boundary. */
        if (used + 2 * (w.c1 - w.c0 + 1) > CHUNK || y == w.y1) {
            if (!send(true, s_tx, used)) return false;
            used = 0;
        }
    }
    return true;
}

static bool paint(bool full, bool fast, Window w)
{
    if (fast) {
        if (!s_powered && !setup_fast()) return false;
    } else if (!power_off() || !setup_otp(full, w)) {
        return false;
    }
    if (!write_frame(full, w)) return false;
    if (!s_powered) {
        if (!cmd(0x04) || !ready("power on")) return false;
        s_powered = true;
        if (fast) vTaskDelay(pdMS_TO_TICKS(10));
    }
    if (!cmd(0x12, {0x00})) return false;
    /* A high BUSY before the controller has started is not completion.
     * Require the pulse before recording the new image as displayed. */
    const int64_t deadline = esp_timer_get_time() + 50000;
    while (gpio_get_level(s_busy)) {
        if (esp_timer_get_time() >= deadline) {
            ESP_LOGE(TAG, "BUSY did not assert");
            return false;
        }
        vTaskDelay(1);
    }
    if (!ready("refresh", 5000)) return false;
    if (!fast) return power_off();
    s_power_off_at = esp_timer_get_time() + IDLE_MS * 1000LL;
    return true;
}

static void refresh(bool force)
{
    Window w = SCREEN;
    bool full = force || !s_valid;
    if (!full) {
        w = ssd2683::changes(s_prev, s_frame, STRIDE, HEIGHT);
        if (w.empty()) return;
        full = s_partials >= CONFIG_DRAFTLING_EPD_FULL_REFRESH_INTERVAL;
    }
    const bool fast = !full && s_fast;
    const int64_t start = esp_timer_get_time();
    if (!paint(full, fast, full || fast ? SCREEN : w)) {
        /* Re-establish a known image before any further transitions. */
        abort_refresh();
        if (fast) s_fast = false;  // use OTP for the rest of this boot
        ESP_LOGW(TAG, "Refresh failed, resetting for OTP cleanup");
        full = true;
        if (!paint(true, false, SCREEN)) {
            abort_refresh();
            ESP_LOGE(TAG, "No baseline, will retry at next flush");
            return;
        }
    }
    std::swap(s_prev, s_frame);
    s_valid = true;
    s_partials = full ? 0 : s_partials + 1;
    const unsigned ms = (esp_timer_get_time() - start) / 1000;
    ESP_LOGI(TAG, "%s refresh %u ms", full ? "clean" : fast ? "fast" : "partial", ms);
    if (!full || (fast && !s_fast)) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
        s_method = s_fast ? "fast" : display_refresh_fast() ? "fallback" : "standard";
        s_last_ms = full ? 0 : ms;
        xSemaphoreGive(s_lock);
    }
}

static void panel_task(void *)
{
    for (;;) {
        /* Identical redraws must not keep the analog rails on. Only
         * a completed fast refresh moves this deadline. */
        TickType_t wait = portMAX_DELAY;
        if (s_powered) {
            const int64_t left = s_power_off_at - esp_timer_get_time();
            if (left <= 0) {
                if (!power_off()) abort_refresh();
            } else {
                wait = pdMS_TO_TICKS((left + 999) / 1000);
            }
        }
        ulTaskNotifyTake(pdTRUE, wait);
        xSemaphoreTake(s_lock, portMAX_DELAY);
        const bool draw = s_pending, force = s_force, stop = s_stopping;
        if (draw) std::swap(s_frame, s_next);
        s_pending = s_force = false;
        xSemaphoreGive(s_lock);

        if (draw) refresh(force);
        if (stop) break;
    }
    power_off();
    gpio_set_level(s_rst, 0);
    xSemaphoreGive(s_done);
    vTaskDelete(nullptr);
}
} // namespace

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
    auto alloc = [] { return (uint8_t *)heap_caps_malloc(FRAME_BYTES, MALLOC_CAP_SPIRAM); };
    s_fb.buf = alloc();
    s_next = alloc();
    s_frame = alloc();
    s_prev = alloc();
    s_lock = xSemaphoreCreateMutex();
    s_done = xSemaphoreCreateBinary();
    ESP_ERROR_CHECK(s_tx && s_fb.buf && s_next && s_frame && s_prev && s_lock && s_done
                    ? ESP_OK : ESP_ERR_NO_MEM);
    memset(s_fb.buf, 0xFF, FRAME_BYTES);
    s_fast = display_refresh_fast();
    ESP_ERROR_CHECK(xTaskCreate(panel_task, "ssd2683", 4096, nullptr, 4, &s_worker)
                    == pdPASS ? ESP_OK : ESP_ERR_NO_MEM);
}

void display_clear(uint8_t color)
{
    memset(s_fb.buf, color ? 0xFF : 0, FRAME_BYTES);
    s_clean = true;
}

void display_set_pixel(uint16_t x, uint16_t y, uint8_t color)
{
    const int px = x + display_margin_left(), py = y + display_margin_top();
    epd_fb_set_pixel(&s_fb, px, py, !color);
    epd_fb_mark_dirty(&s_fb, px, py, 1, 1);
}

bool display_push_rgb565(int x, int y, int w, int h, const void *map)
{
    if (!map || w <= 0 || h <= 0) return false;
    epd_fb_push_rgb565(&s_fb, x + display_margin_left(), y + display_margin_top(), w, h, map);
    return true;
}

void display_flush(void)
{
    if (!s_clean && s_fb.x0 < 0) return;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (!s_stopping) {
        memcpy(s_next, s_fb.buf, FRAME_BYTES);
        s_pending = true;
        s_force |= s_clean;
        xTaskNotifyGive(s_worker);
    }
    xSemaphoreGive(s_lock);
    s_clean = false;
    epd_fb_clear_dirty(&s_fb);
}

void display_request_full_refresh(void) { s_clean = true; }
void display_full_refresh(void) { s_clean = true; display_flush(); }

void display_deep_sleep_prepare(void)
{
    /* Drain the last (white) frame before the board cuts panel power. */
    if (!s_lock) return;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    const bool first = !s_stopping;
    if (first) {
        s_stopping = true;
        xTaskNotifyGive(s_worker);
    }
    xSemaphoreGive(s_lock);
    if (first) xSemaphoreTake(s_done, portMAX_DELAY);
}

void display_set_partial_clip(int, int, int, int) {}
void display_sleep(void) {}
void display_wake(void) {}
void display_set_backlight(int) {}
bool display_fast_refresh_supported(void) { return true; }

/* The hardware information page runs on the UI task. Snapshot the
 * timing there so the worker cannot edit a label as it is read. */
const char *display_controller_name(void)
{
    static char text[40];
    if (!s_lock) return "SSD2683";
    xSemaphoreTake(s_lock, portMAX_DELAY);
    const unsigned ms = s_last_ms;
    const char *method = s_method;
    xSemaphoreGive(s_lock);
    if (!method) return "SSD2683";
    if (ms) snprintf(text, sizeof(text), "SSD2683 (%s %u ms)", method, ms);
    else snprintf(text, sizeof(text), "SSD2683 (%s)", method);
    return text;
}

#endif /* CONFIG_DRAFTLING_DISPLAY_SSD2683 */
