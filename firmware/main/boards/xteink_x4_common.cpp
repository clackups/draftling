/*
 * Xteink X4 Pro and X4 Classic: code common to the two boards.
 */
#include <driver/gpio.h>

#include "app_config.h"
#include "board.h"
#include "boards/xteink_x4_common.h"

void xteink_x4_rail_on(void)
{
    /* pre_sleep_xteink_x4_*_deinit() calls gpio_deep_sleep_hold_en()
     * before deep sleep, which on the ESP32-S3 keeps the digital GPIO
     * output levels latched into the next startup -- and stays latched
     * until gpio_deep_sleep_hold_dis() is called. Release it here, on
     * every boot, so the display / touch / SD bring-up can drive
     * the peripheral-rail and power-enable pads freely (in particular
     * the X4 Pro's GT911 power-cycle). A no-op if nothing
     * was held. */
    gpio_deep_sleep_hold_dis();

    /* Master peripheral-rail latch (GPIO1). Must be driven HIGH before
     * any SPI/display/SD bring-up -- without it, the e-paper panel rail
     * and the SD slot both stay unpowered. No I2C expander involved
     * (unlike the components/power TCA9554 latch on the Touch-LCD-3.49). */
    {
        gpio_config_t g = {};
        g.intr_type    = GPIO_INTR_DISABLE;
        g.mode         = GPIO_MODE_OUTPUT;
        g.pin_bit_mask = (1ULL << XTEINK_POWER_LATCH_PIN);
        gpio_config(&g);
        gpio_set_level((gpio_num_t)XTEINK_POWER_LATCH_PIN, 1);
    }
}
