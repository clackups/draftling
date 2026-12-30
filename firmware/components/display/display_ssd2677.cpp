#include "sdkconfig.h"
#if CONFIG_DRAFTLING_DISPLAY_SSD2677

/*
 * Monochrome SSD2677 e-paper panels over 3-wire SPI (the controller
 * answers on the data line): the GoodDisplay GDEH0576T81, 5.76"
 * 920x680, of the Draftek experiment #005. (The reTerminal Sticky's
 * SSD2677 units have their own panel settings and share their SPI bus
 * with the MicroSD card: display_reterminal_sticky.cpp.)
 *
 * Except for the line timing, the panel's register values and OTP waveform choice are those of
 * GoodDisplay's GDEH0576T81 sample code, the scan direction (PSR 0x2F,
 * rows top to bottom) GxEPD2's (GxEPD2_576_GDEH0576T81.cpp). Two
 * refresh methods (F1 -> Settings -> Display -> "Refresh"):
 *
 *   - fast, the default: the shared pulse engine (epd_pulse.h) with
 *     SolarOS's SSD2677 pulse waveform (epd_ssd26xx.h), 3 frames per
 *     drive (49 ms), 9 drives per changed pixel. A key waits for the
 *     running drive, so drives are short; still shorter ones lose more
 *     to the 13 ms each activation adds. Measured with a camera: black
 *     reaches 47 / 74 / 87 % after 1 / 2 / 3 drives, white 20 / 53 /
 *     75 %. The voltages stay the panel's OTP ones.
 *   - standard: the OTP partial waveform over the whole screen (the
 *     only one GoodDisplay supports) and a full refresh every
 *     DRAFTLING_EPD_FULL_REFRESH_INTERVAL updates.
 *
 * Clean refreshes of either method are OTP full refreshes. Only one
 * task talks to the controller: the engine's in fast mode, the one
 * calling display_flush() (under the LVGL lock) in standard mode.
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
constexpr char TAG[] = "SSD2677";
constexpr int WIDTH = CONFIG_DRAFTLING_DISPLAY_WIDTH;
constexpr int HEIGHT = CONFIG_DRAFTLING_DISPLAY_HEIGHT;
constexpr int STRIDE = WIDTH / 8;
constexpr size_t FRAME_BYTES = STRIDE * HEIGHT;
constexpr int WRITE_HZ = 20000000;
constexpr int READ_HZ = 1000000;
constexpr size_t CHUNK = STRIDE * 2 * 17;  // 17 full rows
static_assert(WIDTH % 8 == 0 && CHUNK <= 4092 && SSD26XX_LUT_BYTES <= CHUNK);

constexpr int PULSE_DRIVES = 9;
constexpr int PULSE_FRAMES = 3;
constexpr uint8_t PULSE_PLL = 0x05;        // the fastest rate
/* Switching the rails off and on again delays a key by about 130 ms:
 * keep them on through short pauses. */
constexpr int PULSE_IDLE_MS = 5000;

/* The waveform the controller holds. Any other one starts with a
 * hardware reset. */
enum Waveform { WF_NONE, WF_FULL, WF_PARTIAL, WF_PULSE };

gpio_num_t s_dc, s_rst, s_busy;
spi_device_handle_t s_spi;
uint8_t *s_tx;                 // DMA-capable transfer buffer
epd_fb_t s_fb = EPD_FB_INIT(WIDTH, HEIGHT);
uint8_t *s_prev;               // standard method: the frame on the glass
bool s_fast;
bool s_clean = true;           // next update is a clean refresh
int s_partials;
bool s_stopped = true;         // before display_init() / after sleep

Waveform s_waveform = WF_NONE;
bool s_powered;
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
        return spi_device_polling_transmit(s_spi, &t) == ESP_OK;
    }
    if (bytes != s_tx) memcpy(s_tx, bytes, count);
    t.tx_buffer = s_tx;
    return spi_device_transmit(s_spi, &t) == ESP_OK;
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

