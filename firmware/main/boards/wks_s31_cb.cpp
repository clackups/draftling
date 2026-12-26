/*
 * WKS ESP32-S31 CB: board code (hooks of board.h).
 */
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <esp_log.h>
#include <driver/gpio.h>
#include <driver/i2c_master.h>

#include "app_config.h"
#include "board.h"
#include "display.h"
#include "display_type.h"
#include "touchscreen.h"

static const char *TAG = "Draftling";

/* The entry of WKS_DISPLAYS[] (main/boards/wks_s31_cb.h) for the
 * display type in use (Ctrl+Alt+D steps through them). */
static const wks_s31_display_t *wks_s31_display(void)
{
    int t = display_type_get();
    if (t < 1 || t > (int)(sizeof(WKS_DISPLAYS) / sizeof(WKS_DISPLAYS[0]))) t = 1;
    return &WKS_DISPLAYS[t - 1];
}

/* Outputs that stay at a fixed level all the time: the speaker
 * amplifiers off, the camera powered down and in reset, and the I2S
 * lines into the unused ES8389 low so its inputs do not float. Every
 * rail on this board is always on, so these chips can only be put to
 * sleep, not switched off. */
static const struct { int pin; int level; } WKS_PARKED[] = {
    { BOARD_PA_CTRL_PIN,  0 },
    { CAM_PWDN_PIN,       1 },
    { LCD_RST_PIN,        0 },
    { I2S_MCLK_PIN,       0 },
    { I2S_SCLK_PIN,       0 },
    { I2S_LRCK_PIN,       0 },
    { I2S_DSDIN_PIN,      0 },
};

static void wks_s31_park_pins(void)
{
    for (size_t i = 0; i < sizeof(WKS_PARKED) / sizeof(WKS_PARKED[0]); i++) {
        gpio_num_t p = (gpio_num_t)WKS_PARKED[i].pin;
        gpio_hold_dis(p);
        gpio_config_t g = {};
        g.mode         = GPIO_MODE_OUTPUT;
        g.pin_bit_mask = 1ULL << WKS_PARKED[i].pin;
        gpio_config(&g);
        gpio_set_level(p, WKS_PARKED[i].level);
    }
    /* The codec's data output: pulled down while it is high-Z. */
    gpio_config_t g = {};
    g.mode         = GPIO_MODE_INPUT;
    g.pin_bit_mask = 1ULL << I2S_ASDOUT_PIN;
    g.pull_down_en = GPIO_PULLDOWN_ENABLE;
    gpio_config(&g);
}

/* The I2C bus on GPIO0 / GPIO1: touch controller, ES8389, camera. */
static i2c_master_bus_handle_t s_wks_i2c_bus = NULL;

static esp_err_t es8389_update_bits(i2c_master_dev_handle_t dev, uint8_t reg,
                                    uint8_t mask, uint8_t val)
{
    uint8_t v = 0;
    esp_err_t err = i2c_master_transmit_receive(dev, &reg, 1, &v, 1, 50);
    if (err != ESP_OK) return err;
    v = (uint8_t)((v & ~mask) | (val & mask));
    const uint8_t w[2] = { reg, v };
    return i2c_master_transmit(dev, w, 2, 50);
}

/* ES8389 power-down: the suspend sequence of Espressif's esp_codec_dev
 * es8389 driver (es8389_suspend()). The codec's supply (an RT9013 LDO)
 * is always on and keeps the setting through deep sleep. Run in its
 * own task: the sequence waits about 0.6 s. */
static void wks_s31_codec_off_task(void *arg)
{
    (void)arg;
    i2c_device_config_t dc = {};
    dc.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    dc.device_address  = ES8389_I2C_ADDR;
    dc.scl_speed_hz    = 100000;
    i2c_master_dev_handle_t dev = NULL;
    esp_err_t err = i2c_master_bus_add_device(s_wks_i2c_bus, &dc, &dev);
    if (err == ESP_OK) {
        uint8_t reg = 0xFD, id[2] = { 0, 0 };
        err = i2c_master_transmit_receive(dev, &reg, 1, &id[0], 1, 50);
        if (err == ESP_OK) {
            reg = 0xFE;
            err = i2c_master_transmit_receive(dev, &reg, 1, &id[1], 1, 50);
        }
        if (err == ESP_OK) {
            ESP_LOGI(TAG, "ES8389 id %02X %02X", id[0], id[1]);
#define W(r, v) do { const uint8_t b_[2] = { (r), (v) }; \
                     if (err == ESP_OK) err = i2c_master_transmit(dev, b_, 2, 50); } while (0)
            err = es8389_update_bits(dev, 0x40, 0x03, 0x03);
            W(0x10, 0xD4);
            vTaskDelay(pdMS_TO_TICKS(70));
            W(0x61, 0x59);
            W(0x64, 0x00);
            W(0x63, 0x00);
            W(0x00, 0x7E);
            if (err == ESP_OK) err = es8389_update_bits(dev, 0x40, 0x03, 0x00);
            W(0x01, 0x28);
            if (err == ESP_OK) err = es8389_update_bits(dev, 0x69, 0x20, 0x00);
            W(0x60, 0x00);
            W(0x00, 0x00);
            W(0x10, 0xCC);
            vTaskDelay(pdMS_TO_TICKS(500));
            W(0x10, 0x00);
            W(0x61, 0x08);
            W(0xF3, 0xC1);
            W(0xF2, 0x00);
#undef W
        }
        i2c_master_bus_rm_device(dev);
    }
    ESP_LOGI(TAG, "ES8389 power-down: %s", esp_err_to_name(err));
    vTaskDelete(NULL);
}

