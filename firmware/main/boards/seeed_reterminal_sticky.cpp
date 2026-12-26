/*
 * Seeed reTerminal Sticky: board code (hooks of board.h).
 */
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <esp_log.h>
#include <esp_rom_sys.h>
#include <esp_timer.h>
#include <driver/gpio.h>
#include <driver/i2c_master.h>

#include "app_config.h"
#include "board.h"
#include "battery.h"
#include "ble_keyboard.h"
#include "display.h"
#include "sd_card.h"
#include "touchscreen.h"

static const char *TAG = "Draftling";

static void reterminal_sticky_early_init(void)
{
    /* Power-rail latch (D flip-flop, D = PWR_HOLD=GPIO45, clock =
     * PWR_LOCK=GPIO46): must be set as early as possible. The
     * pre-sleep hook clears the latch (a real power-off on battery),
     * so on power-on the Power button keeps the rail up only while it
     * is held; the sooner the latch is set, the shorter the press can
     * be -- see the board header comment. The latch only takes D on a
     * rising edge of PWR_LOCK, so PWR_LOCK is driven LOW first, then
     * PWR_HOLD HIGH, then PWR_LOCK HIGH. Release any hold left by
     * pre_sleep_reterminal_sticky_deinit() from before this wake
     * first.
     *
     * gpio_deep_sleep_hold_dis() releases the chip-wide digital-pad
     * autohold that pre_sleep_reterminal_sticky_deinit() armed. On the
     * ESP32-S3 that autohold survives the wake reset and keeps every
     * digital pad (GPIO22-48) frozen until it is disabled. Without it
     * the e-paper power-enable (GPIO47, on the VDD_SPI domain, which
     * is powered down in deep sleep) stays stuck in its unpowered
     * state, display_init() cannot drive it, and the panel never
     * shows anything after the first wake. It only disarms the global
     * latch, not each individual pin's hold, hence the gpio_hold_dis()
     * calls below.
     *
     * Charger enable (CHARGE_EN=GPIO39, active-LOW): driven LOW here
     * so the BQ25616 charges normally while awake, not just once
     * asleep -- see the board header comment for why the JTAG-group
     * reset-default pull-up would otherwise leave it effectively
     * disabled. */
    {
        gpio_deep_sleep_hold_dis();
        gpio_hold_dis((gpio_num_t)PWR_HOLD_PIN);
        gpio_hold_dis((gpio_num_t)PWR_LOCK_PIN);
        gpio_hold_dis((gpio_num_t)CHARGE_EN_PIN);

        gpio_config_t g = {};
        g.intr_type    = GPIO_INTR_DISABLE;
        g.mode         = GPIO_MODE_OUTPUT;
        g.pin_bit_mask = (1ULL << PWR_HOLD_PIN) | (1ULL << PWR_LOCK_PIN) |
                         (1ULL << CHARGE_EN_PIN);
        gpio_set_level((gpio_num_t)PWR_LOCK_PIN, 0);
        gpio_set_level((gpio_num_t)PWR_HOLD_PIN, 1);
        gpio_config(&g);
        esp_rom_delay_us(10);
        gpio_set_level((gpio_num_t)PWR_LOCK_PIN, 1);   /* clock D = HIGH in */
        gpio_set_level((gpio_num_t)CHARGE_EN_PIN, 0);
    }
}

