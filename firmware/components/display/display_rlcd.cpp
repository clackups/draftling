#include "sdkconfig.h"
#if defined(CONFIG_DRAFTLING_DISPLAY_RLCD)

#include <cstdio>
#include <cstring>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <esp_log.h>
#include <esp_heap_caps.h>
#include <esp_timer.h>
#include <driver/gpio.h>
#include <driver/spi_master.h>
#include <esp_lcd_panel_io.h>

#include "display.h"
#include "display_margins.h"
#include "display_type.h"
#include "rlcd_rgb565.h"

/* RLCD_T1: the MicroJournal Rev.8 "type 1" module is compiled in.
 * RLCD_T2: the panel(s) with the 2x4-pixel RAM layout (Waveshare
 * RLCD-4.2, Rev.8 "type 2" YDP420H001-V3). Both on the Rev.8, which
 * picks one at boot from the display type (display_type.h): type 1 =
 * the "type 1" module, type 2 = the YDP420. */
#if defined(CONFIG_DRAFTLING_RLCD_REV8_TYPE1)
#define RLCD_T1 1
#endif
#if !defined(CONFIG_DRAFTLING_RLCD_REV8_TYPE1) || defined(CONFIG_DRAFTLING_RLCD_PANEL_YDP420)
#define RLCD_T2 1
#endif

static const char *TAG = "Display";

static esp_lcd_panel_io_handle_t s_io_handle = NULL;
static uint8_t *s_disp_buf = NULL;
static int s_disp_len = 0;
static int s_width = 0;
static int s_height = 0;
static int s_rst_pin = -1;
static int s_dc_pin = -1;
static int s_cs_pin = -1;
static int s_sck_pin = -1;
static int s_mosi_pin = -1;
static bool s_asleep = false;
/* RLCD has no BUSY signal; the parameter is accepted for API
 * compatibility with the e-paper drivers and ignored. */

/* The "type 1" module is driven this session (set in display_init()). */
#if defined(RLCD_T1) && !defined(RLCD_T2)
static const bool s_t1 = true;
#elif defined(RLCD_T1)
static bool s_t1 = false;
#else
static const bool s_t1 = false;
#endif

#if defined(CONFIG_DRAFTLING_RLCD_PACKED_RENDER)
static bool s_dirty = true;
#endif

#if defined(RLCD_T2) && !defined(CONFIG_DRAFTLING_RLCD_PACKED_RENDER)
/* Landscape LUT: for each (x,y) store the byte index and bit mask */
static uint16_t *s_pixel_index_lut = NULL;  /* width * height entries */
static uint8_t  *s_pixel_bit_lut   = NULL;  /* width * height entries */
#endif

/* Runtime "Inverted screen" toggle (Settings menu, persisted in NVS by
 * the editor). When set, display_flush() sends the bitwise complement
 * of the framebuffer instead of the framebuffer itself, so pixels that
 * are normally "active" (ink, bit=0 -- see display_set_pixel) show the
 * background and vice versa. s_disp_buf itself always keeps holding
 * the un-inverted logical pixel state so toggling this does not
 * require re-rendering anything -- just a fresh flush. s_invert_buf is
 * a same-size PSRAM scratch buffer that holds the complemented bytes
 * for the duration of the SPI send. */
static bool     s_invert     = false;
static uint8_t *s_invert_buf = NULL;

#if defined(RLCD_T1)
/* MicroJournal Rev.8 "type 1" display module (the older one): another
 * RAM layout than the ST7305 panels above, as in Micro Journal's
 * ST7305_4p2_BW_DisplayDriver with RLCD_TYPE 1. Its RAM is 150 bytes
 * x 200 rows (window 0x05..0x36 x 0x00..0xC7, 30000 bytes): row r is
 * landscape columns 2r and 2r + 1, and each byte holds two 4-bit
 * groups for two neighbouring landscape rows (high nibble = even
 * panel row, counted from the bottom). That is 2 bits per pixel: a
 * group is the column pair. Upstream fills a group whole for one
 * pixel, so a column pair shares one dot (half the horizontal
 * resolution, which smeared small text on hardware). The bits of a
 * group alternate between the two columns, as in the type 2 layout
 * (bit = 7 - (source * 2 + column parity)): each landscape row is two
 * panel sources here, and a column owns one bit of each. Giving a
 * column two neighbouring bits instead (commit 7fb0d51) mixed the two
 * columns on every dot, still blurred. s_disp_buf keeps the frame at
 * 1 bit per pixel, row-major, and display_flush() packs it into
 * s_panel_buf. T1_X0_MASK: the group bits of the even (left) column,
 * 0xA (the upper bit of each pair, as in the type 2 layout); text is
 * sharp with it on hardware, while 0x5 (swapped) was not. */
