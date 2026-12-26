/*
 * Waveshare ESP32-S3-Touch-LCD-7B: board code (hooks of board.h).
 */
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <esp_log.h>
#include <driver/gpio.h>
#include <driver/i2c_master.h>

#include "app_config.h"
#include "board.h"
#include "battery.h"
#include "display.h"
#include "io_expander_ws_ioext.h"
#include "lvgl_port.h"
#include "sd_card.h"
#include "touchscreen.h"

static const char *TAG = "Draftling";

static void ws7b_i2c_ready(i2c_master_bus_handle_t bus)
{
    /* Waveshare ESP32-S3-Touch-LCD-7B: the IO EXTENSION chip carries
     * the panel supply, the LCD and touch resets, the backlight and
     * the SD card's CS / D3, so it comes up before display_init().
     * Then the GT911 is reset with INT held LOW so it answers at 0x5D
     * (Waveshare's touch_gt911_init() sequence); touchscreen_init()
     * takes INT back as an input. */
    if (ws_ioext_init((void *)bus, IOEXT_BOOT_LEVELS) == ESP_OK) {
#if defined(CONFIG_DRAFTLING_TOUCHSCREEN) && (TOUCH_INT_PIN >= 0)
        gpio_config_t int_cfg = {};
        int_cfg.intr_type    = GPIO_INTR_DISABLE;
        int_cfg.mode         = GPIO_MODE_OUTPUT;
        int_cfg.pin_bit_mask = (1ULL << TOUCH_INT_PIN);
        gpio_config(&int_cfg);
        gpio_set_level((gpio_num_t)TOUCH_INT_PIN, 0);
        ws_ioext_set_pin(IOEXT_TOUCH_RST_PIN, false);
        vTaskDelay(pdMS_TO_TICKS(100));
        ws_ioext_set_pin(IOEXT_TOUCH_RST_PIN, true);
        vTaskDelay(pdMS_TO_TICKS(200));
        gpio_reset_pin((gpio_num_t)TOUCH_INT_PIN);
#endif
    } else {
        ESP_LOGE(TAG, "IO EXTENSION init failed -- no backlight, touch "
                      "or battery reading");
    }
}

/* Backlight through the IO EXTENSION: EXIO2 switches it, the PWM
 * register dims it (0 = full brightness). Called by display_rgb.cpp
 * through display_rgb_config_t::bl_set. */
static void ws7b_set_backlight(int percent)
{
    if (percent <= 0) {
        ws_ioext_set_pin(IOEXT_BL_EN_PIN, false);
        return;
    }
    int dim = 100 - percent;
    if (dim > IOEXT_PWM_MAX_DIM_PCT) dim = IOEXT_PWM_MAX_DIM_PCT;
    ws_ioext_set_pwm((uint8_t)(dim * 255 / 100));
    ws_ioext_set_pin(IOEXT_BL_EN_PIN, true);
}

static void ws7b_display_init(void)
{
    static const int data[16] = LCD_RGB_DATA_PINS;
    display_rgb_config_t rc = {};
    rc.name  = "RGB parallel TFT, 1024x600";
    for (int i = 0; i < 16; i++) rc.data[i] = data[i];
    rc.hsync = LCD_RGB_HSYNC_PIN;
    rc.vsync = LCD_RGB_VSYNC_PIN;
    rc.de    = LCD_RGB_DE_PIN;
    rc.pclk  = LCD_RGB_PCLK_PIN;
    rc.disp  = -1;
    rc.bl    = -1;
    rc.bl_set = ws7b_set_backlight;
    rc.pclk_hz     = LCD_RGB_PCLK_HZ;
    rc.hsync_pulse = LCD_RGB_HSYNC_PULSE;
    rc.hsync_back  = LCD_RGB_HSYNC_BACK;
    rc.hsync_front = LCD_RGB_HSYNC_FRONT;
    rc.vsync_pulse = LCD_RGB_VSYNC_PULSE;
    rc.vsync_back  = LCD_RGB_VSYNC_BACK;
    rc.vsync_front = LCD_RGB_VSYNC_FRONT;
    rc.pclk_active_neg = 1;
    rc.pclk_idle_high  = 0;
    display_rgb_config(&rc);
}

/* Cell voltage from the expander's ADC (1:3 divider), in mV; 0 when
 * it cannot be read. */
static int ws7b_battery_mv(void)
{
    uint16_t raw = 0;
    if (ws_ioext_read_adc(&raw) != ESP_OK || raw > 1023) return 0;
    return IOEXT_BATT_MV(raw);
}

static void pre_sleep_ws7b_deinit(void)
{
    ESP_LOGI(TAG, "Pre-sleep: Waveshare Touch-LCD-7B peripheral teardown");

    pre_sleep_autosave();
    /* GT911 to sleep; the reset at the next boot wakes it. */
    touchscreen_sleep();
    (void)sd_card_deinit();

    /* Backlight off, the RGB panel stopped and its lines held LOW,
     * then the panel supply off. The expander keeps its outputs
     * through deep sleep; ws_ioext_init() sets them again at boot. */
    bool locked = draftling_lvgl_port_lock(5000);
    display_deep_sleep_prepare();
    if (locked) draftling_lvgl_port_unlock();
    ws_ioext_set_pin(IOEXT_LCD_VDD_PIN, false);
}

static int ws7b_battery_init(void)
{
    return battery_init_external(ws7b_battery_mv);
}

extern const board_ops_t board_ops = {
    .i2c_ready = ws7b_i2c_ready,
    .before_display = ws7b_display_init,
    .battery_init = ws7b_battery_init,
    .pre_sleep = pre_sleep_ws7b_deinit,
};
