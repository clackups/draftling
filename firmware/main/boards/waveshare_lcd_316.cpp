/*
 * Waveshare ESP32-S3-LCD-3.16: board code (hooks of board.h).
 */
#include <esp_log.h>
#include <driver/gpio.h>
#include <driver/i2c_master.h>

#include "app_config.h"
#include "board.h"

static const char *TAG = "Draftling";

/* Waveshare ESP32-S3-LCD-3.16: put the unused I2C chips in their
 * lowest-power state. Both stay powered from the 3V3 rail (the RTC
 * also from its coin cell) for as long as the board is on, including
 * deep sleep, so this runs once per boot:
 *
 *   * QMI8658 IMU: comes up in "Power-On Default" with its 2 MHz
 *     oscillator running (~50 uA). Setting CTRL1 (0x02) bit 0,
 *     sensorDisable, enters Power-Down (~20 uA); accelerometer and
 *     gyroscope are already off (CTRL7 = 0 at power-on). Bits 7:1 are
 *     written with their power-on defaults (big-endian reads, 0x20).
 *
 *   * PCF85063AT RTC: its CLKOUT pin drives a 32.768 kHz square wave
 *     from power-on, but is unconnected on this board. COF[2:0] = 111
 *     in Control_2 (0x01) turns it off. The other Control_2 bits
 *     (alarm / timer flags and enables) are written back unchanged;
 *     time and date are not touched.
 *
 * The bus is created only for these writes and deleted again. A chip
 * that does not answer is skipped. */
static void ws_lcd316_quiet_i2c_peripherals(void)
{
    i2c_master_bus_handle_t bus = NULL;
    i2c_master_bus_config_t bus_cfg = {};
    bus_cfg.i2c_port          = -1;
    bus_cfg.sda_io_num        = (gpio_num_t)IMU_RTC_I2C_SDA_PIN;
    bus_cfg.scl_io_num        = (gpio_num_t)IMU_RTC_I2C_SCL_PIN;
    bus_cfg.clk_source        = I2C_CLK_SRC_DEFAULT;
    bus_cfg.glitch_ignore_cnt = 7;
    bus_cfg.flags.enable_internal_pullup = true;
    if (i2c_new_master_bus(&bus_cfg, &bus) != ESP_OK) {
        ESP_LOGW(TAG, "IMU/RTC I2C bus init failed; left as powered up");
        return;
    }

    i2c_device_config_t dev_cfg = {};
    dev_cfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    dev_cfg.scl_speed_hz    = 100000;
    i2c_master_dev_handle_t dev = NULL;

    dev_cfg.device_address = QMI8658_I2C_ADDR;
    if (i2c_master_bus_add_device(bus, &dev_cfg, &dev) == ESP_OK) {
        const uint8_t ctrl1[2] = { 0x02, 0x21 };
        esp_err_t err = i2c_master_transmit(dev, ctrl1, sizeof(ctrl1), 50);
        ESP_LOGI(TAG, "QMI8658 power-down: %s", esp_err_to_name(err));
        i2c_master_bus_rm_device(dev);
    }

    dev_cfg.device_address = PCF85063_I2C_ADDR;
    if (i2c_master_bus_add_device(bus, &dev_cfg, &dev) == ESP_OK) {
        uint8_t reg = 0x01, ctrl2 = 0;
        esp_err_t err = i2c_master_transmit_receive(dev, &reg, 1, &ctrl2, 1, 50);
        if (err == ESP_OK && (ctrl2 & 0x07) != 0x07) {
            const uint8_t w[2] = { 0x01, (uint8_t)(ctrl2 | 0x07) };
            err = i2c_master_transmit(dev, w, sizeof(w), 50);
        }
        ESP_LOGI(TAG, "PCF85063 CLKOUT off: %s", esp_err_to_name(err));
        i2c_master_bus_rm_device(dev);
    }

    i2c_del_master_bus(bus);
}

extern const board_ops_t board_ops = {
    .after_display = ws_lcd316_quiet_i2c_peripherals,
};