#define T1_ROW_BYTES 150
#define T1_ROWS      200
#define T1_LEN       (T1_ROW_BYTES * T1_ROWS)
#ifndef T1_X0_MASK
#define T1_X0_MASK   0xA
#endif
#define T1_X1_MASK   (0xF & ~T1_X0_MASK)
static uint8_t *s_panel_buf = NULL;
#endif

#if defined(RLCD_T2) && !defined(CONFIG_DRAFTLING_RLCD_PACKED_RENDER)
static void init_landscape_lut(int width, int height)
{
    int h4 = height / 4;
    for (int y = 0; y < height; y++) {
        int inv_y = height - 1 - y;
        int block_y = inv_y / 4;
        int local_y = inv_y % 4;
        for (int x = 0; x < width; x++) {
            int byte_x = x / 2;
            int local_x = x % 2;
            uint32_t index = byte_x * h4 + block_y;
            uint8_t bit = 7 - (local_y * 2 + local_x);
            int lut_idx = x * height + y;
            s_pixel_index_lut[lut_idx] = (uint16_t)index;
            s_pixel_bit_lut[lut_idx]   = (uint8_t)(1 << bit);
        }
    }
}
#endif

static void send_command(uint8_t cmd)
{
    esp_lcd_panel_io_tx_param(s_io_handle, cmd, NULL, 0);
}

static void send_data(uint8_t data)
{
    esp_lcd_panel_io_tx_param(s_io_handle, -1, &data, 1);
}

static bool send_buffer(const uint8_t *data, int len)
{
    esp_err_t err = esp_lcd_panel_io_tx_color(s_io_handle, -1, data, len);
    if (err != ESP_OK) ESP_LOGE(TAG, "RLCD transfer failed: %s", esp_err_to_name(err));
    return err == ESP_OK;
}

#if defined(RLCD_T1)
static void init_seq_type1(void);
#endif
#if defined(RLCD_T2)
static void init_seq_type2(void);
#endif

static void hw_reset(void)
{
    gpio_set_level((gpio_num_t)s_rst_pin, 1);
    vTaskDelay(pdMS_TO_TICKS(50));
    gpio_set_level((gpio_num_t)s_rst_pin, 0);
    vTaskDelay(pdMS_TO_TICKS(20));
    gpio_set_level((gpio_num_t)s_rst_pin, 1);
    vTaskDelay(pdMS_TO_TICKS(50));
}

extern "C" void display_init(int mosi, int sck, int dc, int cs, int rst,
                             int busy, int width, int height)
{
    (void)busy;  /* RLCD has no BUSY signal */
    s_width = width;
    s_height = height;
    s_rst_pin = rst;
    s_dc_pin = dc;
    s_cs_pin = cs;
    s_sck_pin = sck;
    s_mosi_pin = mosi;
    s_asleep = false;

    /* Init SPI bus */
    spi_bus_config_t bus_cfg = {};
    bus_cfg.miso_io_num   = -1;
    bus_cfg.mosi_io_num   = mosi;
    bus_cfg.sclk_io_num   = sck;
    bus_cfg.quadwp_io_num = -1;
    bus_cfg.quadhd_io_num = -1;
    bus_cfg.max_transfer_sz = width * height;
    ESP_ERROR_CHECK(spi_bus_initialize(SPI3_HOST, &bus_cfg, SPI_DMA_CH_AUTO));

    /* Create LCD panel IO over SPI */
    esp_lcd_panel_io_spi_config_t io_cfg = {};
    io_cfg.dc_gpio_num      = (gpio_num_t)dc;
    io_cfg.cs_gpio_num      = (gpio_num_t)cs;
    io_cfg.pclk_hz          = 10 * 1000 * 1000;
    io_cfg.lcd_cmd_bits     = 8;
    io_cfg.lcd_param_bits   = 8;
    io_cfg.spi_mode         = 0;
    io_cfg.trans_queue_depth = 10;
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)SPI3_HOST, &io_cfg, &s_io_handle));

    /* Configure RST GPIO */
    gpio_config_t gpio_cfg = {};
    gpio_cfg.intr_type    = GPIO_INTR_DISABLE;
    gpio_cfg.mode         = GPIO_MODE_OUTPUT;
    gpio_cfg.pin_bit_mask = (1ULL << rst);
    gpio_cfg.pull_up_en   = GPIO_PULLUP_ENABLE;
    ESP_ERROR_CHECK(gpio_config(&gpio_cfg));

    /* Allocate framebuffer in PSRAM */
    s_disp_len = (width * height) / 8;
    s_disp_buf = (uint8_t *)heap_caps_malloc(s_disp_len, MALLOC_CAP_SPIRAM);
    assert(s_disp_buf);

    /* Scratch buffer for the "Inverted screen" option; see s_invert. */
    s_invert_buf = (uint8_t *)heap_caps_malloc(s_disp_len, MALLOC_CAP_SPIRAM);
    assert(s_invert_buf);

