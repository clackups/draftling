#include "io_expander_ws_ioext.h"

#if defined(CONFIG_DRAFTLING_HAS_WS_IOEXT)

#include <driver/i2c_master.h>
#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

static const char *TAG = "WS_IOEXT";

#define WS_IOEXT_I2C_ADDR   0x24

#define REG_MODE            0x02
#define REG_OUTPUT          0x03
#define REG_PWM             0x05
#define REG_ADC             0x06

static i2c_master_dev_handle_t s_dev = NULL;
/* The chip has no read-modify-write of single pins: the output byte
 * is kept here and sent whole. The mutex serialises callers (the
 * display backend, the battery poll, main.cpp). */
static uint8_t s_out = 0xFF;
static SemaphoreHandle_t s_lock = NULL;

static esp_err_t write_reg(uint8_t reg, uint8_t val)
{
    uint8_t wr[2] = { reg, val };
    return i2c_master_transmit(s_dev, wr, sizeof(wr), 100);
}

extern "C" esp_err_t ws_ioext_init(void *i2c_bus, uint8_t init_levels)
{
    if (s_dev) return ESP_OK;
    if (!i2c_bus) return ESP_ERR_INVALID_ARG;
    i2c_master_bus_handle_t bus = (i2c_master_bus_handle_t)i2c_bus;

    esp_err_t err = ESP_FAIL;
    for (int i = 0; i < 5 && err != ESP_OK; i++) {
        err = i2c_master_probe(bus, WS_IOEXT_I2C_ADDR, 20);
        if (err != ESP_OK) vTaskDelay(pdMS_TO_TICKS(20));
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "not responding at 0x%02X", WS_IOEXT_I2C_ADDR);
        return err;
    }

    i2c_device_config_t dev_cfg = {};
    dev_cfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    dev_cfg.device_address  = WS_IOEXT_I2C_ADDR;
    dev_cfg.scl_speed_hz    = 400000;
    err = i2c_master_bus_add_device(bus, &dev_cfg, &s_dev);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "bus_add_device failed: %s", esp_err_to_name(err));
        s_dev = NULL;
        return err;
    }
    s_lock = xSemaphoreCreateMutex();

    /* Levels first, then the direction, so no pin glitches through a
     * level other than the one asked for. */
    s_out = init_levels;
    err = write_reg(REG_OUTPUT, s_out);
    if (err == ESP_OK) err = write_reg(REG_MODE, 0xFF);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "setup failed: %s", esp_err_to_name(err));
        return err;
    }
    ESP_LOGI(TAG, "ready at 0x%02X, outputs 0x%02X", WS_IOEXT_I2C_ADDR, s_out);
    return ESP_OK;
}

extern "C" esp_err_t ws_ioext_set_pin(int pin, bool level)
{
    if (!s_dev) return ESP_ERR_INVALID_STATE;
    if (pin < 0 || pin > 7) return ESP_ERR_INVALID_ARG;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    uint8_t next = level ? (uint8_t)(s_out | (1u << pin))
                         : (uint8_t)(s_out & ~(1u << pin));
    esp_err_t err = write_reg(REG_OUTPUT, next);
    if (err == ESP_OK) {
        s_out = next;
    } else {
        ESP_LOGW(TAG, "EXIO%d write failed: %s", pin, esp_err_to_name(err));
    }
    xSemaphoreGive(s_lock);
    return err;
}

extern "C" esp_err_t ws_ioext_set_pwm(uint8_t value)
{
    if (!s_dev) return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    esp_err_t err = write_reg(REG_PWM, value);
    xSemaphoreGive(s_lock);
    if (err != ESP_OK) ESP_LOGW(TAG, "PWM write failed: %s", esp_err_to_name(err));
    return err;
}

extern "C" esp_err_t ws_ioext_read_adc(uint16_t *raw)
{
    if (!s_dev) return ESP_ERR_INVALID_STATE;
    if (!raw) return ESP_ERR_INVALID_ARG;
    uint8_t reg = REG_ADC;
    uint8_t rd[2] = { 0, 0 };
    xSemaphoreTake(s_lock, portMAX_DELAY);
    esp_err_t err = i2c_master_transmit_receive(s_dev, &reg, 1, rd, 2, 100);
    xSemaphoreGive(s_lock);
    if (err == ESP_OK) *raw = (uint16_t)(rd[0] | (rd[1] << 8));
    return err;
}

#else /* !CONFIG_DRAFTLING_HAS_WS_IOEXT */

extern "C" esp_err_t ws_ioext_init(void *i2c_bus, uint8_t init_levels)
{
    (void)i2c_bus;
    (void)init_levels;
    return ESP_OK;
}

extern "C" esp_err_t ws_ioext_set_pin(int pin, bool level)
{
    (void)pin;
    (void)level;
    return ESP_OK;
}

extern "C" esp_err_t ws_ioext_set_pwm(uint8_t value)
{
    (void)value;
    return ESP_OK;
}

extern "C" esp_err_t ws_ioext_read_adc(uint16_t *raw)
{
    (void)raw;
    return ESP_ERR_NOT_SUPPORTED;
}

#endif /* CONFIG_DRAFTLING_HAS_WS_IOEXT */
