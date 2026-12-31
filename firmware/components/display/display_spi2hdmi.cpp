#include "sdkconfig.h"
#if defined(CONFIG_DRAFTLING_DISPLAY_SPI2HDMI)

/*
 * Sipeed SPI2HDMI module: an FPGA with a framebuffer that takes the
 * commands of an ILI9341 over SPI or QSPI and shows the picture on an
 * HDMI monitor. Protocol from the module's wiki page
 * (wiki.sipeed.com/hardware/en/modules/spi2hdmi/spi2hdmi.html) and
 * Sipeed's MIT-licensed drivers (github.com/sipeed/SPI2HDMI_demo).
 *
 *   - IO3 HIGH while RST is released selects QSPI, until the next reset.
 *   - Register write: opcode 0x02, 24-bit address 0x00 <cmd> 0x00,
 *     parameters, all on one lane. Pixel write: opcode 0x32, address
 *     0x002C00 (RAMWR), RGB565 high byte first on four lanes.
 *   - 0x8B picks the HDMI mode (0: 640x480 at 60 Hz, 1: 1280x720 at
 *     30 Hz), 0x88 the zoom. There is no 1:1 canvas in 720p: it is at
 *     most 640x360, every pixel shown as a 2x2 block.
 *   - The module drops the rest of a transfer when its 512-byte input
 *     FIFO overflows, which narrow windows cause (every row costs it a
 *     memory burst of up to 8 us): windows are at least MIN_COLS wide.
 *   - Nothing can be read back. TE, high during the blanking of every
 *     frame, is the only sign of life; its rate also tells the mode.
 *
 * The display type (display_type.h) is the resolution: MODES[].
 * Ctrl+Alt+D (next type) leaves a mode the monitor does not accept.
 */

#include <cassert>
#include <cstdio>
#include <cstring>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <esp_heap_caps.h>
#include <driver/gpio.h>
#include <driver/spi_master.h>

#include "display.h"
#include "display_margins.h"
#include "display_panel.h"
#include "display_type.h"

static const char *TAG = "DisplaySPI2HDMI";

#define HDMI_SPI_HOST   SPI2_HOST
#define OP_WRITE_REG    0x02
#define OP_WRITE_PIX    0x32

#define CMD_INVOFF      0x20
#define CMD_DISPOFF     0x28
#define CMD_DISPON      0x29
#define CMD_CASET       0x2A
#define CMD_PASET       0x2B
#define CMD_RAMWR       0x2C
#define CMD_MADCTL      0x36
#define CMD_COLMOD      0x3A
#define CMD_SCALESET    0x88
#define CMD_MODESET     0x8B

/* A row of 128 pixels takes 12.8 us at 40 MHz on four lanes. */
#define MIN_COLS        128
/* Pixels per transfer, from internal DMA memory. */
#define CHUNK_PIXELS    8192

struct hdmi_mode_t {
    int16_t     width, height;     /* canvas */
    uint8_t     mode;              /* MODESET */
    const char *name;
};

static const hdmi_mode_t MODES[] = {
    { 640, 480, 0, "640x480" },
    { 640, 360, 1, "1280x720" },
};
#define MODE_COUNT ((int)(sizeof(MODES) / sizeof(MODES[0])))
static_assert(sizeof(MODES) / sizeof(MODES[0]) == CONFIG_DRAFTLING_DISPLAY_TYPES,
              "DRAFTLING_DISPLAY_TYPES must match MODES[]");

static display_spi2hdmi_config_t s_cfg = {};
static const hdmi_mode_t *s_mode = &MODES[0];
static spi_device_handle_t s_spi = NULL;
static uint16_t *s_fb = NULL;          /* PSRAM, s_width x s_height */
static uint16_t *s_chunk = NULL;       /* internal, byte-swapped */
static int  s_width = 0, s_height = 0;
static bool s_asleep = false;
static int  s_te_hz = -1;              /* -1 TE not wired, 0 silent */

/* Changed columns of each row (x1 > x2: none), so that a keystroke does
 * not send everything between the cursor line and the title bar. */
struct row_span_t { int16_t x1, x2; };
static row_span_t *s_rows = NULL;