#if defined(RLCD_T1) && defined(RLCD_T2)
    s_t1 = (display_type_get() == 1);
#endif
#if defined(RLCD_T1)
    if (s_t1) {
        s_panel_buf = (uint8_t *)heap_caps_malloc(T1_LEN, MALLOC_CAP_SPIRAM);
        assert(s_panel_buf);
    }
#endif
#if defined(RLCD_T2) && !defined(CONFIG_DRAFTLING_RLCD_PACKED_RENDER)
    if (!s_t1) {
        /* Allocate and initialise LUTs in PSRAM */
        int total_pixels = width * height;
        s_pixel_index_lut = (uint16_t *)heap_caps_malloc(total_pixels * sizeof(uint16_t), MALLOC_CAP_SPIRAM);
        s_pixel_bit_lut   = (uint8_t  *)heap_caps_malloc(total_pixels * sizeof(uint8_t),  MALLOC_CAP_SPIRAM);
        assert(s_pixel_index_lut && s_pixel_bit_lut);
        init_landscape_lut(width, height);
    }
#endif

    /* Hardware reset & RLCD init sequence */
    hw_reset();

#if defined(RLCD_T1)
    if (s_t1) init_seq_type1();
#endif
#if defined(RLCD_T2)
    if (!s_t1) init_seq_type2();
#endif

    display_clear(0xFF);
    display_flush();

    ESP_LOGI(TAG, "RLCD %dx%d initialized (%s)", width, height,
             display_controller_name());
}

#if defined(RLCD_T1)
static void init_seq_type1(void)
{
    /* MicroJournal Rev.8 "type 1" module: Micro Journal's RLCD_TYPE 1
     * sequence (ST7305_4p2_BW_DisplayDriver::Initial_ST7305(), then
     * High_Power_Mode() and display_on()). Upstream draws black as a
     * set bit and ends with inversion off; ink is a clear bit here, so
     * inversion stays on (see display_set_pixel). */
    send_command(0xD6); send_data(0x17); send_data(0x02);
    send_command(0xD1); send_data(0x01);
    send_command(0xC0); send_data(0x11); send_data(0x04);
    send_command(0xC1); send_data(0x41); send_data(0x41); send_data(0x41); send_data(0x41);
    send_command(0xC2); send_data(0x19); send_data(0x19); send_data(0x19); send_data(0x19);
    send_command(0xC4); send_data(0x41); send_data(0x41); send_data(0x41); send_data(0x41);
    send_command(0xC5); send_data(0x19); send_data(0x19); send_data(0x19); send_data(0x19);
    send_command(0xD8); send_data(0xA6); send_data(0xE9);
    send_command(0xB2); send_data(0x05);
    send_command(0xB3); send_data(0xE5); send_data(0xF6); send_data(0x05); send_data(0x46);
                        send_data(0x77); send_data(0x77); send_data(0x77); send_data(0x77);
                        send_data(0x76); send_data(0x45);
    send_command(0xB4); send_data(0x05); send_data(0x46); send_data(0x77); send_data(0x77);
                        send_data(0x77); send_data(0x77); send_data(0x76); send_data(0x45);
    send_command(0x62); send_data(0x32); send_data(0x03); send_data(0x1F);
    send_command(0xB7); send_data(0x13);
    send_command(0xB0); send_data(0x64);
    send_command(0x11);
    vTaskDelay(pdMS_TO_TICKS(255));
    send_command(0xC9); send_data(0x00);
    send_command(0x36); send_data(0x48);
    send_command(0x3A); send_data(0x11);
    send_command(0xB9); send_data(0x20);
    send_command(0xB8); send_data(0x29);
    send_command(0x21);
    send_command(0x2A); send_data(0x12); send_data(0x2B);
    send_command(0x2B); send_data(0x00); send_data(0xC7);
    send_command(0x35); send_data(0x00);
    send_command(0xD0); send_data(0xFF);
    send_command(0x39);                     /* LPM */
    send_command(0x29);
    send_command(0x38);                     /* HPM */
    send_command(0x29);
    send_command(0x21);                     /* inversion on: ink = clear bit */
}
#endif /* RLCD_T1 */

