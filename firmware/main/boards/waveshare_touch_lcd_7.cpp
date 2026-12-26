/*
 * Waveshare ESP32-S3-Touch-LCD-7: board code (hooks of board.h).
 */
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <driver/gpio.h>
#include <driver/i2c_master.h>

#include "app_config.h"
#include "board.h"
#include "io_expander_ch422g.h"

static void ws_touch_lcd7_i2c_ready(i2c_master_bus_handle_t bus)
{
    /* Bring up the CH422G before display_init() -- the RGB backend
     * pulses the LCD reset line (EXIO3) and drives the backlight
     * (EXIO2) through it as part of its own init (see
     * components/display/display_rgb.cpp). Then pulse the GT911
     * touch-reset line (EXIO1) with INT held low as a push-pull
     * output so the controller latches its primary I2C address 0x5D
     * (same address-select technique used on the M5Stack Tab5,
     * without the TOUCH_EN power-cycle since this board's GT911 has
     * its own dedicated reset line). touchscreen_init()
     * reconfigures TOUCH_INT_PIN as an input before it starts polling. */
    ch422g_init((void *)bus);
#if defined(CONFIG_DRAFTLING_TOUCHSCREEN) && (TOUCH_INT_PIN >= 0)
    {
        gpio_config_t int_cfg = {};
        int_cfg.intr_type    = GPIO_INTR_DISABLE;
        int_cfg.mode         = GPIO_MODE_OUTPUT;
        int_cfg.pin_bit_mask = (1ULL << TOUCH_INT_PIN);
        int_cfg.pull_up_en   = GPIO_PULLUP_DISABLE;
        int_cfg.pull_down_en = GPIO_PULLDOWN_DISABLE;
        gpio_config(&int_cfg);
        gpio_set_level((gpio_num_t)TOUCH_INT_PIN, 0);
        vTaskDelay(pdMS_TO_TICKS(10));
        ch422g_set_pin(CH422G_TOUCH_RST_PIN, false);
        vTaskDelay(pdMS_TO_TICKS(100));
        ch422g_set_pin(CH422G_TOUCH_RST_PIN, true);
        vTaskDelay(pdMS_TO_TICKS(200));
        gpio_reset_pin((gpio_num_t)TOUCH_INT_PIN);
    }
#endif
}

/* The SD card's chip-select is CH422G EXIO4, not a direct GPIO
 * (SD_SPI_CS_PIN is -1). The card is the only device on its SPI bus, so
 * CS is asserted once here instead of letting sdspi_host toggle a GPIO
 * per transaction -- it cannot toggle a pin that lives behind an I2C
 * expander. */
static void ws_touch_lcd7_sd_select(void)
{
    ch422g_set_pin(CH422G_SD_CS_PIN, false);
}

extern const board_ops_t board_ops = {
    .i2c_ready = ws_touch_lcd7_i2c_ready,
    .before_sd = ws_touch_lcd7_sd_select,
};
