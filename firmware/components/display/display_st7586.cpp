/*
 * ST7586S 4-level grey SPI LCD backend (384x160 STN / FSTN modules).
 *
 * Used by the JLX384160G-9805-PN module of the Draftek experiment #003.
 * The register sequence, voltages and SPI timing are the ones of the
 * module's manual (Shenzhen Jinglianxun, JLX384160G-9805-PN, section
 * 7.4); the voltages (Vop, bias) belong to the glass, so other ST7586S
 * modules need their own, passed in display_st7586_config_t.
 *
 * RAM layout: 128 columns x 160 rows, a column being one byte with
 * three pixels, left to right in bits 7-5, 4-2 and 1-0. In the 4-level
 * grey mode (0x38, DDRAM interface 0x02) a pixel's two upper bits are
 * its darkness, 11 black .. 00 white; the third bit of the 3-bit fields
 * is set for black only (as in the manual and in Linux'
 * drivers/gpu/drm/tiny/st7586.c).
 *
 * The backend keeps one byte per pixel (0 white .. 3 black) and a dirty
 * flag per row; display_flush() sends the runs of changed rows over the
 * full width (128 bytes, about 0.2 ms a row at 5 MHz, 33 ms a screen).
 *
 * Pins come from the board header through display_st7586_config().
 */
#include "sdkconfig.h"
#if defined(CONFIG_DRAFTLING_DISPLAY_ST7586)

#include <cassert>
#include <cstring>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <esp_err.h>
#include <esp_log.h>
#include <esp_heap_caps.h>
#include <driver/gpio.h>
#include <driver/ledc.h>
#include <driver/spi_master.h>

#include "display.h"
#include "bl_ledc.h"
#include "display_margins.h"
#include "st7586_gray.h"

static const char *TAG = "DisplayST7586";

#define LCD_SPI_HOST      SPI2_HOST
#define BL_LEDC_TIMER     LEDC_TIMER_3
#define BL_LEDC_CHANNEL   LEDC_CHANNEL_0
#define BL_LEDC_DUTY_MAX  255

#define CHUNK_ROWS        16

static display_st7586_config_t s_cfg = {};
static spi_device_handle_t s_spi = NULL;
static int      s_width = 0, s_height = 0;
static int      s_row_bytes = 0;         /* RAM columns: 3 pixels each */
static uint8_t *s_fb = NULL;             /* a byte per pixel, 0 white .. 3 black */
static bool    *s_row_dirty = NULL;
static uint8_t *s_chunk = NULL;          /* DMA buffer, CHUNK_ROWS rows */
static bool     s_invert = false;
static bool     s_asleep = false;
static int      s_bl_last_pct = CONFIG_DRAFTLING_BACKLIGHT_DEFAULT_PCT;

extern "C" void display_st7586_config(const display_st7586_config_t *cfg)
{
    s_cfg = *cfg;
}

/* One write with the D/C line at level dc. buf must be DMA-capable when
 * longer than 4 bytes. */
static bool spi_write(int dc, const uint8_t *buf, size_t len)
{
    if (len == 0) return true;
    gpio_set_level((gpio_num_t)s_cfg.dc, dc);
    spi_transaction_t t = {};
    t.length = len * 8;
    esp_err_t err;
    if (len <= 4) {
        t.flags = SPI_TRANS_USE_TXDATA;
        memcpy(t.tx_data, buf, len);
        err = spi_device_polling_transmit(s_spi, &t);
    } else {
        t.tx_buffer = buf;
        err = spi_device_transmit(s_spi, &t);
    }
    if (err != ESP_OK) ESP_LOGE(TAG, "SPI write failed: %s", esp_err_to_name(err));
    return err == ESP_OK;
}

/* A command with up to four parameters. */
static void cmd(uint8_t c, const uint8_t *p = NULL, size_t n = 0)
{
    spi_write(0, &c, 1);
    spi_write(1, p, n);
}

static void cmd1(uint8_t c, uint8_t p) { cmd(c, &p, 1); }

static void gpio_out(int pin, int level)
{
    gpio_hold_dis((gpio_num_t)pin);      /* latched for deep sleep */
    gpio_config_t g = {};
    g.pin_bit_mask = 1ULL << pin;
    g.mode         = GPIO_MODE_OUTPUT;
    g.intr_type    = GPIO_INTR_DISABLE;
    gpio_set_level((gpio_num_t)pin, level);
    ESP_ERROR_CHECK(gpio_config(&g));
}

static void mark_all(void)
{
    if (s_row_dirty) memset(s_row_dirty, 1, (size_t)s_height * sizeof(bool));
}