#if defined(RLCD_T2)
static void init_seq_type2(void)
{
#if defined(CONFIG_DRAFTLING_RLCD_PANEL_YDP420)
    /* Osptek YDP420H001-V3 (MicroJournal Rev.8): the panel supplier's
     * ST7305-family sequence, as in Micro Journal's
     * ST7305_4p2_BW_DisplayDriver (RLCD_TYPE 2, the "new supplier"
     * module): other gate / source voltages and EQ timing than the
     * Waveshare panel, frame rate 0x05, and the voltages set again
     * after High Power Mode is entered. Same RAM layout (2x4-pixel
     * bytes, window 0x12..0x2A x 0x00..0xC7). Upstream draws black as
     * a set bit with inversion off; this driver draws ink as a clear
     * bit (see display_set_pixel), so inversion is switched on at the
     * end instead, as on the Waveshare panel. */
    send_command(0xD6); send_data(0x13); send_data(0x02);
    send_command(0xD1); send_data(0x01);
    send_command(0xC0); send_data(0x12); send_data(0x0A);
    send_command(0xC1); send_data(0x73); send_data(0x3E); send_data(0x3C); send_data(0x3C);
    send_command(0xC2); send_data(0x00); send_data(0x21); send_data(0x23); send_data(0x23);
    send_command(0xC4); send_data(0x32); send_data(0x5C); send_data(0x5A); send_data(0x5A);
    send_command(0xC5); send_data(0x32); send_data(0x35); send_data(0x37); send_data(0x37);
    send_command(0xD8); send_data(0x80); send_data(0xE9);
    send_command(0xB2); send_data(0x05);
    send_command(0xB3); send_data(0xE5); send_data(0xF6); send_data(0x17); send_data(0x77);
                        send_data(0x77); send_data(0x77); send_data(0x77); send_data(0x77);
                        send_data(0x77); send_data(0x71);
    send_command(0xB4); send_data(0x05); send_data(0x46); send_data(0x77); send_data(0x77);
                        send_data(0x77); send_data(0x77); send_data(0x76); send_data(0x45);
    send_command(0x62); send_data(0x32); send_data(0x03); send_data(0x1F);
    send_command(0xB7); send_data(0x13);
    send_command(0xB0); send_data(0x64);
    send_command(0x11);
    vTaskDelay(pdMS_TO_TICKS(120));
    send_command(0xC9); send_data(0x00);
    send_command(0x36); send_data(0x48);
    send_command(0x3A); send_data(0x11);
    send_command(0xB9); send_data(0x20);
    send_command(0xB8); send_data(0x29);
    send_command(0x2A); send_data(0x12); send_data(0x2A);
    send_command(0x2B); send_data(0x00); send_data(0xC7);
    send_command(0x35); send_data(0x00);
    send_command(0xD0); send_data(0xFF);
    send_command(0x38);
    send_command(0x29);
    send_command(0xBB); send_data(0x4F);   /* enable and clear the RAM */
    /* High Power Mode again, then the voltages once more. */
    send_command(0x38);
    vTaskDelay(pdMS_TO_TICKS(300));
    send_command(0xC1); send_data(0x73); send_data(0x3E); send_data(0x3C); send_data(0x3C);
    send_command(0xC2); send_data(0x00); send_data(0x21); send_data(0x23); send_data(0x23);
    send_command(0xC4); send_data(0x32); send_data(0x5C); send_data(0x5A); send_data(0x5A);
    send_command(0xC5); send_data(0x32); send_data(0x35); send_data(0x37); send_data(0x37);
    send_command(0xC9); send_data(0x00);
    vTaskDelay(pdMS_TO_TICKS(20));
    send_command(0x29);
    send_command(0x21);                     /* inversion on: ink = clear bit */
#else
    /* Waveshare ESP32-S3-RLCD-4.2 panel. */
    send_command(0xD6); send_data(0x17); send_data(0x02);
    send_command(0xD1); send_data(0x01);
    send_command(0xC0); send_data(0x11); send_data(0x04);
    send_command(0xC1); send_data(0x69); send_data(0x69); send_data(0x69); send_data(0x69);
    send_command(0xC2); send_data(0x19); send_data(0x19); send_data(0x19); send_data(0x19);
    send_command(0xC4); send_data(0x4B); send_data(0x4B); send_data(0x4B); send_data(0x4B);
    send_command(0xC5); send_data(0x19); send_data(0x19); send_data(0x19); send_data(0x19);
    send_command(0xD8); send_data(0x80); send_data(0xE9);
    send_command(0xB2); send_data(0x02);
    send_command(0xB3); send_data(0xE5); send_data(0xF6); send_data(0x05); send_data(0x46);
                        send_data(0x77); send_data(0x77); send_data(0x77); send_data(0x77);
                        send_data(0x76); send_data(0x45);
    send_command(0xB4); send_data(0x05); send_data(0x46); send_data(0x77); send_data(0x77);
                        send_data(0x77); send_data(0x77); send_data(0x76); send_data(0x45);
    send_command(0x62); send_data(0x32); send_data(0x03); send_data(0x1F);
    send_command(0xB7); send_data(0x13);
    send_command(0xB0); send_data(0x64);
    send_command(0x11);
    vTaskDelay(pdMS_TO_TICKS(200));
    send_command(0xC9); send_data(0x00);
    send_command(0x36); send_data(0x48);
    send_command(0x3A); send_data(0x11);
    send_command(0xB9); send_data(0x20);
    send_command(0xB8); send_data(0x29);
    send_command(0x21);
    send_command(0x2A); send_data(0x12); send_data(0x2A);
    send_command(0x2B); send_data(0x00); send_data(0xC7);
    send_command(0x35); send_data(0x00);
    send_command(0xD0); send_data(0xFF);
    send_command(0x38);
    send_command(0x29);
#endif
}
#endif /* RLCD_T2 */

