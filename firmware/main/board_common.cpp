/*
 * Helpers for the board files (main/boards/<board>.cpp) and main.cpp,
 * see board.h.
 */
#include <assert.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <driver/gpio.h>

#include "sdkconfig.h"
#include "board.h"
#include "ble_keyboard.h"
#include "display.h"
#include "editor_ui.h"
#include "lvgl_port.h"
#if defined(CONFIG_DRAFTLING_HAS_USB_MSC)
#include "usb_msc.h"
#endif

static const char *TAG = "Draftling";

void inject_key(uint8_t keycode)
{
    kb_event_t ev = {};
    ev.keycode = keycode;
    ev.pressed = true;
    editor_ui_handle_key(&ev);
    ev.pressed = false;
    editor_ui_handle_key(&ev);
}

/* Called by standby just before entering deep sleep */
void pre_sleep_autosave(void)
{
    ESP_LOGI(TAG, "Pre-sleep: autosave + EPD wipe (generic path)");
#if defined(CONFIG_DRAFTLING_HAS_USB_MSC)
    /* Cleanly tell any attached USB host the volume is going away and
     * hand the SD card back to local FatFs before the autosave below
     * writes to it -- deep sleep is not a graceful USB disconnect, and
     * the editor should never write to the card while usb_msc still
     * thinks it owns it. usb_msc_set_mode() is a no-op if the mode is
     * already Off. */
    usb_msc_set_mode(USB_MSC_MODE_OFF);
#endif
    /* Persist every open document (both panes when split), not just the
     * active one: the body if modified -- an untitled one under a new
     * draft name, since deep sleep ends in a reboot -- and always the
     * cursor/scroll sidecar so reopening resumes in place. The LVGL
     * lock keeps the UI task out while the documents are saved. */
    bool doc_locked = draftling_lvgl_port_lock(5000);
    editor_ui_save_all_docs();
    if (doc_locked) draftling_lvgl_port_unlock();
    /* A book being read is opened again on the next start. */
    editor_ui_save_session();
#if defined(CONFIG_DRAFTLING_DISPLAY_EPD)
    /* E-paper retains its image without power. Wipe the panel to a
     * clean white frame so the user does not see the editor frozen on
     * the display while the MCU is in deep sleep. We do this even when
     * CONFIG_DRAFTLING_EPD_BLACK_BACKGROUND is enabled -- the panel is
     * easier to read at a glance when blank, and a black frame held
     * indefinitely is worse for the e-paper than a white one.
     *
     * Take the LVGL mutex first so this does not race with the LVGL
     * task's flush_cb. */
    /* Take the LVGL mutex so the wipe does not race with the LVGL
     * task's flush_cb -- the e-paper backends have no internal lock, so
     * a concurrent display_full_refresh() here and a flush_cb push from
     * the LVGL task corrupt the panel's SPI transaction / dirty-rect
     * state (symptom: the device appears to hang instead of sleeping).
     * The mutex is recursive (draftling_lvgl_port_init), so this also
     * works when pre_sleep_autosave runs inside the LVGL task itself
     * (the "Sleep now" menu path). Wait generously: a single flush is
     * at most a full-screen e-paper refresh (~2 s), and this path is
     * followed immediately by deep sleep, so a few extra seconds cost
     * nothing. A longer wait matters most in the rotated (portrait)
     * flush path, which is slower than the unrotated one. Only wipe
     * without the lock if the LVGL task is genuinely wedged. */
    bool locked = draftling_lvgl_port_lock(5000);
    display_clear(0xFF);
    display_full_refresh();
    if (locked) {
        draftling_lvgl_port_unlock();
    } else {
        ESP_LOGW(TAG, "pre_sleep wipe: LVGL lock not acquired in 5 s, "
                      "proceeded anyway");
    }
#endif
}

static void         (*s_polls[BTN_POLLERS_MAX])(void *);
static volatile int   s_poll_count = 0;
static bool           s_btn_busy = false;   /* a button is pressed */
static esp_timer_handle_t s_poll_timer = NULL;

