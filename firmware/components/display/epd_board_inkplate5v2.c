/*
 * epdiy board definition for the Soldered Inkplate 5 Gen2 made for
 * Zerowriter (the Zerowriter Ink+): ESP32-WROVER, 5.2" 1280x720
 * ED052TC4 e-paper on epdiy's I2S output path.
 *
 * Pins from the board's KiCad PCB (github.com/zerowriter/zerowriter_ink,
 * design/src/Zerowriter Inkplate 5 Gen2/v1.2.0):
 *
 *   D0..D7  GPIO 4, 5, 18, 19, 23, 25, 26, 27
 *   CL      GPIO0 (through a SN74LVC1G34 buffer) -- epdiy's CKH, the
 *           I2S WS clock
 *   LE      GPIO2
 *   CKV     GPIO32 (RMT pulses)
 *   SPH     GPIO33 -- epdiy's STH, the start pulse
 *
 *   PCAL6416A (I2C 0x20, register-compatible with the PCA9555 for
 *   input / output / direction), port 0:
 *     P0_0 OE, P0_1 GMODE, P0_2 SPV, P0_3 TPS WAKEUP, P0_4 TPS PWRUP,
 *     P0_5 TPS VCOM_CTRL, P0_6 TPS nINT (input), P0_7 TPS PWR_GOOD
 *     (input).
 *   Port 1 (battery divider, SD power, power LED) belongs to main.cpp;
 *   this file never writes its registers.
 *
 *   TPS65186 e-paper power IC at I2C 0x48 (epdiy's TPS65185 helpers
 *   take a device handle, the register map is the same). Its VCOM is
 *   programmed per panel by the manufacturer into the chip's EEPROM, so
 *   this file never writes VCOM.
 *
 * The control sequence follows epdiy's epd_board_v6 (also PCA9555 +
 * TPS6518x + I2S) and the power-up sequence registers the Inkplate
 * Arduino library writes for this board (UPSEQ0 / DWNSEQ0 0x1B, no
 * delays). The I2C bus is the one main.cpp creates (EpdInitConfig);
 * the board's other I2C devices share it.
 */

#include "sdkconfig.h"
#if defined(CONFIG_DRAFTLING_EPDIY_BOARD_INKPLATE5V2)

#include <stdbool.h>
#include <stdint.h>

#include "epd_board.h"
#include "epdiy.h"
#include "board/pca9555.h"
#include "board/tps65185.h"
#include "output_i2s/i2s_data_bus.h"
#include "output_i2s/render_i2s.h"
#include "output_i2s/rmt_pulse.h"

#include <driver/gpio.h>
#include <driver/i2c_master.h>
#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <soc/gpio_struct.h>

static const char *TAG = "epd_inkplate5";

#define INK_D0   GPIO_NUM_4
#define INK_D1   GPIO_NUM_5
#define INK_D2   GPIO_NUM_18
#define INK_D3   GPIO_NUM_19
#define INK_D4   GPIO_NUM_23
#define INK_D5   GPIO_NUM_25
#define INK_D6   GPIO_NUM_26
#define INK_D7   GPIO_NUM_27
#define INK_CL   GPIO_NUM_0
#define INK_LE   GPIO_NUM_2
#define INK_CKV  GPIO_NUM_32
#define INK_SPH  GPIO_NUM_33

#define INK_I2C_SDA  GPIO_NUM_21
#define INK_I2C_SCL  GPIO_NUM_22
#define INK_PCAL_ADDR 0x20
#define INK_TPS_ADDR  0x48
#define INK_I2C_HZ    400000

/* Port 0 bits. */
#define P0_OE        0x01
#define P0_GMODE     0x02
#define P0_SPV       0x04
#define P0_WAKEUP    0x08
#define P0_PWRUP     0x10
#define P0_VCOM_CTRL 0x20
#define P0_INT       0x40
#define P0_PWR_GOOD  0x80