extern "C" void display_clear(uint8_t color)
{
    memset(s_disp_buf, color, s_disp_len);
#if defined(CONFIG_DRAFTLING_RLCD_PACKED_RENDER)
    s_dirty = true;
#endif
}

extern "C" void display_set_pixel(uint16_t x, uint16_t y, uint8_t color)
{
#if defined(RLCD_T1)
    if (s_t1) {
        int bx = (int)x + display_margin_left();
        int by = (int)y + display_margin_top();
        if (bx < 0 || by < 0 || bx >= s_width || by >= s_height) return;
        int bit = by * s_width + bx;
        uint8_t m = (uint8_t)(0x80 >> (bit & 7));
        if (color) s_disp_buf[bit >> 3] |= m;
        else       s_disp_buf[bit >> 3] &= ~m;
        return;
    }
#endif
#if defined(RLCD_T2)
#if defined(CONFIG_DRAFTLING_RLCD_PACKED_RENDER)
    /* LVGL hands us coordinates in the margin-shrunk logical canvas
     * (see app_config.h's DISPLAY_LOGICAL_WIDTH/HEIGHT); offset into
     * the full physical panel by the left/top margin so unused panel
     * area lands on the correct edges (same convention as
     * display_ws_epd397.cpp / display_xteink_epd.cpp). */
    int px = (int)x + display_margin_left();
    int py = (int)y + display_margin_top();
    if (px < 0 || py < 0 || px >= s_width || py >= s_height) return;
    int inv_y = s_height - 1 - py;
    int idx = (px / 2) * (s_height / 4) + inv_y / 4;
    uint8_t mask = (uint8_t)(1u << (7 - 2 * (inv_y & 3) - (px & 1)));
    uint8_t prev = s_disp_buf[idx];
    if (color)
        s_disp_buf[idx] |= mask;
    else
        s_disp_buf[idx] &= ~mask;
    s_dirty |= prev != s_disp_buf[idx];
#else
    /* LVGL hands us coordinates in the margin-shrunk logical canvas
     * (see app_config.h's DISPLAY_LOGICAL_WIDTH/HEIGHT); offset into
     * the full physical panel by the left/top margin so unused panel
     * area lands on the correct edges (same convention as
     * display_ws_epd397.cpp / display_xteink_epd.cpp). */
    int px = (int)x + display_margin_left();
    int py = (int)y + display_margin_top();
    int lut_idx = px * s_height + py;
    uint16_t idx  = s_pixel_index_lut[lut_idx];
    uint8_t  mask = s_pixel_bit_lut[lut_idx];
    if (color)
        s_disp_buf[idx] |= mask;
    else
        s_disp_buf[idx] &= ~mask;
#endif
#endif
}