bool power_on()
{
    if (s_powered) return true;
    if (!cmd(0x04) || !ready("power on")) return false;
    s_powered = true;
    return true;
}

/* The registers, the waveform and the RAM stay. */
bool power_off()
{
    if (!s_powered) return true;
    s_powered = false;
    return cmd(0x02, {0x00}) && ready("power off");
}

/* Hardware reset and the panel's register set, common to every
 * waveform. The line timing (0x62) is the reTerminal Sticky's, for as
 * many gate lines: GoodDisplay's (0x98 0x98 0x98 0x75 0xCA 0xB2 0x98
 * 0x7E) makes every frame 1.29 times as long. At 72 % of GoodDisplay's
 * the panel shows nothing, below that the controller hangs. */
bool init()
{
    power_off();
    s_waveform = WF_NONE;
    gpio_set_level(s_rst, 0);
    vTaskDelay(pdMS_TO_TICKS(20));
    gpio_set_level(s_rst, 1);
    vTaskDelay(pdMS_TO_TICKS(50));             // loads the OTP settings
    return ready("reset") &&
        cmd(0x00, {0x2F, 0x0E}) && ready("init") &&             // PSR
        cmd(0x06, {0x0F, 0x8B, 0x9C, 0xC1}) &&                  // booster
        cmd(0xE7, {0xC1}) &&
        cmd(0x30, {0x08}) &&                   // frame rate of the waveform
        cmd(0x50, {0x77}) &&                                    // border
        cmd(0x61, {WIDTH >> 8, WIDTH & 255, HEIGHT >> 8, HEIGHT & 255}) &&
        cmd(0x62, {0x76, 0x76, 0x76, 0x5A, 0x9D, 0x8A, 0x76, 0x62}) &&
        cmd(0x65, {0, 0, 0, 0}) &&
        cmd(0xE9, {0x01}) && ready("init");
}

/* The controller did not answer: shut it down if it still listens, and
 * start the next operation with a reset. */
void give_up()
{
    if (s_powered && gpio_get_level(s_busy)) power_off();
    s_powered = false;
    s_waveform = WF_NONE;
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

bool latch_waveform()
{
    if (!cmd(0xA5) || !ready("waveform")) return false;
    vTaskDelay(pdMS_TO_TICKS(10));
    return true;
}

/* The full-refresh waveform for the panel's temperature, which the
 * controller returns on the data line. */
bool load_full()
{
    if (!init() || !cmd(0x40) || !ready("temperature")) return false;
    gpio_set_level(s_dc, 1);
    spi_transaction_t t = {};
    t.flags = SPI_TRANS_USE_RXDATA;
    t.rxlength = 8;
    t.override_freq_hz = READ_HZ;
    if (spi_device_polling_transmit(s_spi, &t) != ESP_OK) return false;
    const uint8_t raw = t.rx_data[0];
    /* 0x00 / 0xFF: no answer, assume room temperature. */
    const int temp = (raw == 0 || raw == 0xFF) ? 25 : (int8_t)raw;
    const uint8_t bucket = temp <= 5 ? 232 : temp <= 10 ? 235 :
                           temp <= 20 ? 238 : temp <= 30 ? 241 : 244;
    ESP_LOGI(TAG, "full refresh, %d C (read 0x%02x)", temp, raw);
    if (!cmd(0xE0, {0x02}) || !cmd(0xE6, {bucket}) || !latch_waveform()) return false;
    s_waveform = WF_FULL;
    return true;
}

bool otp_full(const uint8_t *frame)
{
    return load_full() &&
           send_pixels(0, STRIDE - 1, 0, HEIGHT - 1, [&](int i, uint8_t *out) {
               ssd26xx_pack(frame[i], frame[i], out);
           }) &&
           power_on() && drive(5000) && power_off();
}

bool otp_partial(const uint8_t *prev, const uint8_t *frame)
{
    if (s_waveform != WF_PARTIAL) {
        /* Border left alone. */
        if (!init() || !cmd(0x50, {0x97}) || !cmd(0xE0, {0x00}) || !latch_waveform())
            return false;
        s_waveform = WF_PARTIAL;
    }
    return send_pixels(0, STRIDE - 1, 0, HEIGHT - 1, [&](int i, uint8_t *out) {
               ssd26xx_pack(prev[i], frame[i], out);
           }) &&
           power_on() && drive(5000) && power_off();
}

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
        0x00, 0x78, 0x78, 0x78, 0x78, 0x2C, 0x08
    };
    static uint8_t lut[SSD26XX_LUT_BYTES];
    ssd26xx_pulse_lut(lut, header, PULSE_FRAMES);
    if (init() && cmd(0x20) && send(true, lut, sizeof(lut)) && cmd(0x30, {PULSE_PLL}))
        s_waveform = WF_PULSE;
}

