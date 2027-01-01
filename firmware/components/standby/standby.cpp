/*
 * Standby / deep-sleep manager.
 *
 * Tracks user inactivity via an esp_timer. When the configured
 * timeout expires the board enters one of three power-save modes,
 * picked at build time:
 *
 *   * Default (deep sleep + button wake):
 *     esp_deep_sleep_start(); wake via EXT0 on
 *     CONFIG_DRAFTLING_WAKEUP_GPIO (the per-board BOOT button).
 *     On targets that have no EXT0 support (ESP32-P4) and no
 *     LP_IO-capable user input, this falls back to RESET-only
 *     wake (cold boot, autosave restore).
 *
 *   * CONFIG_DRAFTLING_STANDBY_WAKE_ON_TOUCH (deep sleep + touch wake):
 *     same as above but EXT0 is armed on the touchscreen INT pin
 *     reported by touchscreen_get_int_gpio(), so any tap wakes the
 *     device. Preferred on boards with no user buttons.
 *
 *   * CONFIG_DRAFTLING_STANDBY_DISPLAY_OFF (display off, MCU
 *     running): save, blank the display via display_sleep() and
 *     return at once; the next key or tap calls standby_wake(),
 *     which turns it on again (display_wake()) and swallows that
 *     input. The editor keeps its state. Draws more power than deep
 *     sleep but works on hardware with no usable wake source.
 *
 * This file is otherwise board-agnostic. The editor state lives in
 * PSRAM/heap and IS preserved across the display-off path; deep
 * sleep loses it (callers should auto-save first). The timeout
 * value is persisted in NVS.
 */

#include <cstring>
#include <cinttypes>
#include <esp_log.h>
#include <esp_sleep.h>
#if defined(CONFIG_DRAFTLING_LIGHT_SLEEP)
#include <esp_pm.h>
#endif
#include <esp_timer.h>
#include <esp_system.h>
#include <nvs_flash.h>
#include <nvs.h>
#include <driver/gpio.h>
#include <driver/rtc_io.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <soc/soc_caps.h>
#include "sdkconfig.h"

#include "standby.h"
#include "ble_keyboard.h"
#include "display.h"
#include "power.h"
#if defined(CONFIG_DRAFTLING_TOUCHSCREEN)
#include "touchscreen.h"
#endif
#if defined(CONFIG_DRAFTLING_HAS_USB_HOST)
#include "usb_kbd.h"
#endif
#if defined(CONFIG_DRAFTLING_HAS_TAB5_KBD)
#include "tab5_kbd.h"
#endif
#if defined(CONFIG_DRAFTLING_HAS_MATRIX_KBD)
#include "matrix_kbd.h"
#endif

static const char *TAG = "Standby";

/* NVS namespace and key for the timeout value */
#define NVS_NAMESPACE  "standby"
#define NVS_KEY_TOUT   "timeout"

/* GPIO used as EXT0 wake-up source (active-low). The numeric value
 * is selected per board in main/Kconfig.projbuild via the hidden
 * DRAFTLING_WAKEUP_GPIO symbol so the standby code itself stays
 * board-agnostic. */
#define WAKEUP_GPIO    ((gpio_num_t)CONFIG_DRAFTLING_WAKEUP_GPIO)

static uint32_t s_timeout_sec = STANDBY_DEFAULT_TIMEOUT_SEC;
static esp_timer_handle_t s_timer = NULL;
static standby_pre_sleep_cb_t s_pre_sleep_cb = NULL;
static volatile bool s_inhibit = false;    /* see standby_set_inhibit() */
static volatile bool s_idle_inhibit = false; /* see standby_set_idle_inhibit() */
static bool (*s_busy_cb)(void) = NULL;     /* see standby_set_busy_cb() */

/* "No keyboard connected" countdown. Armed in standby_init() from
 * CONFIG_DRAFTLING_NO_KEYBOARD_SLEEP_SEC. When it fires it checks
 * ble_keyboard_is_connected() and only enters deep sleep if no
 * keyboard is paired by then. Independent of the regular inactivity
 * timer above so a long inactivity timeout does not stop us from
 * sleeping when no keyboard is around at all. We poll the BLE state
 * (rather than registering a connect callback) because the BLE
 * connect-callback slot is already used by the editor UI. */