static void reterminal_sticky_power_on(void)
{
    /* The MicroSD card shares the e-paper SPI bus. Power it and park
     * its CS high before display_init() sends anything: an unpowered
     * card loads SCLK/MOSI through its protection diodes, and a
     * floating CS lets it listen to panel traffic. */
    {
        gpio_hold_dis((gpio_num_t)SD_EN_PIN);
        gpio_hold_dis((gpio_num_t)SD_SPI_CS_PIN);
        gpio_config_t g = {};
        g.intr_type    = GPIO_INTR_DISABLE;
        g.mode         = GPIO_MODE_OUTPUT;
        g.pin_bit_mask = (1ULL << SD_EN_PIN) | (1ULL << SD_SPI_CS_PIN);
        gpio_config(&g);
        gpio_set_level((gpio_num_t)SD_SPI_CS_PIN, 1);
        gpio_set_level((gpio_num_t)SD_EN_PIN, 1);
        vTaskDelay(pdMS_TO_TICKS(50));
    }

    /* GT911 power-enable (active-HIGH), then a hardware reset with INT
     * held LOW across the RST rising edge and for 50 ms after it, as
     * the sticky-micronotes firmware does on this board. That selects
     * address 0x5D and performs the GT911's INT synchronisation; with
     * INT left floating (touchscreen_init()'s own plain RST pulse) the
     * chip came up at 0x14 and answered on I2C but never reported a
     * touch. reterminal_sticky_touch_config()
     * sets tcfg.rst to -1 so touchscreen_init() does
     * not pulse RST again. */
    {
        gpio_config_t g = {};
        g.intr_type    = GPIO_INTR_DISABLE;
        g.mode         = GPIO_MODE_OUTPUT;
        g.pin_bit_mask = (1ULL << TOUCH_POWER_EN_PIN) |
                         (1ULL << TOUCH_RST_PIN) | (1ULL << TOUCH_INT_PIN);
        gpio_config(&g);
        gpio_set_level((gpio_num_t)TOUCH_POWER_EN_PIN, 1);
        vTaskDelay(pdMS_TO_TICKS(10));
        gpio_set_level((gpio_num_t)TOUCH_INT_PIN, 0);
        gpio_set_level((gpio_num_t)TOUCH_RST_PIN, 0);
        vTaskDelay(pdMS_TO_TICKS(10));
        gpio_set_level((gpio_num_t)TOUCH_RST_PIN, 1);
        vTaskDelay(pdMS_TO_TICKS(50));
        /* Release INT; touchscreen_init() makes it an input. */
        gpio_set_direction((gpio_num_t)TOUCH_INT_PIN, GPIO_MODE_INPUT);
        ESP_LOGI(TAG, "GT911 power-enabled (GPIO%d) and reset", TOUCH_POWER_EN_PIN);
    }
}

/* The BQ27220 fuel gauge sits on its OWN dedicated I2C bus (I2C_NUM_1,
 * SDA=GAUGE_I2C_SDA_PIN=1, SCL=GAUGE_I2C_SCL_PIN=0), physically separate
 * from the GT911 touch bus that touchscreen_init() creates on I2C_NUM_0
 * later in the boot. Created here, right before the one component that
 * needs it. */
static int reterminal_sticky_battery_init(void)
{
    i2c_master_bus_handle_t gauge_bus = NULL;
    i2c_master_bus_config_t bus_cfg = {};
    bus_cfg.i2c_port          = 1;
    bus_cfg.sda_io_num        = (gpio_num_t)GAUGE_I2C_SDA_PIN;
    bus_cfg.scl_io_num        = (gpio_num_t)GAUGE_I2C_SCL_PIN;
    bus_cfg.clk_source        = I2C_CLK_SRC_DEFAULT;
    bus_cfg.glitch_ignore_cnt = 7;
    bus_cfg.flags.enable_internal_pullup = true;
    esp_err_t bus_err = i2c_new_master_bus(&bus_cfg, &gauge_bus);
    if (bus_err != ESP_OK) {
        ESP_LOGW(TAG, "Gauge I2C bus init failed: %s", esp_err_to_name(bus_err));
        return -1;
    }
    return battery_init_bq27220(gauge_bus);
}

#if defined(CONFIG_DRAFTLING_TOUCHSCREEN)
static void reterminal_sticky_touch_config(touchscreen_config_t *tcfg)
{
    /* Reset already done in reterminal_sticky_power_on(). */
    tcfg->rst = -1;
}
#endif