/* A failed load leaves the mask unsent: the engine then shows the
 * frame with a clean refresh. */
void pulse_write_mask(const uint8_t *cur, const uint8_t *drv,
                      int c0, int c1, int y0, int y1)
{
    uint8_t window[9];
    ssd26xx_window(window, c0, c1, y0, y1);
    s_mask_sent = s_waveform == WF_PULSE &&
        cmd(0x83) && send(true, window, sizeof(window)) &&
        send_pixels(c0, c1, y0, y1, [&](int i, uint8_t *out) {
            ssd26xx_pack_drive(cur[i], drv[i], out);
        });
}

bool pulse_activate()
{
    const bool ok = s_waveform == WF_PULSE && s_mask_sent && power_on() && drive(2000);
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
    ops.row_align = 8;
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
        if (otp_partial(s_prev, s_fb.buf)) {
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
    gpio_set_level(s_rst, 1);
    gpio_set_level(s_dc, 1);
    gpio_config_t io = {};
    io.pin_bit_mask = (1ULL << dc) | (1ULL << rst);
    io.mode = GPIO_MODE_OUTPUT;
    ESP_ERROR_CHECK(gpio_config(&io));
    gpio_hold_dis(s_rst);                  // display_deep_sleep_prepare()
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
    ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO));
    spi_device_interface_config_t dev = {};
    dev.clock_speed_hz = WRITE_HZ;
    dev.spics_io_num = cs;
    dev.flags = SPI_DEVICE_HALFDUPLEX | SPI_DEVICE_3WIRE | SPI_DEVICE_NO_DUMMY;
    dev.queue_size = 1;
    ESP_ERROR_CHECK(spi_bus_add_device(SPI2_HOST, &dev, &s_spi));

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
    /* Only the rows drawn since the last frame need comparing. */
    if (s_fast && clean) epd_pulse_submit(s_fb.buf, true);
    else if (s_fast)     epd_pulse_submit_rows(s_fb.buf, false, s_fb.y0, s_fb.y1);
    else                 show_standard(clean);
    epd_fb_clear_dirty(&s_fb);
}

void display_request_full_refresh(void) { s_clean = true; }
void display_full_refresh(void) { s_clean = true; display_flush(); }

/* The panel's supply stays on: the controller's deep sleep, which only
 * a reset ends, so RES is held HIGH until display_init(). */
void display_deep_sleep_prepare(void)
{
    if (s_stopped) return;
    s_stopped = true;
    if (s_fast) epd_pulse_drain();
    power_off();
    cmd(0x07, {0xA5});
    gpio_hold_en(s_rst);
}

void display_set_partial_clip(int, int, int, int) {}
void display_sleep(void) {}
void display_wake(void) {}
void display_set_backlight(int) {}
bool display_fast_refresh_supported(void) { return true; }
const char *display_controller_name(void) { return "SSD2677"; }

#endif /* CONFIG_DRAFTLING_DISPLAY_SSD2677 */