static esp_timer_handle_t s_kb_wait_timer = NULL;

#if defined(CONFIG_DRAFTLING_STANDBY_DISPLAY_OFF)
/* Display-off standby: true while the display is off. */
static volatile bool s_display_off = false;
#endif

/* ---- timer callback ---- */

static void inactivity_cb(void *arg)
{
    (void)arg;
    if (s_idle_inhibit) {
        ESP_LOGI(TAG, "Inactivity timeout reached, idle sleep inhibited");
        return;
    }
    if (s_busy_cb && s_busy_cb()) {
        ESP_LOGI(TAG, "Inactivity timeout reached while busy, waiting once more");
        standby_reset_timer();
        return;
    }
    ESP_LOGI(TAG, "Inactivity timeout reached -- entering deep sleep");
    standby_enter_sleep();
}

#if CONFIG_DRAFTLING_NO_KEYBOARD_SLEEP_SEC > 0 && defined(CONFIG_DRAFTLING_HAS_BATTERY)
/* After a pairing attempt (successful or not) the user gets twice the
 * normal no-keyboard budget, counted from the last pairing event, to
 * retry: a failed passkey entry late in the boot-time countdown would
 * otherwise put the device to sleep almost immediately. */
#define KB_WAIT_AFTER_PAIRING_US \
    (2LL * CONFIG_DRAFTLING_NO_KEYBOARD_SLEEP_SEC * 1000000LL)

static void kb_wait_cb(void *arg)
{
    (void)arg;
    if (s_idle_inhibit) {
        ESP_LOGI(TAG, "No-keyboard timer fired, idle sleep inhibited");
        return;
    }
    if (s_busy_cb && s_busy_cb()) {
        ESP_LOGI(TAG, "No-keyboard timer fired while busy, waiting once more");
        esp_timer_start_once(s_kb_wait_timer,
                             CONFIG_DRAFTLING_NO_KEYBOARD_SLEEP_SEC * 1000000ULL);
        return;
    }
    int64_t last_pair = ble_keyboard_last_pairing_activity_us();
    if (last_pair > 0 && !ble_keyboard_is_connected()) {
        int64_t remaining = last_pair + KB_WAIT_AFTER_PAIRING_US
                            - esp_timer_get_time();
        if (remaining > 0) {
            ESP_LOGI(TAG, "No-keyboard timer fired during pairing -- "
                          "extending by %lld s", (long long)(remaining / 1000000));
            esp_timer_start_once(s_kb_wait_timer, (uint64_t)remaining);
            return;
        }
    }
    if (ble_keyboard_is_connected()) {
        ESP_LOGI(TAG, "No-keyboard timer fired but a BLE keyboard is connected -- staying awake");
        return;
    }
#if defined(CONFIG_DRAFTLING_HAS_USB_HOST)
    if (usb_kbd_is_connected()) {
        ESP_LOGI(TAG, "No-keyboard timer fired but a USB keyboard is connected -- staying awake");
        return;
    }
#endif
#if defined(CONFIG_DRAFTLING_HAS_TAB5_KBD)
    if (tab5_kbd_is_present()) {
        ESP_LOGI(TAG, "No-keyboard timer fired but Tab5 keyboard is connected -- staying awake");
        return;
    }
#endif
#if defined(CONFIG_DRAFTLING_HAS_MATRIX_KBD)
    if (matrix_kbd_is_present()) {
        ESP_LOGI(TAG, "No-keyboard timer fired but the built-in keyboard is there -- staying awake");
        return;
    }
#endif
    ESP_LOGI(TAG, "No keyboard connected within %d s -- entering deep sleep",
             CONFIG_DRAFTLING_NO_KEYBOARD_SLEEP_SEC);
    standby_enter_sleep();
}
#endif

/* ---- helpers ---- */

