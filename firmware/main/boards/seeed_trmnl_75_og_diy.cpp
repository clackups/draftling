/*
 * Seeed Studio TRMNL 7.5" (OG) DIY Kit: board code (hooks of board.h).
 */
#include <esp_log.h>
#include <esp_timer.h>
#include <driver/gpio.h>

#include "app_config.h"
#include "board.h"
#include "ble_keyboard.h"
#include "display.h"

static const char *TAG = "Draftling";

static void trmnl_early_init(void)
{
    /* The pre-sleep hook armed the chip-wide digital-pad hold to keep
     * the panel supply (GPIO43) off; on the ESP32-S3 it survives the
     * wake reset and would freeze the panel pins. display_init()
     * releases GPIO43's own hold. */
    gpio_deep_sleep_hold_dis();
}

static void pre_sleep_seeed_trmnl_75_og_diy_deinit(void)
{
    ESP_LOGI(TAG, "Pre-sleep: Seeed TRMNL 7.5in (OG) DIY Kit teardown");

    pre_sleep_autosave();
    /* Deep-sleep command, then the panel supply (GPIO43) off and held
     * (display_deep_sleep_prepare()); the chip-wide digital-pad hold
     * keeps it off through deep sleep. app_main() releases it. */
    display_deep_sleep_prepare();
    gpio_deep_sleep_hold_en();
}

/* ---- Seeed TRMNL 7.5" (OG) DIY Kit buttons D1 / D2 ----
 *
 * D1 and D2 (active-low, internal pull-ups) inject Page Up / Page
 * Down on release, as on the reTerminal Sticky. D4 (WAKEUP_GPIO_NUM)
 * keeps the generic wakeup_btn_init() path (wake source, 2 s hold =
 * forget BLE keyboards). */

static void trmnl_btn_poll_cb(void *arg)
{
    (void)arg;
    static const btn_key_t kButtons[] = {
        { BTN_UP_PIN,   KB_KEY_PAGEUP },
        { BTN_DOWN_PIN, KB_KEY_PAGEDOWN },
    };
    static btn_state_t st[2];
    btn_keys_poll(kButtons, st, 2, 2);
}

static void trmnl_btn_init(void)
{
    gpio_config_t g = {};
    g.intr_type    = GPIO_INTR_DISABLE;
    g.mode         = GPIO_MODE_INPUT;
    g.pin_bit_mask = (1ULL << BTN_UP_PIN) | (1ULL << BTN_DOWN_PIN);
    g.pull_up_en   = GPIO_PULLUP_ENABLE;
    g.pull_down_en = GPIO_PULLDOWN_DISABLE;
    gpio_config(&g);

    esp_timer_create_args_t targs = {};
    targs.callback = trmnl_btn_poll_cb;
    targs.name     = "trmnl_btn";
    esp_timer_handle_t t = NULL;
    ESP_ERROR_CHECK(esp_timer_create(&targs, &t));
    ESP_ERROR_CHECK(esp_timer_start_periodic(t, (uint64_t)BTN_POLL_PERIOD_MS * 1000));
    ESP_LOGI(TAG, "TRMNL kit D1/D2 button poller started (GPIO%d/GPIO%d)",
             BTN_UP_PIN, BTN_DOWN_PIN);
}

extern const board_ops_t board_ops = {
    .early_init = trmnl_early_init,
    .pre_sleep = pre_sleep_seeed_trmnl_75_og_diy_deinit,
    .buttons_init = trmnl_btn_init,
};