#if defined(RLCD_T1)
/* Ink (a clear bit) at (x, y) of the full-resolution frame. */
static inline bool t1_ink(int x, int y)
{
    int bit = y * s_width + x;
    return !(s_disp_buf[bit >> 3] & (0x80 >> (bit & 7)));
}
#endif

extern "C" void display_flush(void)
{
#if defined(CONFIG_DRAFTLING_RLCD_PACKED_RENDER)
    if (!s_dirty || s_asleep) return;
#endif
#if defined(RLCD_T1)
    if (s_t1) {
        /* Panel row r: landscape columns 2r, 2r + 1. Byte c of it: panel
         * rows 2c (high nibble) and 2c + 1, i.e. landscape rows
         * height - 1 - 2c and height - 2 - 2c. */
        for (int r = 0; r < T1_ROWS; r++) {
            int x0 = 2 * r, x1 = x0 + 1;
            uint8_t *row = s_panel_buf + r * T1_ROW_BYTES;
            for (int c = 0; c < T1_ROW_BYTES; c++) {
                int y0 = s_height - 1 - 2 * c, y1 = y0 - 1;
                /* White = the pixel's bits set (inversion on, see
                 * display_set_pixel). */
                uint8_t g0 = 0, g1 = 0;   /* the two groups (rows y0, y1) */
                if (x1 < s_width && y1 >= 0) {
                    if (!t1_ink(x0, y0)) g0 |= T1_X0_MASK;
                    if (!t1_ink(x1, y0)) g0 |= T1_X1_MASK;
                    if (!t1_ink(x0, y1)) g1 |= T1_X0_MASK;
                    if (!t1_ink(x1, y1)) g1 |= T1_X1_MASK;
                }
                uint8_t b = (uint8_t)((g0 << 4) | g1);
                row[c] = s_invert ? (uint8_t)~b : b;
            }
        }
        send_command(0x2A); send_data(0x05); send_data(0x36);
        send_command(0x2B); send_data(0x00); send_data(0xC7);
        send_command(0x2C);
        send_buffer(s_panel_buf, T1_LEN);
        return;
    }
#endif
    send_command(0x2A); send_data(0x12); send_data(0x2A);
    send_command(0x2B); send_data(0x00); send_data(0xC7);
    send_command(0x2C);
    bool sent;
    if (s_invert) {
        for (int i = 0; i < s_disp_len; i++)
            s_invert_buf[i] = (uint8_t)~s_disp_buf[i];
        sent = send_buffer(s_invert_buf, s_disp_len);
    } else {
        sent = send_buffer(s_disp_buf, s_disp_len);
    }
#if defined(CONFIG_DRAFTLING_RLCD_PACKED_RENDER)
    if (sent) s_dirty = false;
#else
    (void)sent;
#endif
}

extern "C" void display_set_invert(bool on)
{
    if (s_invert == on) return;
    s_invert = on;
#if defined(CONFIG_DRAFTLING_RLCD_PACKED_RENDER)
    s_dirty = true;
#endif
    display_flush();
}

extern "C" void display_full_refresh(void)
{
    /* The RLCD has no ghosting and no separate partial mode, so a full
     * refresh is just a normal flush. */
#if defined(CONFIG_DRAFTLING_RLCD_PACKED_RENDER)
    s_dirty = true;
#endif
    display_flush();
}

extern "C" void display_request_full_refresh(void)
{
#if defined(CONFIG_DRAFTLING_RLCD_PACKED_RENDER)
    s_dirty = true;
#endif
}