static void start_timer(void)
{
    if (!s_timer || s_timeout_sec == 0) return;
    /* (Re)start one-shot timer */
    esp_timer_stop(s_timer);   /* ignore error if not running */
    esp_timer_start_once(s_timer, (uint64_t)s_timeout_sec * 1000000ULL);
}

static void stop_timer(void)
{
    if (s_timer) esp_timer_stop(s_timer);
}

/* ---- public API ---- */

extern "C" void standby_init(void)
{
    /* Load timeout from NVS (default if not found) */
    nvs_handle_t h;
    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &h) == ESP_OK) {
        uint32_t val = 0;
        if (nvs_get_u32(h, NVS_KEY_TOUT, &val) == ESP_OK) {
            s_timeout_sec = val;
        }
        nvs_close(h);
    }

    /* Create the one-shot inactivity timer */
    esp_timer_create_args_t args = {};
    args.callback = inactivity_cb;
    args.name = "standby";
    ESP_ERROR_CHECK(esp_timer_create(&args, &s_timer));

    /* Start the timer if timeout is non-zero */
    if (s_timeout_sec > 0) {
        start_timer();
    }

    /* Arm the "no keyboard connected" deep-sleep countdown. When the
     * timer fires kb_wait_cb checks ble_keyboard_is_connected() and
     * only sleeps if no keyboard is paired by then. A value of 0
     * disables the feature (keep scanning indefinitely).
     *
     * The entire purpose of this countdown is to conserve battery on
     * portable boards that may have been powered on accidentally or
     * out of range of their paired keyboard. On USB-powered dev
     * boards with no battery (Guition JC3248W535) deep-sleeping
     * after 3 minutes of no keyboard just blanks the display
     * unexpectedly while the user is still setting things up, so we
     * gate the arming on CONFIG_DRAFTLING_HAS_BATTERY. */
#if CONFIG_DRAFTLING_NO_KEYBOARD_SLEEP_SEC > 0 && defined(CONFIG_DRAFTLING_HAS_BATTERY)
    {
        esp_timer_create_args_t kb_args = {};
        kb_args.callback = kb_wait_cb;
        kb_args.name = "standby_kb";
        ESP_ERROR_CHECK(esp_timer_create(&kb_args, &s_kb_wait_timer));
        esp_timer_start_once(s_kb_wait_timer,
            (uint64_t)CONFIG_DRAFTLING_NO_KEYBOARD_SLEEP_SEC * 1000000ULL);
        ESP_LOGI(TAG, "No-keyboard sleep armed (%d s)",
                 CONFIG_DRAFTLING_NO_KEYBOARD_SLEEP_SEC);
    }
#else
    ESP_LOGI(TAG, "No-keyboard sleep disabled "
                  "(no battery on this board, or timer = 0)");
#endif

    ESP_LOGI(TAG, "Standby initialized, timeout=%" PRIu32 " s", s_timeout_sec);
}

extern "C" void standby_reset_timer(void)
{
    if (s_timeout_sec > 0) {
        start_timer();
    }
}

extern "C" uint32_t standby_get_timeout(void)
{
    return s_timeout_sec;
}