static i2s_bus_config s_i2s = {
    .data_0 = INK_D0,
    .data_1 = INK_D1,
    .data_2 = INK_D2,
    .data_3 = INK_D3,
    .data_4 = INK_D4,
    .data_5 = INK_D5,
    .data_6 = INK_D6,
    .data_7 = INK_D7,
    .clock = INK_CL,
    .start_pulse = INK_SPH,
};

static i2c_master_bus_handle_t s_bus;
static bool s_owns_bus;
static i2c_master_dev_handle_t s_pcal;
static i2c_master_dev_handle_t s_tps;
static bool s_pwrup, s_vcom_ctrl, s_wakeup;

/* SPH is GPIO33: epdiy's fast_gpio_set_hi() only reaches GPIO0-31. */
static inline void IRAM_ATTR sph_set(bool hi)
{
    if (hi) GPIO.out1_w1ts.val = 1u << (INK_SPH - 32);
    else    GPIO.out1_w1tc.val = 1u << (INK_SPH - 32);
}

static esp_err_t add_dev(uint16_t addr, i2c_master_dev_handle_t *out)
{
    i2c_device_config_t dc = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = addr,
        .scl_speed_hz = INK_I2C_HZ,
    };
    return i2c_master_bus_add_device(s_bus, &dc, out);
}

static void ink_set_ctrl(epd_ctrl_state_t *state, const epd_ctrl_state_t *const mask)
{
    sph_set(state->ep_sth);

    if (mask->ep_output_enable || mask->ep_mode || mask->ep_stv) {
        uint8_t v = 0;
        if (state->ep_output_enable) v |= P0_OE;
        if (state->ep_mode)          v |= P0_GMODE;
        if (state->ep_stv)           v |= P0_SPV;
        if (s_wakeup)                v |= P0_WAKEUP;
        if (s_pwrup)                 v |= P0_PWRUP;
        if (s_vcom_ctrl)             v |= P0_VCOM_CTRL;
        pca9555_set_value(s_pcal, v, 0);
    }

    if (state->ep_latch_enable) fast_gpio_set_hi(INK_LE);
    else                        fast_gpio_set_lo(INK_LE);
}

static void ink_init(uint32_t epd_row_width, const EpdInitConfig *init_config)
{
    gpio_hold_dis(INK_CL);   /* free CL after a wake */

    if (init_config && init_config->i2c && init_config->i2c->bus_handle) {
        s_bus = init_config->i2c->bus_handle;
        s_owns_bus = false;
    } else {
        i2c_master_bus_config_t bc = {
            .i2c_port = I2C_NUM_0,
            .sda_io_num = INK_I2C_SDA,
            .scl_io_num = INK_I2C_SCL,
            .clk_source = I2C_CLK_SRC_DEFAULT,
            .glitch_ignore_cnt = 7,
            .flags.enable_internal_pullup = true,
        };
        ESP_ERROR_CHECK(i2c_new_master_bus(&bc, &s_bus));
        s_owns_bus = true;
    }
    ESP_ERROR_CHECK(add_dev(INK_PCAL_ADDR, &s_pcal));
    ESP_ERROR_CHECK(add_dev(INK_TPS_ADDR, &s_tps));

    s_pwrup = s_vcom_ctrl = s_wakeup = false;
    /* Port 0: everything an output (all LOW) but nINT and PWR_GOOD. */
    pca9555_set_value(s_pcal, 0x00, 0);
    ESP_ERROR_CHECK(pca9555_set_config(s_pcal, P0_INT | P0_PWR_GOOD, 0));

    PIN_FUNC_SELECT(GPIO_PIN_MUX_REG[INK_LE], PIN_FUNC_GPIO);
    gpio_set_direction(INK_LE, GPIO_MODE_OUTPUT);
    gpio_set_level(INK_LE, 0);

    /* Dummy bytes for timing headroom, as epd_board_v6. */
    i2s_bus_init(&s_i2s, epd_row_width + 32);
    rmt_pulse_init(INK_CKV);
    ESP_LOGI(TAG, "Inkplate 5 Gen2 board ready");
}