extern "C" bool display_push_rgb565(int x, int y, int w, int h,
                                    const void *color_map)
{
#if defined(CONFIG_DRAFTLING_RLCD_PACKED_RENDER)
    if (!s_disp_buf || !color_map || w <= 0 || h <= 0) return false;
    s_dirty |= rlcd_blit_rgb565(s_disp_buf, s_width, s_height,
                                x + display_margin_left(),
                                y + display_margin_top(), w, h,
                                (const uint16_t *)color_map);
    return true;
#else
    (void)x; (void)y; (void)w; (void)h; (void)color_map;
    return false;
#endif
}

#ifdef CONFIG_DRAFTLING_RLCD_STARTUP_BENCH
static __attribute__((noinline)) void bench_legacy_pixel(
    uint8_t *dst, const uint16_t *indices, const uint8_t *masks,
    int x, int y, int height, uint16_t color)
{
    int i = x * height + y;
    if (color >= 0x7FFF) dst[indices[i]] |= masks[i];
    else dst[indices[i]] &= (uint8_t)~masks[i];
}

extern "C" void display_rlcd_run_benchmark(void)
{
    const char *tag = "RLCDPerf";
    const int pixels = s_width * s_height;
    uint16_t *src = (uint16_t *)heap_caps_malloc(pixels * 2, MALLOC_CAP_SPIRAM);
    uint16_t *indices = (uint16_t *)heap_caps_malloc(pixels * 2, MALLOC_CAP_SPIRAM);
    uint8_t *masks = (uint8_t *)heap_caps_malloc(pixels, MALLOC_CAP_SPIRAM);
    uint8_t *old = (uint8_t *)heap_caps_malloc(s_disp_len, MALLOC_CAP_SPIRAM);
    uint8_t *packed = (uint8_t *)heap_caps_malloc(s_disp_len, MALLOC_CAP_SPIRAM);
    bool equal = true;
    int64_t legacy_sum = 0, packed_sum = 0, spi_sum = 0;
    int64_t legacy_max = 0, packed_max = 0, spi_max = 0;
    const int repeats = 20, band_h = 24;
    const int band_y[2] = {s_height / 3, s_height - band_h};
    if (!src || !indices || !masks || !old || !packed || s_height < 72) {
        ESP_LOGE(tag, "Insufficient memory or unsupported dimensions");
        goto cleanup;
    }
    for (int y = 0; y < s_height; y++) {
        for (int x = 0; x < s_width; x++) {
            int inv_y = s_height - 1 - y, i = x * s_height + y;
            indices[i] = (x / 2) * (s_height / 4) + inv_y / 4;
            masks[i] = (uint8_t)(1u << (7 - 2 * (inv_y & 3) - (x & 1)));
            src[y * s_width + x] = (x + y) & 1 ? 0xFFFF : 0;
        }
    }
    memset(old, 0xFF, s_disp_len);
    memset(packed, 0xFF, s_disp_len);
    rlcd_blit_rgb565(packed, s_width, s_height, 0, 0, s_width, s_height, src);
    for (int n = -2; n < repeats; n++) {
        for (int b = 0; b < 2; b++)
            for (int y = band_y[b]; y < band_y[b] + band_h; y++)
                for (int x = 0; x < s_width; x++)
                    src[y * s_width + x] ^= 0xFFFF;
        int64_t start = esp_timer_get_time();
        for (int y = 0; y < s_height; y++)
            for (int x = 0; x < s_width; x++)
                bench_legacy_pixel(old, indices, masks, x, y, s_height,
                                   src[y * s_width + x]);
        int64_t legacy_us = esp_timer_get_time() - start;
        start = esp_timer_get_time();
        for (int b = 0; b < 2; b++)
            rlcd_blit_rgb565(packed, s_width, s_height, 0, band_y[b],
                             s_width, band_h, src + band_y[b] * s_width);
        int64_t packed_us = esp_timer_get_time() - start;
        equal &= memcmp(old, packed, s_disp_len) == 0;
        if (n >= 0) {
            legacy_sum += legacy_us;
            packed_sum += packed_us;
            if (legacy_us > legacy_max) legacy_max = legacy_us;
            if (packed_us > packed_max) packed_max = packed_us;
        }
        vTaskDelay(1);
    }
    /* A parameter transaction waits for queued color transfers to finish.
     * Reissuing the existing column address fences the DMA upload without
     * changing panel timing, voltage or framebuffer contents. */
    send_command(0x2A); send_data(0x12); send_data(0x2A);
    for (int n = 0; n < repeats; n++) {
        int64_t start = esp_timer_get_time();
        display_full_refresh();
        send_command(0x2A); send_data(0x12); send_data(0x2A);
        int64_t us = esp_timer_get_time() - start;
        spi_sum += us;
        if (us > spi_max) spi_max = us;
        vTaskDelay(1);
    }
    ESP_LOGI(tag, "cpu_config_mhz=%d samples=%d equivalent=%d full_pixels=%d dirty_pixels=%d",
             CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ, repeats, equal, pixels, s_width * band_h * 2);
    ESP_LOGI(tag, "legacy_conversion_us mean=%lld max=%lld", legacy_sum / repeats, legacy_max);
    ESP_LOGI(tag, "packed_conversion_us mean=%lld max=%lld", packed_sum / repeats, packed_max);
    ESP_LOGI(tag, "completed_upload_us mean=%lld max=%lld bytes=%d", spi_sum / repeats, spi_max, s_disp_len);
cleanup:
    heap_caps_free(src);
    heap_caps_free(indices);
    heap_caps_free(masks);
    heap_caps_free(old);
    heap_caps_free(packed);
}
#endif