extern "C" void standby_set_timeout(uint32_t seconds)
{
    s_timeout_sec = seconds;

    /* Persist to NVS */
    nvs_handle_t h;
    if (nvs_open(NVS_NAMESPACE, NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_u32(h, NVS_KEY_TOUT, seconds);
        nvs_commit(h);
        nvs_close(h);
    }

    if (seconds == 0) {
        stop_timer();
    } else {
        start_timer();
    }

    ESP_LOGI(TAG, "Timeout set to %" PRIu32 " s", seconds);
}

extern "C" void standby_set_pre_sleep_cb(standby_pre_sleep_cb_t cb)
{
    s_pre_sleep_cb = cb;
}

/* Pick the EXT0 wake GPIO. By default this is the per-board BOOT
 * button from Kconfig; when wake-on-touch is enabled and the
 * touchscreen driver has been initialised with an INT pin, that
 * INT pin overrides the default. */
static gpio_num_t resolve_wake_gpio(void)
{
    gpio_num_t g = WAKEUP_GPIO;
#if defined(CONFIG_DRAFTLING_STANDBY_WAKE_ON_TOUCH) && defined(CONFIG_DRAFTLING_TOUCHSCREEN)
    int tg = touchscreen_get_int_gpio();
    if (tg >= 0 && rtc_gpio_is_valid_gpio((gpio_num_t)tg)) {
        g = (gpio_num_t)tg;
    } else if (tg >= 0) {
        ESP_LOGW(TAG, "Touch INT GPIO%d is not RTC-capable; "
                      "falling back to GPIO%d for EXT0 wake",
                 tg, (int)WAKEUP_GPIO);
    }
#endif
    return g;
}

#if defined(CONFIG_DRAFTLING_STANDBY_DISPLAY_OFF)

/* Display-off standby: run the pre-sleep hook (save) and turn the
 * display off; the MCU keeps running and so does the editor. The
 * next key or tap turns the display on again through standby_wake(),
 * which the input paths call on the LVGL task; that input only wakes. */
static void enter_display_off(void)
{
    if (s_display_off) return;
    ESP_LOGI(TAG, "Standby: turning display off");
    if (s_pre_sleep_cb) {
        s_pre_sleep_cb();
    }
    display_sleep();
    s_display_off = true;
}

extern "C" bool standby_wake(void)
{
    if (!s_display_off) return false;
    ESP_LOGI(TAG, "Standby: input, turning display on");
    s_display_off = false;
    display_wake();
    /* Rearm the inactivity timer so we go back to sleep after the
     * user finishes interacting. */
    if (s_timeout_sec > 0) start_timer();
    return true;
}

#else
extern "C" bool standby_wake(void)
{
    return false;
}
#endif /* CONFIG_DRAFTLING_STANDBY_DISPLAY_OFF */

/* Timer wake used when the wake pin is still LOW at sleep entry and
 * EXT0 cannot be armed (see standby_enter_sleep()). */
#define STUCK_WAKE_PIN_TIMER_SEC 60

#if (SOC_PM_SUPPORT_EXT0_WAKEUP || \
     (SOC_PM_SUPPORT_EXT1_WAKEUP && defined(CONFIG_DRAFTLING_WAKEUP_EXT1))) && \
    CONFIG_DRAFTLING_WAKEUP_GPIO >= 0 && \
    !defined(CONFIG_DRAFTLING_STANDBY_DISPLAY_OFF)
/* Enable the RTC pull-up (and disable the pull-down) on a wake pin.
 * See standby_enter_sleep() for why. */
static void wake_pin_pullup(gpio_num_t g)
{
    if (!rtc_gpio_is_valid_gpio(g)) {
        ESP_LOGW(TAG, "GPIO%d is not RTC-capable; cannot enable internal pull-up",
                 (int)g);
        return;
    }
    esp_err_t err = rtc_gpio_pullup_en(g);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "rtc_gpio_pullup_en(GPIO%d) failed: %s",
                 (int)g, esp_err_to_name(err));
    }
    err = rtc_gpio_pulldown_dis(g);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "rtc_gpio_pulldown_dis(GPIO%d) failed: %s",
                 (int)g, esp_err_to_name(err));
    }
}

/* Wait until a wake pin reads HIGH 3 times in a row (20 ms apart), for
 * up to 10 s. Returns false if it is still LOW then. See
 * standby_enter_sleep() for why. */
static bool wait_wake_pin_high(gpio_num_t g)
{
    const int poll_ms       = 20;
    const int required_high = 3;
    const int max_wait_ms   = 10000;
    int consec_high = 0;
    int waited_ms   = 0;
    while (consec_high < required_high) {
        if (gpio_get_level(g) == 1) {
            consec_high++;
        } else {
            if (waited_ms == 0) {
                ESP_LOGI(TAG, "Wake pin GPIO%d is LOW -- waiting for "
                              "button release", (int)g);
            }
            consec_high = 0;
        }
        if (consec_high >= required_high) {
            break;
        }
        if (waited_ms >= max_wait_ms) {
            ESP_LOGW(TAG, "Wake pin GPIO%d still LOW after %d ms",
                     (int)g, max_wait_ms);
            return false;
        }
        vTaskDelay(pdMS_TO_TICKS(poll_ms));
        waited_ms += poll_ms;
    }
    if (waited_ms > 0) {
        ESP_LOGI(TAG, "Wake pin GPIO%d settled HIGH after %d ms",
                 (int)g, waited_ms);
    }
    return true;
}
#endif