static void btn_poll_timer_cb(void *arg)
{
    (void)arg;
    static bool fast = false;
    s_btn_busy = false;
    for (int i = 0; i < s_poll_count; i++) s_polls[i](NULL);
    if (s_btn_busy == fast || BTN_IDLE_PERIOD_MS == BTN_POLL_PERIOD_MS) return;
    const uint64_t ms = s_btn_busy ? BTN_POLL_PERIOD_MS : BTN_IDLE_PERIOD_MS;
    if (esp_timer_restart(s_poll_timer, ms * 1000) == ESP_OK) fast = s_btn_busy;
}

void btn_poll_start(void (*poll)(void *arg))
{
    assert(s_poll_count < BTN_POLLERS_MAX);
    s_polls[s_poll_count] = poll;
    s_poll_count = s_poll_count + 1;
    if (s_poll_timer) return;
    esp_timer_create_args_t args = {};
    args.callback = btn_poll_timer_cb;
    args.name     = "buttons";
    ESP_ERROR_CHECK(esp_timer_create(&args, &s_poll_timer));
    ESP_ERROR_CHECK(esp_timer_start_periodic(s_poll_timer,
                                             (uint64_t)BTN_IDLE_PERIOD_MS * 1000));
}

btn_event_t btn_update(btn_state_t *b, bool raw_down, int samples, int long_ticks)
{
    if (raw_down || b->down) s_btn_busy = true;
    if (raw_down == b->down) {
        b->stable = 0;
        if (b->down && long_ticks > 0 && !b->long_fired && ++b->hold >= long_ticks) {
            b->long_fired = true;
            return BTN_EV_LONG;
        }
        return BTN_EV_NONE;
    }
    if (++b->stable < samples) return BTN_EV_NONE;
    b->stable = 0;
    b->down = raw_down;
    bool was_long = b->long_fired;
    b->hold = 0;
    b->long_fired = false;
#if defined(CONFIG_DRAFTLING_LIGHT_SLEEP) && defined(CONFIG_DRAFTLING_NATIVE_USB_PORT)
    if (b->down) light_sleep_pause_for_usb();
#endif
    return (!b->down && !was_long) ? BTN_EV_SHORT : BTN_EV_NONE;
}

void btn_keys_poll(const btn_key_t *keys, btn_state_t *st, int n, int samples)
{
    for (int i = 0; i < n; i++) {
        bool raw_down = gpio_get_level((gpio_num_t)keys[i].pin) == 0;
        if (btn_update(&st[i], raw_down, samples, 0) == BTN_EV_SHORT)
            inject_key(keys[i].keycode);
    }
}

/* Xteink X4 Pro and Seeed reTerminal Sticky: unlike the BOOT-as-wake
 * button of the other boards, this one is labelled "Power" (on the
 * Sticky "Power/AI"). On the X4 Pro there is no hardware latch this
 * firmware uses to physically cut power (XTEINK_POWER_LATCH_PIN only
 * gates peripheral rails), so deep sleep IS that board's power-off; on
 * the Sticky the pre-sleep hook releases PWR_HOLD / PWR_LOCK, a real
 * power-off on battery. A short press (release before the 2 s hold)
 * triggers it instead of waiting for the inactivity timeout, matching
 * what a button labelled Power should do -- through the editor, like
 * Ctrl+P, so unsaved changes get the Save / Discard / Cancel prompt
 * first (editor_ui_request_sleep()). The 2 s hold still forgets BLE
 * keyboards; btn_update() reports a press as one or the other, never
 * both.
 *
 * On the reTerminal Sticky this deliberately does not match the vendor
 * firmware's own convention for this button (FreeInk: "click confirms,
 * hold sleeps") -- see main/boards/seeed_reterminal_sticky.h for why
 * Draftling reuses the X4 Pro convention instead. */
void board_power_button_sleep(void)
{
    ESP_LOGI(TAG, "Power button released -- requesting deep sleep");
    editor_ui_request_sleep();
}