static bool send_rows(int y0, int rows)
{
    const uint8_t win[4] = { 0, (uint8_t)y0, 0, (uint8_t)(y0 + rows - 1) };
    const uint8_t col[4] = { 0, 0, 0, (uint8_t)(s_row_bytes - 1) };
    cmd(0x2A, col, 4);
    cmd(0x2B, win, 4);
    cmd(0x2C);
    for (int r = 0; r < rows; r++)
        st7586_pack_row(s_chunk + (size_t)r * s_row_bytes,
                        s_fb + (size_t)(y0 + r) * s_width, s_width, s_invert);
    return spi_write(1, s_chunk, (size_t)rows * s_row_bytes);
}

static void init_sequence(void)
{
    /* Reset timing of the manual: LOW >= 100 ms, ready 120 ms later. */
    gpio_set_level((gpio_num_t)s_cfg.rst, 1);
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_set_level((gpio_num_t)s_cfg.rst, 0);
    vTaskDelay(pdMS_TO_TICKS(110));
    gpio_set_level((gpio_num_t)s_cfg.rst, 1);
    vTaskDelay(pdMS_TO_TICKS(130));

    cmd(0x11);                           /* sleep out */
    cmd(0x28);                           /* display off until the RAM is written */
    vTaskDelay(pdMS_TO_TICKS(50));
    const uint8_t vop[2] = { (uint8_t)(s_cfg.vop & 0xFF), (uint8_t)(s_cfg.vop >> 8) };
    cmd(0xC0, vop, 2);                   /* LCD voltage (contrast) */
    cmd1(0xC3, (uint8_t)s_cfg.bias);     /* bias ratio */
    cmd1(0xC4, 0x07);                    /* booster x8 */
    cmd1(0xD0, 0x1D);                    /* analog circuits on */
    cmd1(0xB5, 0x00);                    /* no N-line inversion */
    cmd(0x38);                           /* 4-level grey mode */
    cmd1(0x3A, 0x02);                    /* RAM interface: mono / 4 levels */
    cmd1(0x36, 0x00);                    /* scan left to right, top to bottom */
    cmd1(0xB0, (uint8_t)(s_height - 1)); /* duty */
    cmd(0x20);                           /* no inversion */
    const uint8_t fr[4] = { 0x15, 0x15, 0x15, 0x15 };
    cmd(0xF1, fr, 4);                    /* frame rate over temperature */
    cmd1(0xB1, 0x00);                    /* first COM */
}