extern "C" void standby_set_inhibit(bool inhibit)
{
    s_inhibit = inhibit;
    ESP_LOGI(TAG, "Sleep %s", inhibit ? "inhibited" : "allowed again");
    if (!inhibit) standby_reset_timer();
}

extern "C" void standby_set_busy_cb(bool (*busy)(void))
{
    s_busy_cb = busy;
}

extern "C" void standby_set_idle_inhibit(bool inhibit)
{
    if (s_idle_inhibit == inhibit) return;
    s_idle_inhibit = inhibit;
    ESP_LOGI(TAG, "Idle sleep %s", inhibit ? "inhibited" : "allowed again");
    if (!inhibit) standby_reset_timer();
}

static void enter_sleep(void)
{
    if (s_inhibit) {
        ESP_LOGI(TAG, "Sleep request ignored (inhibited)");
        return;
    }
    stop_timer();
    if (s_kb_wait_timer) {
        esp_timer_stop(s_kb_wait_timer);
    }

#if defined(CONFIG_DRAFTLING_STANDBY_DISPLAY_OFF)
    enter_display_off();
    return;
#else

    if (s_pre_sleep_cb) {
        s_pre_sleep_cb();
    }

    /* Cut the backlight (BL pin driven LOW + held through deep
     * sleep) so the panel goes visually dark and the BL boost
     * circuit stops drawing current. We deliberately leave the
     * panel controller itself in its normal display-on state --
     * see display_deep_sleep_prepare() in display_axs15231b.cpp
     * for the rationale. No-op on reflective / e-paper backends
     * that have no backlight. */
    display_deep_sleep_prepare();

#if defined(CONFIG_DRAFTLING_HAS_POWER_LATCH)
    /* On boards with a hardware power latch (Waveshare Touch-LCD-
     * 3.49) the cleanest "deep sleep" is a full power-off: cut the
     * battery rail via the TCA9554 latch and let the user re-apply
     * VBAT with the PWR button to cold-boot. This is also the only
     * way to reliably extinguish the LCD on this board -- the
     * controller and BL boost circuit are downstream of the latch,
     * so as long as the rail is up the panel keeps drawing power
     * and may still show its last frame.
     *
     * power_off() returns when there is no battery to cut (USB-only
     * supply), in which case we fall through to the usual deep
     * sleep below so the chip still saves what little power it can. */
    ESP_LOGI(TAG, "Cutting power latch (battery shutdown)...");
    power_off();
    ESP_LOGI(TAG, "Power latch had no effect (USB power?) -- "
                  "falling back to deep sleep");
#endif

    gpio_num_t wake_gpio = resolve_wake_gpio();

#if defined(CONFIG_DRAFTLING_LIGHT_SLEEP)
    /* End automatic light sleep and drop the wake sources it left armed:
     * its timer would wake the chip from deep sleep at once. Isolate the
     * pins in sleep again (light_sleep_keep_pins() in main.cpp), for the
     * light sleep below. */
    {
        esp_pm_config_t pm = {};
        pm.max_freq_mhz = CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ;
        pm.min_freq_mhz = CONFIG_DRAFTLING_CPU_MIN_FREQ_MHZ;
        pm.light_sleep_enable = false;
        esp_pm_configure(&pm);
        esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
        esp_sleep_enable_gpio_switch(true);
    }
#endif

#if defined(CONFIG_DRAFTLING_MODEL_LILYGO_T5_EPD_S3_PRO_H752)
    /* Original H752: the only user key is GPIO48, which is not an
     * RTC IO on the ESP32-S3 (EXT0/EXT1 cover GPIO0-21 only), so a
     * deep-sleeping chip could only be revived with the RESET
     * button. Mirror the known-good reader firmware
     * (t5s3-reader HalGPIO::startDeepSleep, BOARD_T5S3_H752 branch):
     * enter LIGHT sleep with a digital GPIO wake on the key, then
     * restart so the firmware cold-boots exactly as it would after
     * a deep-sleep wake. Light sleep idles at a few mA rather than
     * deep-sleep microamps, but it is the only configuration in
     * which the key can turn this hardware revision back on. */
    {
        gpio_config_t g = {};
        g.intr_type    = GPIO_INTR_DISABLE;
        g.mode         = GPIO_MODE_INPUT;
        g.pin_bit_mask = 1ULL << wake_gpio;
        g.pull_up_en   = GPIO_PULLUP_ENABLE;
        g.pull_down_en = GPIO_PULLDOWN_DISABLE;
        gpio_config(&g);

        /* If the key is still held from the press that triggered
         * sleep, wait for release so the LOW level does not wake us
         * straight back up. Cap the wait; a stuck key should not
         * block sleep forever. */
        int waited_ms = 0;
        while (gpio_get_level(wake_gpio) == 0 && waited_ms < 2000) {
            vTaskDelay(pdMS_TO_TICKS(20));
            waited_ms += 20;
        }

        esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
        gpio_wakeup_enable(wake_gpio, GPIO_INTR_LOW_LEVEL);
        esp_sleep_enable_gpio_wakeup();
        ESP_LOGI(TAG, "Entering light sleep, wake on GPIO%d low...",
                 (int)wake_gpio);
        esp_light_sleep_start();
        gpio_wakeup_disable(wake_gpio);
        esp_restart();
        /* Does not return */
    }
#endif /* CONFIG_DRAFTLING_MODEL_LILYGO_T5_EPD_S3_PRO_H752 */

#if SOC_PM_SUPPORT_EXT0_WAKEUP && CONFIG_DRAFTLING_WAKEUP_GPIO >= 0
    /* EXT0's level comparator and the RTC IO pull-up we are about to
     * enable both live in the RTC_PERIPH power domain. A pre-sleep
     * callback may have called esp_sleep_pd_config(RTC_PERIPH, OFF)
     * to shave a few microamps -- on the LilyGO T5 E-Paper S3 Pro
     * this is set in pre_sleep_t5_deinit(). In theory IDF auto-
     * promotes the domain back to ON when EXT0 is armed, but on
     * ESP32-S3 with CONFIG_ESP_SLEEP_GPIO_RESET_WORKAROUND active we
     * have observed the chip wake immediately from deep sleep with
     * wakeup_cause=EXT0 in that configuration even when the wake
     * pin reads stable HIGH for many ms before arming. The most
     * plausible explanation is that the pull-up momentarily lifts
     * during the sleep-entry transition and EXT0 latches a strapping
     * pin (e.g. BOOT / GPIO0) low. Force the domain ON here to make
     * the intent explicit and pin the bias rails up across entry. */
    esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH, ESP_PD_OPTION_ON);

    /* Enable the internal RTC pull-up on the wake pin and disable any
     * pull-down so the EXT0 wake-on-low source does not fire
     * immediately. The supported buttons (RLCD-4.2 button on GPIO18
     * and PaperS3 BOOT on GPIO0 / strapping pin) already have
     * external pull-ups, so adding an internal pull-up here is
     * harmless: the two pull-ups simply parallel. We always enable
     * it so the behaviour is consistent across boards.
     *
     * On wake-on-touch boards (CONFIG_DRAFTLING_STANDBY_WAKE_ON_TOUCH)
     * the same pull-up keeps the AXS5106L's open-drain INT line
     * idle-high while no touch is active, so EXT0 only fires when
     * the controller actually pulls INT low.
     *
     * rtc_gpio_pullup_en() routes through the RTC IO mux, so the
     * pull-up survives into deep sleep. Errors are logged but not
     * fatal: a non-RTC-capable GPIO will be rejected here, and we
     * still want to attempt deep sleep with whatever wake-up
     * configuration we can make work. */
    wake_pin_pullup(wake_gpio);

    /* Wait for the wake pin to actually settle HIGH before arming
     * EXT0. Without this, we have observed boards (LilyGO T5 E-Paper
     * S3 Pro) waking immediately from deep sleep with
     * reset_reason=ESP_RST_DEEPSLEEP + wakeup_cause=EXT0 on the very
     * first boot line, even though no button was pressed and no
     * touch occurred. The cause is that the wake pin is briefly LOW
     * at the moment esp_sleep_enable_ext0_wakeup() is called -- e.g.
     * the BOOT-button net dipping while the EPD power rail collapses
     * during display_deep_sleep_prepare(), a still-held button, or
     * a touch controller INT line that has not released yet on
     * wake-on-touch boards. EXT0 is a level detector, so any LOW
     * sample at arm time latches the wake source.
     *
     * Poll the pad every 20 ms and require 3 consecutive HIGH reads
     * (~60 ms quiet window) before we arm EXT0. A held button (e.g.
     * the user pressing Power while the pre-sleep teardown is still
     * running) gets up to 10 s to be released. If the pin is still
     * LOW past that we skip EXT0 arming -- better than burning the
     * battery in a wake-sleep loop -- and wake on a timer instead,
     * since some boards (Seeed reTerminal Sticky) have no reachable
     * RESET button and would otherwise never wake again. We use
     * gpio_get_level() because at this point the pad is still on
     * the digital GPIO matrix; esp_sleep_enable_ext0_wakeup() is
     * what later switches it to the RTC IO mux. */
    bool wake_pin_ready = wait_wake_pin_high(wake_gpio);

    /* Configure wake-up GPIO as EXT0 wake-up source (wake on low level) */
    esp_err_t wake_err = ESP_FAIL;
    if (wake_pin_ready) {
        wake_err = esp_sleep_enable_ext0_wakeup(wake_gpio, 0);
        if (wake_err != ESP_OK) {
            ESP_LOGW(TAG, "esp_sleep_enable_ext0_wakeup(GPIO%d) failed: %s -- "
                          "device will only wake via RESET",
                     (int)wake_gpio, esp_err_to_name(wake_err));
        } else {
            ESP_LOGI(TAG, "Entering deep sleep, wake on GPIO%d (final level=%d)...",
                     (int)wake_gpio, gpio_get_level(wake_gpio));
        }
    } else {
        ESP_LOGW(TAG, "Skipping EXT0 arm on GPIO%d to avoid an immediate "
                      "wake; waking on a %d s timer instead",
                 (int)wake_gpio, STUCK_WAKE_PIN_TIMER_SEC);
        esp_sleep_enable_timer_wakeup((uint64_t)STUCK_WAKE_PIN_TIMER_SEC *
                                      1000000ULL);
        ESP_LOGI(TAG, "Entering deep sleep (EXT0 skipped, wake via timer "
                      "or RESET)...");
    }