extern "C" void display_set_partial_clip(int /*x*/, int /*y*/,
                                         int /*w*/, int /*h*/)
{
    /* RLCD always pushes the entire framebuffer; no partial-refresh
     * region to clip. No-op. */
}

extern "C" void display_set_backlight(int /*percent*/)
{
    /* The reflective LCD has no backlight. No-op. */
}

extern "C" void display_sleep(void)
{
    /* The reflective LCD has no backlight to switch off, and the
     * panel retains its image without power. The standby manager
     * uses deep sleep on this board anyway, so this is just a
     * defensive no-op. */
}

extern "C" void display_wake(void)
{
    /* No-op (see display_sleep). */
}

/* Drive a panel line to a fixed level and latch it for deep sleep. */
static void hold_pin(int pin, int level)
{
    if (pin < 0) return;
    gpio_config_t g = {};
    g.intr_type    = GPIO_INTR_DISABLE;
    g.mode         = GPIO_MODE_OUTPUT;
    g.pin_bit_mask = 1ULL << pin;
    gpio_config(&g);
    gpio_set_level((gpio_num_t)pin, level);
    gpio_hold_en((gpio_num_t)pin);
}

extern "C" void display_deep_sleep_prepare(void)
{
    /* The panel stays powered in deep sleep (it is on the always-on
     * 3.3 V rail), so left alone the ST7305 keeps scanning the panel
     * and its charge pump running for as long as the chip sleeps.
     * Switch the display off (blank) and put the controller into its
     * sleep mode; display_init() resets and wakes it after the next
     * boot. Then park the control lines at their idle levels (CS and
     * RST high, the rest low) and hold them, so no floating input
     * toggles the controller or draws current. The caller enables
     * gpio_deep_sleep_hold_en(); main.cpp releases the holds before
     * display_init() on the next boot. */
    if (!s_io_handle || s_asleep) return;
    send_command(0x28);   /* DISPOFF */
    send_command(0x10);   /* SLPIN */
    vTaskDelay(pdMS_TO_TICKS(120));
    s_asleep = true;
    hold_pin(s_cs_pin, 1);
    hold_pin(s_rst_pin, 1);
    hold_pin(s_dc_pin, 0);
    hold_pin(s_sck_pin, 0);
    hold_pin(s_mosi_pin, 0);
}

extern "C" void display_set_shared_i2c_bus(void * /*bus_handle*/)
{
    /* RLCD does not use I2C. No-op (declared in display.h for the
     * shared-bus path used by the EPDIY backend). */
}


const char *display_controller_name(void)
{
#if defined(RLCD_T1)
    if (s_t1) return "ST7305 (Rev.8 type 1)";
#endif
#if defined(CONFIG_DRAFTLING_RLCD_PANEL_YDP420)
    return "ST7306 (YDP420H001, Rev.8 type 2)";
#else
    return "ST7305";
#endif
}

#endif /* CONFIG_DRAFTLING_DISPLAY_RLCD */