extern "C" void display_init(int /*pin_a*/, int /*pin_b*/, int /*pin_c*/,
                             int /*pin_d*/, int /*pin_e*/, int /*pin_f*/,
                             int width, int height)
{
    s_width     = width;
    s_height    = height;
    s_row_bytes = width / 3;
    assert(width % 3 == 0 && height <= 160);

    if (s_cfg.bl >= 0)                   /* off until the panel is set up */
        bl_ledc_setup(s_cfg.bl, BL_LEDC_TIMER, BL_LEDC_CHANNEL, LEDC_TIMER_8_BIT,
                      (uint32_t)s_cfg.bl_pwm_hz, LEDC_AUTO_CLK, 0);

    gpio_out(s_cfg.rst, 1);
    gpio_out(s_cfg.dc, 0);
    gpio_hold_dis((gpio_num_t)s_cfg.cs);
    gpio_hold_dis((gpio_num_t)s_cfg.sclk);
    gpio_hold_dis((gpio_num_t)s_cfg.mosi);

    spi_bus_config_t bus = {};
    bus.mosi_io_num   = s_cfg.mosi;
    bus.miso_io_num   = -1;
    bus.sclk_io_num   = s_cfg.sclk;
    bus.quadwp_io_num = -1;
    bus.quadhd_io_num = -1;
    bus.max_transfer_sz = CHUNK_ROWS * s_row_bytes;
    ESP_ERROR_CHECK(spi_bus_initialize(LCD_SPI_HOST, &bus, SPI_DMA_CH_AUTO));

    spi_device_interface_config_t dev = {};
    dev.mode             = 0;
    dev.clock_speed_hz   = s_cfg.spi_clock_hz;
    /* The manual asks for SCL HIGH >= 140 ns, LOW >= 60 ns (200 ns). */
    dev.duty_cycle_pos   = 179;          /* of 256: 70 % */
    dev.cs_ena_pretrans  = 1;
    dev.cs_ena_posttrans = 1;
    dev.spics_io_num     = s_cfg.cs;
    dev.flags            = SPI_DEVICE_HALFDUPLEX;
    dev.queue_size       = 1;
    ESP_ERROR_CHECK(spi_bus_add_device(LCD_SPI_HOST, &dev, &s_spi));

    s_fb = (uint8_t *)heap_caps_calloc(1, (size_t)width * height, MALLOC_CAP_SPIRAM);
    s_row_dirty = (bool *)heap_caps_calloc((size_t)height, sizeof(bool), MALLOC_CAP_INTERNAL);
    s_chunk = (uint8_t *)heap_caps_malloc((size_t)CHUNK_ROWS * s_row_bytes,
                                          MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    assert(s_fb && s_row_dirty && s_chunk);

    init_sequence();
    s_asleep = false;
    display_clear(0xFF);
    display_flush();
    cmd(0x29);                           /* display on */
    display_set_backlight(s_bl_last_pct);

    ESP_LOGI(TAG, "ST7586S %dx%d initialized (4 grey levels, Vop 0x%03X)",
             width, height, (unsigned)s_cfg.vop);
}

extern "C" void display_clear(uint8_t color)
{
    if (!s_fb) return;
    memset(s_fb, color ? 0 : 3, (size_t)s_width * s_height);
    mark_all();
}

extern "C" void display_set_pixel(uint16_t x, uint16_t y, uint8_t color)
{
    int px = (int)x + display_margin_left();
    int py = (int)y + display_margin_top();
    if (!s_fb || px < 0 || py < 0 || px >= s_width || py >= s_height) return;
    uint8_t *d = &s_fb[(size_t)py * s_width + px];
    uint8_t v = color ? 0 : 3;
    if (*d != v) {
        *d = v;
        s_row_dirty[py] = true;
    }
}

extern "C" bool display_push_rgb565(int x, int y, int w, int h, const void *color_map)
{
    if (!s_fb || !color_map || w <= 0 || h <= 0) return false;
    st7586_blit_rgb565(s_fb, s_row_dirty, s_width, s_height,
                       x + display_margin_left(), y + display_margin_top(),
                       w, h, (const uint16_t *)color_map);
    return true;
}

extern "C" void display_flush(void)
{
    if (!s_fb || s_asleep) return;
    int y = 0;
    while (y < s_height) {
        if (!s_row_dirty[y]) { y++; continue; }
        int n = 1;
        while (n < CHUNK_ROWS && y + n < s_height && s_row_dirty[y + n]) n++;
        if (!send_rows(y, n)) return;    /* the rows stay dirty */
        memset(s_row_dirty + y, 0, (size_t)n * sizeof(bool));
        y += n;
    }
}

extern "C" void display_set_invert(bool on)
{
    if (s_invert == on) return;
    s_invert = on;
    mark_all();
    display_flush();
}

extern "C" void display_full_refresh(void)
{
    mark_all();
    display_flush();
}

extern "C" void display_request_full_refresh(void)
{
    mark_all();
}

extern "C" void display_set_partial_clip(int /*x*/, int /*y*/, int /*w*/, int /*h*/)
{
    /* E-paper only. */
}

extern "C" void display_set_backlight(int percent)
{
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;
    s_bl_last_pct = percent;
    if (s_cfg.bl < 0) return;
    bl_ledc_write(BL_LEDC_CHANNEL, bl_ledc_percent_duty(percent, BL_LEDC_DUTY_MAX));
}

extern "C" void display_sleep(void)
{
    if (!s_spi || s_asleep) return;
    int pct = s_bl_last_pct;
    display_set_backlight(0);
    s_bl_last_pct = pct;                 /* for display_wake() */
    cmd(0x28);                           /* display off */
    cmd(0x10);                           /* sleep in */
    vTaskDelay(pdMS_TO_TICKS(120));
    s_asleep = true;
}

extern "C" void display_wake(void)
{
    if (!s_spi || !s_asleep) return;
    cmd(0x11);
    vTaskDelay(pdMS_TO_TICKS(120));
    s_asleep = false;
    mark_all();
    display_flush();
    cmd(0x29);
    display_set_backlight(s_bl_last_pct);
}

extern "C" void display_deep_sleep_prepare(void)
{
    /* The module stays powered in deep sleep: controller to sleep,
     * backlight off, and the lines latched at their idle levels. The
     * caller arms gpio_deep_sleep_hold_en(); display_init() releases
     * the pads after the next boot. */
    if (!s_spi) return;
    display_sleep();
    if (s_cfg.bl >= 0) gpio_hold_en((gpio_num_t)s_cfg.bl);
    gpio_hold_en((gpio_num_t)s_cfg.rst); /* HIGH: not in reset */
    gpio_hold_en((gpio_num_t)s_cfg.cs);  /* HIGH: not selected */
    gpio_hold_en((gpio_num_t)s_cfg.dc);
    gpio_hold_en((gpio_num_t)s_cfg.sclk);
    gpio_hold_en((gpio_num_t)s_cfg.mosi);
}

extern "C" void display_set_shared_i2c_bus(void * /*bus_handle*/)
{
    /* No I2C on this display. */
}

const char *display_controller_name(void)
{
    return "ST7586S";
}

#endif /* CONFIG_DRAFTLING_DISPLAY_ST7586 */