const char *display_resolution_name(int type)
{
    return type >= 1 && type <= MODE_COUNT ? MODES[type - 1].name : "?";
}

extern "C" void display_spi2hdmi_config(const display_spi2hdmi_config_t *cfg)
{
    s_cfg = *cfg;
    int t = display_type_get();
    if (t >= 1 && t <= MODE_COUNT) s_mode = &MODES[t - 1];
    display_panel_set_size(s_mode->width, s_mode->height);
}

static void send(uint8_t opcode, uint8_t cmd, const void *data, size_t len, uint32_t flags)
{
    spi_transaction_ext_t t = {};
    t.base.flags     = SPI_TRANS_VARIABLE_CMD | SPI_TRANS_VARIABLE_ADDR | flags;
    t.base.cmd       = opcode;
    t.base.addr      = (uint32_t)cmd << 8;
    t.command_bits   = 8;
    t.address_bits   = 24;
    t.base.length    = len * 8;
    t.base.tx_buffer = len ? data : NULL;
    ESP_ERROR_CHECK_WITHOUT_ABORT(spi_device_polling_transmit(s_spi, &t.base));
}

static void write_reg(uint8_t cmd, const uint8_t *data = NULL, size_t len = 0)
{
    send(OP_WRITE_REG, cmd, data, len, 0);
}

static void write_reg1(uint8_t cmd, uint8_t value)
{
    write_reg(cmd, &value, 1);
}

/* Send a rectangle of the framebuffer, a window of whole rows at a time. */
static void write_rect(int x1, int y1, int x2, int y2)
{
    const int w = x2 - x1 + 1;
    const int rows_max = CHUNK_PIXELS / w;
    const uint8_t cols[4] = { (uint8_t)(x1 >> 8), (uint8_t)x1,
                              (uint8_t)(x2 >> 8), (uint8_t)x2 };
    write_reg(CMD_CASET, cols, 4);
    while (y1 <= y2) {
        int n = y2 - y1 + 1;
        if (n > rows_max) n = rows_max;
        const int last = y1 + n - 1;
        const uint8_t rows[4] = { (uint8_t)(y1 >> 8), (uint8_t)y1,
                                  (uint8_t)(last >> 8), (uint8_t)last };
        write_reg(CMD_PASET, rows, 4);
        uint16_t *d = s_chunk;
        for (int y = y1; y <= last; y++) {
            const uint16_t *s = s_fb + (size_t)y * s_width + x1;
            for (int i = 0; i < w; i++) *d++ = __builtin_bswap16(s[i]);
        }
        send(OP_WRITE_PIX, CMD_RAMWR, s_chunk, (size_t)w * n * 2, SPI_TRANS_MODE_QIO);
        y1 = last + 1;
    }
}

/* Frame rate from two rising edges of TE; 0 when it does not pulse. */
static int measure_te_hz(void)
{
    int64_t edge = 0;
    const int64_t end = esp_timer_get_time() + 120 * 1000;
    int prev = gpio_get_level((gpio_num_t)s_cfg.te);
    for (int64_t now; (now = esp_timer_get_time()) < end; ) {
        int level = gpio_get_level((gpio_num_t)s_cfg.te);
        if (level && !prev) {
            if (edge) return (int)((1000000 + (now - edge) / 2) / (now - edge));
            edge = now;
        }
        prev = level;
    }
    return 0;
}

static void select_qspi_and_reset(void)
{
    /* CS may still be held from deep sleep. */
    gpio_hold_dis((gpio_num_t)s_cfg.cs);
    gpio_config_t out = {};
    out.mode = GPIO_MODE_OUTPUT;
    out.pin_bit_mask = BIT64(s_cfg.cs) | BIT64(s_cfg.rst) | BIT64(s_cfg.io[3]);
    gpio_set_level((gpio_num_t)s_cfg.cs, 1);
    gpio_set_level((gpio_num_t)s_cfg.io[3], 1);
    gpio_set_level((gpio_num_t)s_cfg.rst, 0);
    ESP_ERROR_CHECK(gpio_config(&out));
    vTaskDelay(pdMS_TO_TICKS(2) + 1);
    gpio_set_level((gpio_num_t)s_cfg.rst, 1);
    vTaskDelay(pdMS_TO_TICKS(10) + 1);     /* IO3 stays HIGH meanwhile */
}