static void pre_sleep_reterminal_sticky_deinit(void)
{
    ESP_LOGI(TAG, "Pre-sleep: Seeed reTerminal Sticky peripheral teardown");

    pre_sleep_autosave();
    touchscreen_sleep();
    (void)sd_card_deinit();
    display_deep_sleep_prepare();

    /* CHARGE_EN must keep its LOW level through the digital IOMUX
     * power-down that deep sleep performs, or charging stops while
     * asleep on USB -- see the board header comment.
     * gpio_deep_sleep_hold_en() below arms the hold latched here. */
    gpio_hold_en((gpio_num_t)CHARGE_EN_PIN);
    gpio_deep_sleep_hold_en();

    /* Real power-off: clear the power latch. The latch is a D
     * flip-flop (74AHC1G79, D = PWR_HOLD, clock = PWR_LOCK) that only
     * changes on a rising edge of PWR_LOCK, so PWR_HOLD goes LOW first
     * and a LOW -> HIGH edge on PWR_LOCK then clocks it in. Driving
     * both pins LOW, as this hook used to, left the latch set: the
     * board stayed powered and deep-slept on the battery.
     *
     * On battery the rail drops here and nothing below runs; the Power
     * button then cold-boots the board. On USB the rail stays up,
     * standby_enter_sleep() falls through to deep sleep, and
     * unplugging USB later switches the board off. Both pins end LOW
     * (the safe strapping level of GPIO45 / GPIO46; a falling clock
     * edge does not change the latch) and are held there. */
    ESP_LOGI(TAG, "Clearing power latch (power off on battery)");
    gpio_set_level((gpio_num_t)PWR_LOCK_PIN, 0);
    gpio_set_level((gpio_num_t)PWR_HOLD_PIN, 0);
    esp_rom_delay_us(10);
    gpio_set_level((gpio_num_t)PWR_LOCK_PIN, 1);   /* clock D = LOW in */
    esp_rom_delay_us(10);
    gpio_set_level((gpio_num_t)PWR_LOCK_PIN, 0);
    gpio_hold_en((gpio_num_t)PWR_HOLD_PIN);
    gpio_hold_en((gpio_num_t)PWR_LOCK_PIN);
    vTaskDelay(pdMS_TO_TICKS(200));
    ESP_LOGI(TAG, "Still powered (USB?) -- falling back to deep sleep");
}

/* ---- Seeed reTerminal Sticky Up/Down page-turn buttons ----
 *
 * Up and Down (active-low, internal pull-ups) scroll the editor a
 * screen at a time by injecting Page Up / Page Down -- the same
 * convention as the Xteink X4 Pro's Left/Right buttons. Power
 * (WAKEUP_GPIO_NUM) keeps using the generic wakeup_btn_init() path
 * in main.cpp unchanged (deep-sleep wake source, short press = sleep, 2 s
 * hold = forget BLE keyboards). */

static void reterminal_sticky_btn_poll_cb(void *arg)
{
    (void)arg;
    /* Inject on release, matching the Xteink X4 Pro convention. */
    static const btn_key_t kButtons[] = {
        { BTN_UP_PIN,   KB_KEY_PAGEUP },
        { BTN_DOWN_PIN, KB_KEY_PAGEDOWN },
    };
    static btn_state_t st[2];
    btn_keys_poll(kButtons, st, 2, 2);
}

static void reterminal_sticky_btn_init(void)
{
    gpio_config_t g = {};
    g.intr_type    = GPIO_INTR_DISABLE;
    g.mode         = GPIO_MODE_INPUT;
    g.pin_bit_mask = (1ULL << BTN_UP_PIN) | (1ULL << BTN_DOWN_PIN);
    g.pull_up_en   = GPIO_PULLUP_ENABLE;
    g.pull_down_en = GPIO_PULLDOWN_DISABLE;
    gpio_config(&g);

    esp_timer_create_args_t targs = {};
    targs.callback = reterminal_sticky_btn_poll_cb;
    targs.name     = "sticky_btn";
    esp_timer_handle_t t = NULL;
    ESP_ERROR_CHECK(esp_timer_create(&targs, &t));
    ESP_ERROR_CHECK(esp_timer_start_periodic(t, (uint64_t)BTN_POLL_PERIOD_MS * 1000));
    ESP_LOGI(TAG, "Seeed reTerminal Sticky Up/Down button poller started "
                  "(GPIO%d/GPIO%d)", BTN_UP_PIN, BTN_DOWN_PIN);
}

extern const board_ops_t board_ops = {
    .early_init = reterminal_sticky_early_init,
    .power_on = reterminal_sticky_power_on,
    .battery_init = reterminal_sticky_battery_init,
#if defined(CONFIG_DRAFTLING_TOUCHSCREEN)
    .touch_config = reterminal_sticky_touch_config,
#endif
    .pre_sleep = pre_sleep_reterminal_sticky_deinit,
    .buttons_init = reterminal_sticky_btn_init,
    .wakeup_short_press = board_power_button_sleep,
};
