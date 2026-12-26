/*
 * Waveshare ESP32-S3-ePaper-3.97: board code (hooks of board.h).
 */
#include <esp_log.h>
#include <esp_timer.h>
#include <driver/gpio.h>

#include "app_config.h"
#include "board.h"
#include "ble_keyboard.h"
#include "display.h"
#include "sd_card.h"

static const char *TAG = "Draftling";

static void pre_sleep_ws_epaper397_deinit(void)
{
    ESP_LOGI(TAG, "Pre-sleep: Waveshare ESP32-S3-ePaper-3.97 peripheral teardown");

    pre_sleep_autosave();
    /* No touchscreen on this board -- unlike
     * pre_sleep_xteink_x4_pro_deinit(), there is no touchscreen_sleep()
     * call here. */
    (void)sd_card_deinit();
    display_deep_sleep_prepare();
    gpio_deep_sleep_hold_en();
}

/* ---- Waveshare ESP32-S3-ePaper-3.97 Up/Function/Down buttons ----
 *
 * This board has no touchscreen, so these three buttons (plus BOOT,
 * handled by the generic wakeup_btn_init() in main.cpp) are the only way to
 * drive the editor without a keyboard connected: Up/Down inject the
 * arrow keys and Function injects Enter, mirroring the Elecrow
 * CrowPanel 5.79"'s Back/dial-switch convention. All three are
 * polled at BTN_POLL_PERIOD_MS and injected on release. */

static void ws_epaper397_nav_poll_cb(void *arg)
{
    (void)arg;
    static const btn_key_t kButtons[] = {
        { BTN_UP_PIN,       KB_KEY_UP },
        { BTN_DOWN_PIN,     KB_KEY_DOWN },
        { BTN_FUNCTION_PIN, KB_KEY_ENTER },
    };
    static btn_state_t st[3];
    btn_keys_poll(kButtons, st, 3, 2);
}

static void ws_epaper397_nav_init(void)
{
    gpio_config_t g = {};
    g.intr_type    = GPIO_INTR_DISABLE;
    g.mode         = GPIO_MODE_INPUT;
    g.pin_bit_mask = (1ULL << BTN_UP_PIN) | (1ULL << BTN_DOWN_PIN) |
                      (1ULL << BTN_FUNCTION_PIN);
    g.pull_up_en   = GPIO_PULLUP_ENABLE;
    g.pull_down_en = GPIO_PULLDOWN_DISABLE;
    gpio_config(&g);

    esp_timer_create_args_t targs = {};
    targs.callback = ws_epaper397_nav_poll_cb;
    targs.name     = "ws397_nav";
    esp_timer_handle_t t = NULL;
    ESP_ERROR_CHECK(esp_timer_create(&targs, &t));
    ESP_ERROR_CHECK(esp_timer_start_periodic(t, (uint64_t)BTN_POLL_PERIOD_MS * 1000));
    ESP_LOGI(TAG, "Waveshare ePaper-3.97 Up/Function/Down poller started "
                  "(Up=GPIO%d, Function=GPIO%d, Down=GPIO%d)",
             BTN_UP_PIN, BTN_FUNCTION_PIN, BTN_DOWN_PIN);
}

extern const board_ops_t board_ops = {
    .pre_sleep = pre_sleep_ws_epaper397_deinit,
    .buttons_init = ws_epaper397_nav_init,
};
