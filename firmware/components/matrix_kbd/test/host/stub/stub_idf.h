/* Host stand-ins for the ESP-IDF calls matrix_kbd.cpp makes. The GPIO
 * levels come from test_rev8.cpp's simulated key matrix. */
#pragma once
#include <stdint.h>
#include <stdio.h>

typedef int esp_err_t;
#define ESP_OK 0
typedef int gpio_num_t;
#define GPIO_NUM_19 19
#define GPIO_NUM_20 20
typedef enum { GPIO_MODE_INPUT, GPIO_MODE_OUTPUT, GPIO_MODE_OUTPUT_OD } gpio_mode_t;
typedef enum { GPIO_PULLUP_DISABLE, GPIO_PULLUP_ENABLE } gpio_pullup_t;
typedef enum { GPIO_PULLDOWN_DISABLE, GPIO_PULLDOWN_ENABLE } gpio_pulldown_t;
typedef enum { GPIO_INTR_DISABLE } gpio_int_type_t;
typedef struct {
    uint64_t pin_bit_mask;
    gpio_mode_t mode;
    gpio_pullup_t pull_up_en;
    gpio_pulldown_t pull_down_en;
    gpio_int_type_t intr_type;
} gpio_config_t;

esp_err_t gpio_set_level(gpio_num_t pin, uint32_t level);
int gpio_get_level(gpio_num_t pin);
static inline esp_err_t gpio_config(const gpio_config_t *c) { (void)c; return ESP_OK; }
static inline esp_err_t gpio_hold_en(gpio_num_t p) { (void)p; return ESP_OK; }
static inline esp_err_t gpio_hold_dis(gpio_num_t p) { (void)p; return ESP_OK; }
static inline void gpio_deep_sleep_hold_en(void) {}
static inline void gpio_deep_sleep_hold_dis(void) {}
static inline bool rtc_gpio_is_valid_gpio(gpio_num_t p) { (void)p; return true; }
static inline esp_err_t rtc_gpio_deinit(gpio_num_t p) { (void)p; return ESP_OK; }
static inline esp_err_t rtc_gpio_pullup_en(gpio_num_t p) { (void)p; return ESP_OK; }
static inline esp_err_t rtc_gpio_pulldown_dis(gpio_num_t p) { (void)p; return ESP_OK; }
typedef enum { ESP_PD_DOMAIN_RTC_PERIPH } esp_sleep_pd_domain_t;
typedef enum { ESP_PD_OPTION_ON } esp_sleep_pd_option_t;
static inline esp_err_t esp_sleep_pd_config(esp_sleep_pd_domain_t d, esp_sleep_pd_option_t o)
{ (void)d; (void)o; return ESP_OK; }
static inline void esp_rom_delay_us(uint32_t us) { (void)us; }

#define ESP_LOGE(tag, ...) do { (void)(tag); } while (0)
#define ESP_LOGW(tag, ...) do { (void)(tag); } while (0)
#define ESP_LOGI(tag, ...) do { (void)(tag); } while (0)

typedef void *TaskHandle_t;
typedef int BaseType_t;
#define pdPASS 1
#define pdTRUE 1
#define pdMS_TO_TICKS(ms) (ms)
void vTaskDelay(uint32_t ticks);   /* one scan period: test_rev8.cpp */
static inline void vTaskDelete(TaskHandle_t t) { (void)t; }
static inline BaseType_t xTaskCreate(void (*fn)(void *), const char *n, uint32_t s,
                                     void *a, int p, TaskHandle_t *h)
{ (void)fn; (void)n; (void)s; (void)a; (void)p; if (h) *h = (TaskHandle_t)1; return pdPASS; }
