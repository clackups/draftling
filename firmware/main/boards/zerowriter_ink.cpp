/*
 * Zerowriter Ink: board code (hooks of board.h).
 */
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <esp_log.h>
#include <driver/i2c_master.h>

#include "app_config.h"
#include "board.h"
#include "display.h"
#include "lvgl_port.h"
#include "matrix_kbd.h"
#include "sd_card.h"

static const char *TAG = "Draftling";

/* Zerowriter Ink: PCAL6416A port 1 (port 0 is the e-paper control,
 * epd_board_inkplate5v2.c). Only the port-1 output (0x03) and direction
 * (0x07) registers are written here, so the two never share a register.
 * Outputs: IOEXP_BATT_EN_BIT (battery divider) and IOEXP_SD_PWR_BIT (SD
 * supply, active LOW); every other port-1 pin stays an input. */
static i2c_master_dev_handle_t s_zw_ioexp;

static void zw_ioexp_port1(bool on)
{
    if (!s_zw_ioexp) return;
    uint8_t out = on ? (uint8_t)(1u << IOEXP_BATT_EN_BIT)
                     : (uint8_t)(1u << IOEXP_SD_PWR_BIT);
    uint8_t dir = (uint8_t)~((1u << IOEXP_BATT_EN_BIT) | (1u << IOEXP_SD_PWR_BIT));
    uint8_t w_out[2] = { 0x03, out };
    uint8_t w_dir[2] = { 0x07, dir };
    esp_err_t err = i2c_master_transmit(s_zw_ioexp, w_out, 2, 100);
    if (err == ESP_OK) err = i2c_master_transmit(s_zw_ioexp, w_dir, 2, 100);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "IO expander port 1: %s", esp_err_to_name(err));
    }
}

static void zw_ioexp_init(i2c_master_bus_handle_t bus)
{
    if (!bus) return;
    i2c_device_config_t dc = {};
    dc.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    dc.device_address  = IOEXP_I2C_ADDR;
    dc.scl_speed_hz    = 400000;
    if (i2c_master_bus_add_device(bus, &dc, &s_zw_ioexp) != ESP_OK) {
        s_zw_ioexp = NULL;
        ESP_LOGW(TAG, "IO expander not added: no SD power, no battery reading");
        return;
    }
    /* SD supply on, battery divider connected; the card gets a moment
     * to power up before sd_card_init_spi(). */
    zw_ioexp_port1(true);
    vTaskDelay(pdMS_TO_TICKS(10));
}

static void pre_sleep_zerowriter_deinit(void)
{
    ESP_LOGI(TAG, "Pre-sleep: Zerowriter Ink teardown");

    pre_sleep_autosave();
    (void)sd_card_deinit();

    /* Panel power IC asleep, epdiy released (display_epdiy.cpp). */
    bool locked = draftling_lvgl_port_lock(5000);
    display_deep_sleep_prepare();
    if (locked) draftling_lvgl_port_unlock();

    /* The keyboard cannot wake the chip: WAKE (GPIO36) does. */
    (void)matrix_kbd_prepare_sleep();
    /* SD supply and battery divider off; the expander keeps its
     * outputs through deep sleep. */
    zw_ioexp_port1(false);
}

extern const board_ops_t board_ops = {
    .i2c_ready = zw_ioexp_init,
    .pre_sleep = pre_sleep_zerowriter_deinit,
};