static void ink_poweron(epd_ctrl_state_t *state)
{
    i2s_gpio_attach(&s_i2s);

    epd_ctrl_state_t mask = { .ep_stv = true };
    state->ep_stv = true;
    s_wakeup = true;
    ink_set_ctrl(state, &mask);
    vTaskDelay(pdMS_TO_TICKS(5));

    /* Power-up / power-down sequence of the Inkplate library. */
    tps_write_register(s_tps, TPS_REG_UPSEQ0, 0x1B);
    tps_write_register(s_tps, TPS_REG_UPSEQ1, 0x00);
    tps_write_register(s_tps, TPS_REG_DWNSEQ0, 0x1B);
    tps_write_register(s_tps, TPS_REG_DWNSEQ1, 0x00);

    s_pwrup = true;
    ink_set_ctrl(state, &mask);
    s_vcom_ctrl = true;
    ink_set_ctrl(state, &mask);
    vTaskDelay(1);

    int tries = 0;
    while (!(pca9555_read_input(s_pcal, 0) & P0_PWR_GOOD)) {
        if (++tries >= 500) {
            ESP_LOGE(TAG, "power enable failed, INT1 0x%02X INT2 0x%02X",
                     tps_read_register(s_tps, TPS_REG_INT1),
                     tps_read_register(s_tps, TPS_REG_INT2));
            return;
        }
        vTaskDelay(1);
    }

    tps_write_register(s_tps, TPS_REG_ENABLE, 0x3F);

    state->ep_sth = true;
    mask = (epd_ctrl_state_t){ .ep_sth = true };
    ink_set_ctrl(state, &mask);

    tries = 0;
    while ((tps_read_register(s_tps, TPS_REG_PG) & 0xFA) != 0xFA) {
        if (++tries >= 500) {
            ESP_LOGE(TAG, "power good timeout, PG 0x%02X",
                     tps_read_register(s_tps, TPS_REG_PG));
            return;
        }
        vTaskDelay(1);
    }
}

static void ink_poweroff(epd_ctrl_state_t *state)
{
    epd_ctrl_state_t mask = {
        .ep_stv = true,
        .ep_output_enable = true,
        .ep_mode = true,
    };
    s_vcom_ctrl = false;
    s_pwrup = false;
    state->ep_stv = false;
    state->ep_output_enable = false;
    state->ep_mode = false;
    ink_set_ctrl(state, &mask);
    vTaskDelay(1);
    s_wakeup = false;
    ink_set_ctrl(state, &mask);

    i2s_gpio_detach(&s_i2s);
}

static void ink_deinit(void)
{
    /* The TPS65186 sleeps with WAKEUP LOW (ink_poweroff()); every
     * port-0 output LOW. */
    if (s_pcal) pca9555_set_value(s_pcal, 0x00, 0);
    rmt_pulse_deinit();
    i2s_bus_deinit();
    gpio_reset_pin(INK_LE);
    if (s_tps) i2c_master_bus_rm_device(s_tps);
    if (s_pcal) i2c_master_bus_rm_device(s_pcal);
    s_tps = s_pcal = NULL;
    if (s_owns_bus && s_bus) i2c_del_master_bus(s_bus);
    s_bus = NULL;
}

static float ink_temperature(void)
{
    /* The TPS65186 reads the board's NTC only while awake; outside a
     * refresh report the waveform's calibration point. */
    if (!s_wakeup) return 25.0f;
    return (float)tps_read_thermistor(s_tps);
}

const EpdBoardDefinition epd_board_inkplate5v2 = {
    .init = ink_init,
    .deinit = ink_deinit,
    .set_ctrl = ink_set_ctrl,
    .poweron = ink_poweron,
    .measure_vcom = NULL,
    .poweroff = ink_poweroff,
    .set_vcom = NULL,   /* VCOM is in the TPS65186's EEPROM */
    .get_temperature = ink_temperature,
    .gpio_set_direction = NULL,
    .gpio_read = NULL,
    .gpio_write = NULL,
};

#endif /* CONFIG_DRAFTLING_EPDIY_BOARD_INKPLATE5V2 */