static void wks_s31_quiet_peripherals(void)
{
    wks_s31_park_pins();

    i2c_master_bus_config_t bc = {};
    bc.i2c_port          = -1;
    bc.sda_io_num        = (gpio_num_t)I2C_SDA_PIN;
    bc.scl_io_num        = (gpio_num_t)I2C_SCL_PIN;
    bc.clk_source        = I2C_CLK_SRC_DEFAULT;
    bc.glitch_ignore_cnt = 7;
    bc.flags.enable_internal_pullup = true;
    esp_err_t err = i2c_new_master_bus(&bc, &s_wks_i2c_bus);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "I2C bus init failed: %s; codec left powered up",
                 esp_err_to_name(err));
        s_wks_i2c_bus = NULL;
        return;
    }
    xTaskCreate(wks_s31_codec_off_task, "codec_off", 3072, NULL, 2, NULL);
}

/* Bring up the RGB display of the type in use: panel size (read by
 * DISPLAY_WIDTH / DISPLAY_HEIGHT from here on), pins and timings. */
static void wks_s31_display_init(void)
{
    const wks_s31_display_t *d = wks_s31_display();
    display_panel_set_size(d->width, d->height);

    static const int data[16] = LCD_RGB_DATA_PINS;
    display_rgb_config_t rc = {};
    rc.name  = d->name;
    for (int i = 0; i < 16; i++) rc.data[i] = data[i];
    rc.hsync = LCD_RGB_HSYNC_PIN;
    rc.vsync = LCD_RGB_VSYNC_PIN;
    rc.de    = LCD_RGB_DE_PIN;
    rc.pclk  = LCD_RGB_PCLK_PIN;
    rc.disp  = -1;
    rc.bl    = LCD_BL_PIN;
    rc.pclk_hz     = d->pclk_hz;
    rc.hsync_pulse = d->hsync_pulse;
    rc.hsync_back  = d->hsync_back;
    rc.hsync_front = d->hsync_front;
    rc.vsync_pulse = d->vsync_pulse;
    rc.vsync_back  = d->vsync_back;
    rc.vsync_front = d->vsync_front;
    rc.pclk_active_neg = 1;
    rc.pclk_idle_high  = 0;
    display_rgb_config(&rc);
    ESP_LOGI(TAG, "Display type %d: %s", display_type_get(), d->name);
}

/* Unused chips quieted (they cannot be switched off), then the size,
 * pins and timings of the display type in use. */
static void wks_s31_before_display(void)
{
    wks_s31_quiet_peripherals();
    wks_s31_display_init();
}

#if defined(CONFIG_DRAFTLING_TOUCHSCREEN)
static void wks_s31_touch_config(touchscreen_config_t *tcfg)
{
    /* The touch controller of the display type in use, reporting
     * in the panel's own frame. */
    const wks_s31_display_t *d = wks_s31_display();
    tcfg->i2c_bus       = (void *)s_wks_i2c_bus;
    tcfg->controller    = d->touch_ctrl;
    tcfg->i2c_addr      = d->touch_addr;
    tcfg->native_width  = d->width;
    tcfg->native_height = d->height;
    if (d->touch_ctrl == TOUCHSCREEN_CTRL_GT911) {
        /* Goodix reset (GT911 / GT1151, as Linux's goodix
         * driver does it): INT driven HIGH across the RST rising
         * edge selects address 0x14, then INT driven LOW for
         * 50 ms ("INT sync") before it becomes an input. With
         * INT only pulled up and no sync the 5" display's GT911
         * gave no touches; the reTerminal Sticky's GT911 needed
         * the same sequence. */
        gpio_config_t g = {};
        g.mode         = GPIO_MODE_OUTPUT;
        g.pin_bit_mask = (1ULL << TOUCH_RST_PIN) | (1ULL << TOUCH_INT_PIN);
        gpio_hold_dis((gpio_num_t)TOUCH_RST_PIN);
        gpio_hold_dis((gpio_num_t)TOUCH_INT_PIN);
        gpio_config(&g);
        gpio_set_level((gpio_num_t)TOUCH_INT_PIN, 1);
        gpio_set_level((gpio_num_t)TOUCH_RST_PIN, 0);
        vTaskDelay(pdMS_TO_TICKS(10));
        gpio_set_level((gpio_num_t)TOUCH_RST_PIN, 1);
        vTaskDelay(pdMS_TO_TICKS(6));
        gpio_set_level((gpio_num_t)TOUCH_INT_PIN, 0);
        vTaskDelay(pdMS_TO_TICKS(55));
        gpio_set_direction((gpio_num_t)TOUCH_INT_PIN, GPIO_MODE_INPUT);
        gpio_set_pull_mode((gpio_num_t)TOUCH_INT_PIN, GPIO_FLOATING);
        vTaskDelay(pdMS_TO_TICKS(50));
        tcfg->rst = -1;     /* reset done; do not pulse RST again */
    }
}
#endif

extern const board_ops_t board_ops = {
    .before_display = wks_s31_before_display,
#if defined(CONFIG_DRAFTLING_TOUCHSCREEN)
    .touch_config = wks_s31_touch_config,
#endif
};