extern "C" void display_init(int, int, int, int, int, int, int width, int height)
{
    s_width  = width;
    s_height = height;

    const size_t fb_size = (size_t)width * height * sizeof(uint16_t);
    s_fb = (uint16_t *)heap_caps_malloc(fb_size, MALLOC_CAP_SPIRAM);
    s_chunk = (uint16_t *)heap_caps_malloc(CHUNK_PIXELS * sizeof(uint16_t),
                                           MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    s_rows = (row_span_t *)heap_caps_malloc(height * sizeof(row_span_t),
                                            MALLOC_CAP_INTERNAL);
    assert(s_fb && s_chunk && s_rows);

    select_qspi_and_reset();

    spi_bus_config_t bus = {};
    bus.sclk_io_num  = s_cfg.sclk;
    bus.data0_io_num = s_cfg.io[0];
    bus.data1_io_num = s_cfg.io[1];
    bus.data2_io_num = s_cfg.io[2];
    bus.data3_io_num = s_cfg.io[3];
    bus.data4_io_num = bus.data5_io_num = bus.data6_io_num = bus.data7_io_num = -1;
    bus.max_transfer_sz = CHUNK_PIXELS * 2 + 16;
    bus.flags = SPICOMMON_BUSFLAG_MASTER;   /* no _QUAD, see display_st77922.cpp */
    ESP_ERROR_CHECK(spi_bus_initialize(HDMI_SPI_HOST, &bus, SPI_DMA_CH_AUTO));

    spi_device_interface_config_t dev = {};
    dev.mode           = 0;
    dev.clock_speed_hz = s_cfg.spi_clock_hz;
    dev.spics_io_num   = s_cfg.cs;
    dev.flags          = SPI_DEVICE_HALFDUPLEX;
    dev.queue_size     = 1;
    ESP_ERROR_CHECK(spi_bus_add_device(HDMI_SPI_HOST, &dev, &s_spi));

    /* Blank until the first frame is in: a reset keeps the old picture. */
    write_reg(CMD_DISPOFF);
    write_reg1(CMD_MODESET, s_mode->mode);
    vTaskDelay(pdMS_TO_TICKS(50) + 1);      /* the video clock locks again */
    write_reg1(CMD_SCALESET, 0);            /* the largest canvas */
    write_reg1(CMD_COLMOD, 0x55);           /* RGB565 */
    write_reg1(CMD_MADCTL, 0x00);           /* RGB order */
    write_reg(CMD_INVOFF);
    display_clear(0x00);
    display_flush();
    write_reg(CMD_DISPON);

    if (s_cfg.te >= 0) {
        gpio_config_t in = {};
        in.mode = GPIO_MODE_INPUT;
        in.pull_down_en = GPIO_PULLDOWN_ENABLE;
        in.pin_bit_mask = BIT64(s_cfg.te);
        ESP_ERROR_CHECK(gpio_config(&in));
        s_te_hz = measure_te_hz();
        const int want = s_mode->mode ? 30 : 60;
        if (s_te_hz == 0)
            ESP_LOGW(TAG, "no TE pulses: module without 5 V, or TE not connected");
        else if (s_te_hz < want - 5 || s_te_hz > want + 5)
            ESP_LOGW(TAG, "TE at %d Hz, expected %d: the module did not take "
                     "the commands (check SCK, CS, IO0-IO3)", s_te_hz, want);
    }
    ESP_LOGI(TAG, "%s, QSPI %d kHz, TE %d Hz", s_mode->name,
             s_cfg.spi_clock_hz / 1000, s_te_hz);
}

static void mark_dirty(int x1, int y1, int x2, int y2)
{
    for (int y = y1; y <= y2; y++) {
        row_span_t *r = &s_rows[y];
        if (r->x1 > r->x2) {
            r->x1 = (int16_t)x1;
            r->x2 = (int16_t)x2;
        } else {
            if (x1 < r->x1) r->x1 = (int16_t)x1;
            if (x2 > r->x2) r->x2 = (int16_t)x2;
        }
    }
}

extern "C" void display_clear(uint8_t color)
{
    memset(s_fb, color ? 0xFF : 0x00, (size_t)s_width * s_height * sizeof(uint16_t));
    for (int y = 0; y < s_height; y++) s_rows[y] = { 0, (int16_t)(s_width - 1) };
}

extern "C" void display_set_pixel(uint16_t x, uint16_t y, uint8_t color)
{
    int px = (int)x + display_margin_left();
    int py = (int)y + display_margin_top();
    if (px >= s_width || py >= s_height) return;
    s_fb[(size_t)py * s_width + px] = color ? 0xFFFF : 0x0000;
    mark_dirty(px, py, px, py);
}

extern "C" bool display_push_rgb565(int x, int y, int w, int h, const void *color_map)
{
    if (w <= 0 || h <= 0) return true;
    x += display_margin_left();
    y += display_margin_top();
    int x2 = x + w - 1, y2 = y + h - 1;
    if (x2 >= s_width)  x2 = s_width - 1;
    if (y2 >= s_height) y2 = s_height - 1;
    if (x < 0 || y < 0 || x2 < x || y2 < y) return true;

    const uint16_t *src = (const uint16_t *)color_map;
    for (int row = y; row <= y2; row++, src += w)
        memcpy(s_fb + (size_t)row * s_width + x, src, (size_t)(x2 - x + 1) * 2);
    mark_dirty(x, y, x2, y2);
    return true;
}

extern "C" void display_set_partial_clip(int, int, int, int)
{
    /* No-op: always flush what changed. */
}

extern "C" void display_flush(void)
{
    if (s_asleep) return;                   /* display_wake() sends it all */
    for (int y = 0; y < s_height; y++) {
        if (s_rows[y].x1 > s_rows[y].x2) continue;
        /* A run of changed rows, as wide as the widest of them. */
        const int y1 = y;
        int x1 = s_rows[y].x1, x2 = s_rows[y].x2;
        for (; y < s_height && s_rows[y].x1 <= s_rows[y].x2; y++) {
            if (s_rows[y].x1 < x1) x1 = s_rows[y].x1;
            if (s_rows[y].x2 > x2) x2 = s_rows[y].x2;
            s_rows[y] = { 1, 0 };
        }
        if (x2 - x1 + 1 < MIN_COLS) {
            x2 = x1 + MIN_COLS - 1;
            if (x2 >= s_width) {
                x2 = s_width - 1;
                x1 = s_width - MIN_COLS;
            }
        }
        write_rect(x1, y1, x2, y - 1);
    }
}

extern "C" void display_full_refresh(void)
{
    mark_dirty(0, 0, s_width - 1, s_height - 1);
    display_flush();
}

extern "C" void display_request_full_refresh(void)
{
    /* No partial-refresh state to latch. */
}

extern "C" void display_set_backlight(int)
{
    /* The monitor's own business. */
}

extern "C" void display_sleep(void)
{
    if (s_asleep) return;
    s_asleep = true;
    write_reg(CMD_DISPOFF);
}

extern "C" void display_wake(void)
{
    if (!s_asleep) return;
    s_asleep = false;
    display_full_refresh();
    write_reg(CMD_DISPON);
}

extern "C" void display_deep_sleep_prepare(void)
{
    /* A black picture, also in the memory: it stays after a reset. CS is
     * held HIGH so that the floating lines cannot send anything; the
     * module pulls RST up itself. */
    s_asleep = false;
    display_clear(0x00);
    display_flush();
    display_sleep();
    gpio_hold_en((gpio_num_t)s_cfg.cs);
}

extern "C" void display_set_shared_i2c_bus(void *)
{
    /* No I2C. */
}

const char *display_controller_name(void)
{
    static char name[64];
    snprintf(name, sizeof(name), "SPI2HDMI (QSPI), HDMI %s%s",
             s_mode->mode ? "1280x720 30 Hz" : "640x480 60 Hz",
             s_te_hz == 0 ? ", no TE signal" : "");
    return name;
}

#endif /* CONFIG_DRAFTLING_DISPLAY_SPI2HDMI */