#if SOC_PM_SUPPORT_EXT1_WAKEUP && CONFIG_DRAFTLING_WAKEUP_GPIO_EXTRA >= 0
    /* Second wake button (e.g. the button that was just held to put
     * the device to sleep): EXT1, any-low, next to EXT0 above. Same
     * pull-up and wait-for-release treatment as the main wake pin;
     * if it stays LOW it is simply not armed. */
    {
        gpio_num_t extra = (gpio_num_t)CONFIG_DRAFTLING_WAKEUP_GPIO_EXTRA;
        wake_pin_pullup(extra);
        if (wait_wake_pin_high(extra)) {
            esp_err_t err = esp_sleep_enable_ext1_wakeup_io(
                1ULL << extra, ESP_EXT1_WAKEUP_ANY_LOW);
            if (err != ESP_OK) {
                ESP_LOGW(TAG, "esp_sleep_enable_ext1_wakeup_io(GPIO%d) "
                              "failed: %s", (int)extra, esp_err_to_name(err));
            } else {
                ESP_LOGI(TAG, "Also waking on GPIO%d (EXT1)", (int)extra);
            }
        } else {
            ESP_LOGW(TAG, "Extra wake pin GPIO%d stuck LOW -- not armed",
                     (int)extra);
        }
    }
#endif
#elif SOC_PM_SUPPORT_EXT1_WAKEUP && defined(CONFIG_DRAFTLING_WAKEUP_EXT1) && \
      CONFIG_DRAFTLING_WAKEUP_GPIO >= 0
    /* Targets with EXT1 but no EXT0 (ESP32-C61): the wake button is
     * armed through EXT1, any-low, with the same pull-up and
     * wait-for-release treatment as the EXT0 path above. The pin must
     * be an LP IO (rtc_gpio_is_valid_gpio()). */
    wake_pin_pullup(wake_gpio);
    if (wait_wake_pin_high(wake_gpio)) {
        esp_err_t err = esp_sleep_enable_ext1_wakeup_io(
            1ULL << wake_gpio, ESP_EXT1_WAKEUP_ANY_LOW);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "esp_sleep_enable_ext1_wakeup_io(GPIO%d) failed: "
                          "%s -- device will only wake via RESET",
                     (int)wake_gpio, esp_err_to_name(err));
        } else {
            ESP_LOGI(TAG, "Entering deep sleep, wake on GPIO%d (EXT1)...",
                     (int)wake_gpio);
        }
    } else {
        ESP_LOGW(TAG, "Wake pin GPIO%d stuck LOW -- waking on a %d s "
                      "timer instead", (int)wake_gpio,
                 STUCK_WAKE_PIN_TIMER_SEC);
        esp_sleep_enable_timer_wakeup((uint64_t)STUCK_WAKE_PIN_TIMER_SEC *
                                      1000000ULL);
    }
#else
    /* Target or board has no configured GPIO wake source (including
     * ESP32-P4 and boards without a user wake button).
     * Some of these support EXT1 / LP_IO GPIO wakeup but only for a
     * restricted set of pins (LP_IO range, e.g. GPIO0-15 on P4). On
     * the only P4 board currently supported (M5Stack Tab5) no user
     * button or touch INT lands on an LP_IO pin, so the only viable
     * wake path is the hardware RESET button -- the chip cold-boots
     * and the editor restores state from autosave on the next run.
     * We therefore skip GPIO-wake arming entirely here;
     * any timer / touch wake source can still be enabled by the
     * caller via the standard esp_sleep_* APIs before invoking
     * standby_enter_sleep(). */
    (void)wake_gpio;
    ESP_LOGI(TAG, "Entering deep sleep (no GPIO wake source on this target; "
                  "wake via RESET)...");
#endif
    esp_deep_sleep_start();
    /* Does not return */
#endif /* !CONFIG_DRAFTLING_STANDBY_DISPLAY_OFF */
}

/* The pre-sleep hook saves the open documents through FatFs and NVS
 * and shuts the peripherals down, which overflows the esp_timer task's
 * 3.5 KB stack. The timers above and the button pollers call from that
 * task, so the work moves to a task of its own there, with the stack
 * size of the LVGL task, on which Ctrl+P and "Sleep now" run it. The
 * stack is internal RAM: NVS and flash document storage switch the
 * PSRAM off. */
#define SLEEP_TASK_STACK 8192
#define SLEEP_TASK_PRIO  5

static volatile bool s_sleep_task_running = false;

static void sleep_task(void *arg)
{
    (void)arg;
    enter_sleep();
    /* Only when inhibited or with display-off standby */
    s_sleep_task_running = false;
    vTaskDelete(NULL);
}

extern "C" void standby_enter_sleep(void)
{
    if (strcmp(pcTaskGetName(NULL), "esp_timer") != 0) {
        enter_sleep();
        return;
    }
    if (s_sleep_task_running) return;
    s_sleep_task_running = true;
    if (xTaskCreate(sleep_task, "sleep", SLEEP_TASK_STACK, NULL,
                    SLEEP_TASK_PRIO, NULL) != pdPASS) {
        s_sleep_task_running = false;
        ESP_LOGE(TAG, "No memory for the sleep task, trying again in 10 s");
        if (s_timer) {
            esp_timer_stop(s_timer);
            esp_timer_start_once(s_timer, 10 * 1000000ULL);
        }
    }
}
