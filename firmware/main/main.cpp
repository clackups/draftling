#include <cstdio>
#include <cinttypes>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <esp_log.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <nvs_flash.h>
#include <nvs.h>
#include <driver/spi_master.h>
#include <driver/gpio.h>
#include <esp_sleep.h>
#if defined(CONFIG_DRAFTLING_LIGHT_SLEEP)
#include <esp_event.h>
#include <esp_wifi.h>
#include <esp_private/esp_gpio_reserve.h>
#endif
#include <driver/rmt_tx.h>
#include <driver/i2c_master.h>
#include "sdkconfig.h"

#include "app_config.h"
#include "board.h"
#include "display.h"
#include "display_type.h"
#include "lvgl_port.h"
#include "sd_card.h"
#include "ble_keyboard.h"
#include "editor.h"
#include "editor_ui.h"
#if defined(CONFIG_DRAFTLING_HAS_FW_UPDATE)
#include "fw_update.h"
#endif
#include "wifi_manager.h"
#include "git_sync.h"
#include "standby.h"
#include "esp_pm.h"
#include "battery.h"
#include "touchscreen.h"
#include "power.h"
#if defined(CONFIG_DRAFTLING_HAS_USB_HOST)
#include "usb_kbd.h"
#endif
#if defined(CONFIG_DRAFTLING_HAS_MATRIX_KBD)
#include "matrix_kbd.h"
#endif

static const char *TAG = "Draftling";

#if defined(CONFIG_DRAFTLING_DEBUG_POWER) || \
    defined(CONFIG_DRAFTLING_CHARGER_WATCHDOG_REASSERT)
/* esp_timer handle for the periodic charger maintenance task. Created
 * once after battery_init_bq25896() succeeds; runs every 30 s and
 * does two things:
 *
 *   - Always re-asserts the safety-critical BQ25896 registers
 *     (ICO_EN=0 in REG02, WATCHDOG=00 in REG07) when
 *     CONFIG_DRAFTLING_CHARGER_WATCHDOG_REASSERT is set. Idempotent
 *     and cheap (two I2C RMW + write transactions). Catches the
 *     edge case where a one-off bus glitch or a missed write at
 *     boot would otherwise leave the charger in its 500 mA USB-SDP
 *     default until reboot.
 *
 *   - When CONFIG_DRAFTLING_DEBUG_POWER is also set AND the chip
 *     currently sees VBUS, logs the full diagnostic register set
 *     (REG00 / REG0B / REG0C / REG0E / REG0F / REG10 / REG11 /
 *     REG12 / REG13). This is enough to localise a slow-charge
 *     regression to a specific status bit (THERM_STAT, VDPM_STAT,
 *     NTC_FAULT, IDPM_STAT, etc.) without a bench meter.
 */
static esp_timer_handle_t s_charger_maint_timer = NULL;

/* 30 s cadence for the BQ25896 maintenance / debug timer: short
 * enough to recover from a 40 s POR I2C watchdog timeout before it
 * reverts our register writes, long enough that the periodic I2C
 * traffic is negligible. */
#define CHARGER_MAINT_PERIOD_US ((uint64_t)30 * 1000 * 1000)

static void charger_maint_cb(void *arg)
{
    (void)arg;
#if defined(CONFIG_DRAFTLING_CHARGER_WATCHDOG_REASSERT)
    battery_bq25896_reassert_config();
#endif
#if defined(CONFIG_DRAFTLING_DEBUG_POWER)
    /* Only dump status while charging is plausible. Avoids spamming
     * the log every 30 s when the device is running on battery and
     * there is no useful charger telemetry to report. */
    if (battery_bq25896_vbus_present() == 1) {
        battery_bq25896_dump_status();
    }
#endif
}

static void charger_maint_start(void)
{
    if (s_charger_maint_timer) return;
    esp_timer_create_args_t args = {};
    args.callback = charger_maint_cb;
    args.name     = "charger_maint";
    if (esp_timer_create(&args, &s_charger_maint_timer) != ESP_OK) {
        ESP_LOGW(TAG, "charger_maint: esp_timer_create failed");
        s_charger_maint_timer = NULL;
        return;
    }
    /* 30 s cadence: see CHARGER_MAINT_PERIOD_US comment above. */
    if (esp_timer_start_periodic(s_charger_maint_timer,
                                 CHARGER_MAINT_PERIOD_US) != ESP_OK) {
        ESP_LOGW(TAG, "charger_maint: esp_timer_start_periodic failed");
    }
}
#endif /* DEBUG_POWER || CHARGER_WATCHDOG_REASSERT */

#if defined(CONFIG_DRAFTLING_DEBUG_POWER)
/* NVS keys for the deep-sleep drain estimator. Written by
 * pre_sleep_t5_deinit on the way into deep sleep; read back here on
 * the next cold boot to compute "uA average" across the sleep
 * interval. esp_sleep_get_wakeup_causes() distinguishes wake-from-
 * deep-sleep (we have a meaningful delta) from a real cold boot
 * (we don't -- the SOC drop, if any, came from active use, not
 * sleep). The wall-clock anchor is uptime since wake; combined with
 * the BQ27220's reported SOC step it is enough for a rough but
 * useful "device drew X uA average for Y minutes" estimate. */
static void log_boot_power_telemetry(void)
{
    int mv  = battery_read_mv();
    int soc = battery_read_percent();
    int cur = battery_read_current_ma();
    ESP_LOGI(TAG, "Boot telemetry: %dmV %d%% %dmA (signed: +charge / -load)",
             mv, soc, cur);

    if (esp_sleep_get_wakeup_causes() & BIT(ESP_SLEEP_WAKEUP_UNDEFINED)) {
        /* Power-on / RESET / brown-out: no prior sleep entry to
         * compare against, so the persisted entry SOC is stale. */
        return;
    }

    nvs_handle_t h;
    if (nvs_open("draftling_pwr", NVS_READONLY, &h) != ESP_OK) return;
    uint8_t entry_soc = 0xFF;
    int32_t entry_mv  = 0;
    int32_t entry_cur = 0;
    esp_err_t e1 = nvs_get_u8(h,  "entry_soc",  &entry_soc);
    (void)nvs_get_i32(h, "entry_mv",   &entry_mv);
    (void)nvs_get_i32(h, "entry_curr", &entry_cur);
    nvs_close(h);
    if (e1 != ESP_OK || entry_soc > 100 || soc < 0) return;

    int delta_soc = (int)entry_soc - soc;
    /* esp_sleep_get_wakeup_causes() is set on the wake that just
     * happened; uptime since wake is a good proxy for "time spent
     * post-wake" but the *sleep duration* is what we actually want.
     * ESP-IDF exposes that only on targets with RTC slow clock
     * retention; with RTC_SLOW_MEM powered off (our pre-sleep
     * hook) it is unavailable. As a fallback we report the SOC
     * delta and let the operator divide by their observed wall
     * clock. Without a wall-clock the uA estimate is meaningless,
     * so we skip it. */
    ESP_LOGI(TAG,
        "Sleep delta vs persisted entry: dSOC=%d%% (entry %u%% @ %ldmV, %ldmA) "
        "-> woke at %d%% @ %dmV, %dmA",
        delta_soc,
        (unsigned)entry_soc, (long)entry_mv, (long)entry_cur,
        soc, mv, cur);
}
#endif /* CONFIG_DRAFTLING_DEBUG_POWER */

#if defined(BOARD_WS2812_PIN)
/* Switch off an on-board WS2812 RGB LED that Draftling does not use.
 * With its data line undriven the LED latches noise as colour data and
 * lights up, so send it one all-zero GRB pixel (WS2812 timing through
 * the RMT peripheral at 10 MHz: a 0 bit is 0.3 us high + 0.9 us low)
 * and then hold the line low. The hold also keeps the LED dark
 * through deep sleep (the display backend's
 * display_deep_sleep_prepare() enables deep-sleep pad holds); it is
 * released here first because it survives the wake reset. */
static void ws2812_off(void)
{
    gpio_hold_dis((gpio_num_t)BOARD_WS2812_PIN);
    /* Line low for well over a reset time first (WS2812B: > 50 us,
     * some compatible parts such as the XL-2121RGBC-2812B want
     * > 280 us), so the frame below starts cleanly. */
    {
        gpio_config_t g = {};
        g.pin_bit_mask = 1ULL << BOARD_WS2812_PIN;
        g.mode         = GPIO_MODE_OUTPUT;
        gpio_config(&g);
        gpio_set_level((gpio_num_t)BOARD_WS2812_PIN, 0);
        esp_rom_delay_us(500);
    }

    rmt_channel_handle_t chan = NULL;
    rmt_tx_channel_config_t ccfg = {};
    ccfg.gpio_num          = (gpio_num_t)BOARD_WS2812_PIN;
    ccfg.clk_src           = RMT_CLK_SRC_DEFAULT;
    ccfg.resolution_hz     = 10 * 1000 * 1000;
    ccfg.mem_block_symbols = 64;
    ccfg.trans_queue_depth = 1;
    rmt_encoder_handle_t enc = NULL;
    rmt_bytes_encoder_config_t ecfg = {};
    ecfg.bit0.level0 = 1; ecfg.bit0.duration0 = 3;
    ecfg.bit0.level1 = 0; ecfg.bit0.duration1 = 9;
    ecfg.bit1.level0 = 1; ecfg.bit1.duration0 = 9;
    ecfg.bit1.level1 = 0; ecfg.bit1.duration1 = 3;
    ecfg.flags.msb_first = 1;

    if (rmt_new_tx_channel(&ccfg, &chan) == ESP_OK &&
        rmt_new_bytes_encoder(&ecfg, &enc) == ESP_OK &&
        rmt_enable(chan) == ESP_OK) {
        static const uint8_t off[3] = { 0, 0, 0 };
        rmt_transmit_config_t tcfg = {};
        /* Three black frames, each followed by a reset gap: one lost
         * bit would otherwise leave the LED on a random colour. */
        esp_err_t err = ESP_OK;
        for (int i = 0; i < 3 && err == ESP_OK; i++) {
            err = rmt_transmit(chan, enc, off, sizeof(off), &tcfg);
            if (err == ESP_OK) err = rmt_tx_wait_all_done(chan, 100);
            esp_rom_delay_us(500);
        }
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "WS2812 LED: off frame failed: %s", esp_err_to_name(err));
        }
        rmt_disable(chan);
    } else {
        ESP_LOGW(TAG, "WS2812 LED: RMT setup failed; LED left as is");
    }
    if (enc) rmt_del_encoder(enc);
    if (chan) rmt_del_channel(chan);

    gpio_config_t g = {};
    g.pin_bit_mask = 1ULL << BOARD_WS2812_PIN;
    g.mode         = GPIO_MODE_OUTPUT;
    gpio_config(&g);
    gpio_set_level((gpio_num_t)BOARD_WS2812_PIN, 0);
    gpio_hold_en((gpio_num_t)BOARD_WS2812_PIN);
}
#endif

/* ---- Generic wakeup-GPIO long-press handler ----
 *
 * The boot / wakeup button (WAKEUP_GPIO_NUM) is monitored for a
 * 2-second hold, on boards whose own button code does not serve it
 * (board_ops.own_wakeup_button). Holding it for 2 s clears every stored
 * BLE keyboard bond and starts a fresh scan (same action as the "Forget
 * KB" touch button on the BLE-prompt screen; lets users without touch
 * pair a replacement keyboard after moving away from the old one).
 * Boards with no button at all skip this poller entirely.
 */
#if CONFIG_DRAFTLING_WAKEUP_GPIO >= 0

#define WAKEUP_BTN_LONG_PRESS_TICKS BTN_LONG_PRESS_TICKS

static void wakeup_btn_poll_cb(void *arg)
{
    (void)arg;
    static btn_state_t st;
    bool raw_down = gpio_get_level((gpio_num_t)WAKEUP_GPIO_NUM) == 0;
    btn_event_t ev = btn_update(&st, raw_down, 2, BTN_LONG_PRESS_TICKS);
    if (ev == BTN_EV_LONG) {
        ESP_LOGI(TAG, "Wakeup button held %d ms -- forgetting all BLE bonds",
                 BTN_LONG_PRESS_MS);
        ble_keyboard_forget_all();
    }
    if (ev == BTN_EV_SHORT && board_ops.wakeup_short_press)
        board_ops.wakeup_short_press();
}

static void wakeup_btn_init(void)
{
    gpio_config_t g = {};
    g.intr_type    = GPIO_INTR_DISABLE;
    g.mode         = GPIO_MODE_INPUT;
    g.pin_bit_mask = 1ULL << WAKEUP_GPIO_NUM;
    g.pull_up_en   = GPIO_PULLUP_ENABLE;
    g.pull_down_en = GPIO_PULLDOWN_DISABLE;
    gpio_config(&g);

    btn_poll_start(wakeup_btn_poll_cb);
#if defined(CONFIG_DRAFTLING_NO_BLUETOOTH)
    ESP_LOGI(TAG, "Wakeup button poller started (GPIO%d, level now %d)",
#else
    ESP_LOGI(TAG, "Wakeup button poller started (GPIO%d, level now %d; "
                  "hold 2 s to forget all keyboards)",
#endif
             WAKEUP_GPIO_NUM,
             gpio_get_level((gpio_num_t)WAKEUP_GPIO_NUM));
}
#endif /* CONFIG_DRAFTLING_WAKEUP_GPIO >= 0 */

/* ---- Generic button long-press-to-sleep handler ----
 *
 * DRAFTLING_SLEEP_BUTTON_GPIO (Kconfig) names a GPIO that enters deep
 * sleep on a BTN_LONG_PRESS_MS hold, for boards whose sleep trigger is
 * a second physical control rather than the BOOT/wake button already
 * covered by wakeup_btn_poll_cb() above. This poller only watches for
 * the long hold and calls standby_enter_sleep() -- it does not inject
 * any key, so it coexists with whatever short-press handling the same
 * pin already gets from a board-specific poller (e.g.
 * ws_epaper397_nav_poll_cb's KB_KEY_ENTER on the Waveshare ePaper-3.97
 * Function button, physically the center press of that board's
 * Up/Function/Down rocker). Disabled (compiled out) when the Kconfig
 * value is -1, the default for every board that has not opted in. */
#if CONFIG_DRAFTLING_SLEEP_BUTTON_GPIO >= 0

#define SLEEP_BUTTON_LONG_PRESS_TICKS BTN_LONG_PRESS_TICKS

static void sleep_button_poll_cb(void *arg)
{
    (void)arg;
    static btn_state_t st;
    bool raw_down = gpio_get_level((gpio_num_t)CONFIG_DRAFTLING_SLEEP_BUTTON_GPIO) == 0;
    if (btn_update(&st, raw_down, 2, SLEEP_BUTTON_LONG_PRESS_TICKS) == BTN_EV_LONG) {
        ESP_LOGI(TAG, "Sleep button: 2 s long press -- "
                      "entering deep sleep (GPIO%d)", CONFIG_DRAFTLING_SLEEP_BUTTON_GPIO);
        standby_enter_sleep();
        /* Does not return (EPD/deep-sleep boards). */
    }
}

static void sleep_button_init(void)
{
    gpio_config_t g = {};
    g.intr_type    = GPIO_INTR_DISABLE;
    g.mode         = GPIO_MODE_INPUT;
    g.pin_bit_mask = 1ULL << CONFIG_DRAFTLING_SLEEP_BUTTON_GPIO;
    g.pull_up_en   = GPIO_PULLUP_ENABLE;
    g.pull_down_en = GPIO_PULLDOWN_DISABLE;
    gpio_config(&g);

    btn_poll_start(sleep_button_poll_cb);
    ESP_LOGI(TAG, "Sleep-button long-press poller started (GPIO%d, "
                  "hold 2 s to enter deep sleep)",
             CONFIG_DRAFTLING_SLEEP_BUTTON_GPIO);
}
#endif /* CONFIG_DRAFTLING_SLEEP_BUTTON_GPIO >= 0 */

#if defined(CONFIG_DRAFTLING_LIGHT_SLEEP)
/* ---- Automatic light sleep ----
 *
 * The chip sleeps whenever every task waits for at least
 * CONFIG_FREERTOS_IDLE_TIME_BEFORE_SLEEP ticks; the Bluetooth controller
 * wakes it for the keyboard's connection events. It stays awake while a
 * computer is connected to the USB port
 * (CONFIG_USJ_NO_AUTO_LS_ON_CONNECTION), while TinyUSB owns the port
 * (usb_msc.cpp, kermit_port.c) and while WiFi is on. */
static esp_pm_lock_handle_t s_wifi_awake_lock = NULL;

static void light_sleep_wifi_event(void *arg, esp_event_base_t base,
                                   int32_t id, void *data)
{
    (void)arg; (void)base; (void)data;
    if (id == WIFI_EVENT_STA_START || id == WIFI_EVENT_AP_START)
        esp_pm_lock_acquire(s_wifi_awake_lock);
    else if (id == WIFI_EVENT_STA_STOP || id == WIFI_EVENT_AP_STOP)
        esp_pm_lock_release(s_wifi_awake_lock);
}

/* ESP-IDF isolates every pin during light sleep. Keep them all as they
 * are instead: the control lines of the panel, the card and the power
 * switches would float, and the buttons would lose their pull-ups. Only
 * the flash and PSRAM pins stay with ESP-IDF; at the start of app_main()
 * no driver has reserved others yet. */
static void light_sleep_keep_pins(void)
{
    for (int pin = 0; pin < GPIO_NUM_MAX; pin++) {
        if (!GPIO_IS_VALID_GPIO(pin) || esp_gpio_is_reserved(BIT64(pin))) continue;
#if CONFIG_IDF_TARGET_ESP32S3 && CONFIG_SPIRAM_MODE_OCT
        if (pin >= 33 && pin <= 37) continue;   /* octal PSRAM D4-D7, DQS */
#endif
        gpio_sleep_sel_dis((gpio_num_t)pin);
    }
}

#if defined(CONFIG_DRAFTLING_NATIVE_USB_PORT)
/* ESP-IDF turns the USB pads off for every sleep, so a computer plugged
 * in meanwhile cannot find the device: this keeps the chip awake long
 * enough for it, and the connection then holds its own lock. Called when
 * any button is pressed (btn_update()). */
void light_sleep_pause_for_usb(void)
{
    static esp_pm_lock_handle_t lock = NULL;
    static esp_timer_handle_t timer = NULL;
    if (!timer) {
        if (!lock && esp_pm_lock_create(ESP_PM_NO_LIGHT_SLEEP, 0, "usb_wait",
                                        &lock) != ESP_OK) return;
        esp_timer_create_args_t targs = {};
        targs.callback = [](void *) { esp_pm_lock_release(lock); };
        targs.name     = "usb_wait";
        if (esp_timer_create(&targs, &timer) != ESP_OK) return;
    }
    if (esp_timer_is_active(timer)) return;
    esp_pm_lock_acquire(lock);
    esp_timer_start_once(timer, 10 * 1000 * 1000);
}
#endif

/* At the end of app_main(), when the drivers have set up their pins. */
static void light_sleep_start(void)
{
    esp_err_t err = esp_pm_lock_create(ESP_PM_NO_LIGHT_SLEEP, 0, "wifi_on",
                                       &s_wifi_awake_lock);
    if (err == ESP_OK) {
        /* wifi_manager creates the loop only when WiFi is first used. */
        err = esp_event_loop_create_default();
        if (err == ESP_ERR_INVALID_STATE) err = ESP_OK;   /* exists */
    }
    if (err == ESP_OK)
        err = esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID,
                                         light_sleep_wifi_event, NULL);
    if (err == ESP_OK) {
        esp_pm_config_t pm = {};
        pm.max_freq_mhz       = CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ;
        pm.min_freq_mhz       = CONFIG_DRAFTLING_CPU_MIN_FREQ_MHZ;
        pm.light_sleep_enable = true;
        err = esp_pm_configure(&pm);
    }
    if (err != ESP_OK)
        ESP_LOGW(TAG, "Light sleep not enabled: %s", esp_err_to_name(err));
    else
        ESP_LOGI(TAG, "Automatic light sleep enabled");
}
#endif

extern "C" void app_main(void)
{
    if (board_ops.early_init) board_ops.early_init();
#if defined(CONFIG_DRAFTLING_LIGHT_SLEEP)
    light_sleep_keep_pins();
#endif

    ESP_LOGI(TAG, "Draftling - %s", BOARD_NAME);

    /* Boot diagnostics: reset reason + wake-up cause.
     *
     * Logged as the very first thing in app_main so a "screen comes
     * back on right after sleep" symptom can be triaged from a
     * single boot line:
     *   ESP_RST_DEEPSLEEP + EXT0  -> wake source fired immediately on
     *                                entry (e.g. BOOT held, or pull-
     *                                up not yet settled when EXT0 was
     *                                armed).
     *   ESP_RST_PANIC             -> something in pre_sleep_t5_deinit
     *                                aborted; the panic backtrace
     *                                will be in the lines above.
     *   ESP_RST_BROWNOUT          -> rail dipped below the BOD
     *                                threshold during sleep entry
     *                                (most likely candidate: EPD
     *                                rail collapse during
     *                                epd_poweroff on a tired cell).
     *   ESP_RST_INT_WDT/TASK_WDT  -> a watchdog tripped while we
     *                                were holding off in
     *                                pre_sleep_t5_deinit.
     *   ESP_RST_POWERON           -> genuine cold boot (USB plug,
     *                                latch released, full battery
     *                                disconnect). Wake cause will
     *                                read UNDEFINED. */
    {
        esp_reset_reason_t        rst  = esp_reset_reason();
        uint32_t           wake = esp_sleep_get_wakeup_causes();
        ESP_LOGI(TAG, "Boot: reset_reason=%d wakeup_causes=0x%" PRIx32,
                 (int)rst, wake);
    }

    /* Initialize NVS - required for WiFi and BT */
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

#if CONFIG_PM_ENABLE
    /* Dynamic frequency scaling, on targets whose sdkconfig.defaults
     * enable power management (all but the ESP32-P4): the CPU runs at
     * full speed while there is work and drops to
     * DRAFTLING_CPU_MIN_FREQ_MHZ when idle. The floor is not the
     * crystal's frequency, so the peripherals' clocks stay the same.
     * Automatic light sleep, on boards that have it, only starts at the
     * end of app_main(). */
    {
        esp_pm_config_t pm = {};
        pm.max_freq_mhz       = CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ;
        pm.min_freq_mhz       = CONFIG_DRAFTLING_CPU_MIN_FREQ_MHZ;
        pm.light_sleep_enable = false;
        esp_err_t pm_err = esp_pm_configure(&pm);
        if (pm_err != ESP_OK) {
            ESP_LOGW(TAG, "esp_pm_configure failed: %s", esp_err_to_name(pm_err));
        } else {
            ESP_LOGI(TAG, "CPU frequency scaling: %d-%d MHz",
                     pm.min_freq_mhz, pm.max_freq_mhz);
        }
    }
#endif

    /* Load the user-adjustable panel margins (Settings -> Screen
     * margins; zero on a fresh install) before anything below derives
     * DISPLAY_LOGICAL_WIDTH/HEIGHT from them -- the LVGL display
     * resolution, the touchscreen's logical_width/height, and (on
     * backends that need it) the display backend's own framebuffer
     * write offset all read display_margin_*() exactly once, here at
     * boot. */
    display_margins_init();

    /* Load the user-selected display orientation (Settings -> Display
     * orientation; landscape on a fresh install) before anything below
     * derives DISPLAY_ROTATE_EFFECTIVE from it. Portrait adds another
     * 90 degrees on top of the board's build-time base rotation, so
     * the LVGL rotation angle, the editor's SCR_W / SCR_H, and the
     * split-screen axis all have to see the same value for the session. */
    display_orientation_init();

    /* Load the user-selected "Display upside down" flag (Settings ->
     * Display upside down; off on a fresh install) before anything
     * below derives DISPLAY_ROTATE_EFFECTIVE from it. It adds a
     * further 180 degrees on top of whatever display_orientation_init()
     * above just produced. */
    display_flip_init();

    /* Load the "2x scale" setting (Settings -> 2x scale; off on a fresh
     * install) before the LVGL canvas and the touchscreen frame are
     * sized from DISPLAY_SCALE below. */
    display_scale_init();

#if CONFIG_DRAFTLING_DISPLAY_FAST_REFRESH_OPTION
    /* Load the e-paper refresh method (Settings -> Display -> Refresh;
     * standard on a fresh install) before display_init() reads it. */
    display_refresh_mode_init();
#endif

    /* Load the display type (boards with several display modules the
     * firmware cannot tell apart, CONFIG_DRAFTLING_DISPLAY_SWITCHABLE;
     * Ctrl+Alt+D changes it) before display_init() reads it. */
    display_type_init();

#if defined(BOARD_WS2812_PIN)
    ws2812_off();
#endif

#if defined(CONFIG_DRAFTLING_HAS_POWER_LATCH)
    /* Close the hardware power latch first thing after NVS so the
     * battery rail stays alive when the user releases the boot-time
     * PWR button press. power_init() also arms a polling timer that
     * watches the PWR button for a long-press (= power off). The
     * pre-off callback is wired up after the editor is created so
     * the long-press save can flush dirty document state. */
    ESP_LOGI(TAG, "Initializing power latch...");
    {
        power_config_t pcfg = {};
        pcfg.pwr_button_gpio = PWR_BUTTON_GPIO;
        pcfg.i2c_sda         = PWR_I2C_SDA_PIN;
        pcfg.i2c_scl         = PWR_I2C_SCL_PIN;
        pcfg.tca9554_addr    = PWR_TCA9554_ADDR;
        pcfg.latch_bit       = PWR_TCA9554_LATCH_BIT;
        power_init(&pcfg);
    }
#endif

    /* Initialize display */
    ESP_LOGI(TAG, "Initializing display...");
    if (board_ops.power_on) board_ops.power_on();

    /* The I2C bus several on-board chips share, created below on the
     * boards that have one; NULL elsewhere. */
    [[maybe_unused]] i2c_master_bus_handle_t shared_i2c_bus = NULL;
#if defined(CONFIG_DRAFTLING_DISPLAY_EPDIY) || defined(CONFIG_DRAFTLING_DISPLAY_H752_EPD) || \
    defined(CONFIG_DRAFTLING_DISPLAY_XTEINK_EPD) || defined(CONFIG_DRAFTLING_HAS_CH422G) || \
    defined(CONFIG_DRAFTLING_DISPLAY_WS_EPD397) || defined(CONFIG_DRAFTLING_DISPLAY_M5_PAPERMONO) || \
    defined(CONFIG_DRAFTLING_HAS_PCA9557) || defined(CONFIG_DRAFTLING_HAS_WS_IOEXT)
    /* The LilyGO T5 E-Paper S3 Pro / Pro Lite shares its on-board
     * I2C bus between epdiy (TPS65185 EPD power IC + PCA9535 IO
     * expander), the GT911 capacitive touch controller and the
     * BQ27220 battery fuel gauge (battery_init_bq27220 further
     * below). The Waveshare ESP32-S3-Touch-LCD-7 similarly shares its
     * I2C bus between the CH422G IO-expander and the GT911 touch
     * controller. All consumers use driver-NG (driver/i2c_master.h),
     * and ESP-IDF only allows one i2c_new_master_bus() per port. We
     * therefore create the bus here, ahead of any consumer, and hand
     * the handle to each: display_set_shared_i2c_bus() before
     * display_init() (epdiy routes through epd_init_with_config() +
     * EpdInitConfig.i2c.bus_handle; the Waveshare ESP32-S3-ePaper-3.97
     * backend uses the same hook to enable its AXP2101 PMIC's ALDO3
     * rail, which powers the e-paper panel itself, before any SPI
     * traffic reaches it -- see display_ws_epd397.cpp), battery_init_bq27220()
     * right after, the board's i2c_ready hook (IO expanders, power-
     * management chips), and
     * touchscreen_config_t.i2c_bus before touchscreen_init() further
     * below. This is the resolution for the legacy/driver-NG conflict
     * that previously forced touch off on the epdiy boards; see
     * components/display/idf_component.yml for why epdiy is pinned to
     * a git commit. */
    {
        i2c_master_bus_config_t bus_cfg = {};
        bus_cfg.i2c_port          = 0;
        bus_cfg.sda_io_num        = (gpio_num_t)I2C_SDA_PIN;
        bus_cfg.scl_io_num        = (gpio_num_t)I2C_SCL_PIN;
        bus_cfg.clk_source        = I2C_CLK_SRC_DEFAULT;
        bus_cfg.glitch_ignore_cnt = 7;
        bus_cfg.flags.enable_internal_pullup = true;
        esp_err_t bus_err = i2c_new_master_bus(&bus_cfg, &shared_i2c_bus);
        if (bus_err != ESP_OK) {
            ESP_LOGE(TAG, "Shared I2C bus init failed: %s -- "
                          "falling back to per-component buses (touch "
                          "will be disabled to avoid conflict)",
                     esp_err_to_name(bus_err));
            shared_i2c_bus = NULL;
        } else {
            ESP_LOGI(TAG, "Shared I2C bus created (port 0, SDA=%d SCL=%d)",
                     I2C_SDA_PIN, I2C_SCL_PIN);
        }
    }
    display_set_shared_i2c_bus(shared_i2c_bus);
    if (board_ops.i2c_ready) board_ops.i2c_ready(shared_i2c_bus);
#endif

    if (board_ops.before_display) board_ops.before_display();
#if defined(CONFIG_DRAFTLING_DISPLAY_RLCD)
#if defined(CONFIG_DRAFTLING_DISPLAY_DUAL)
    display_set_second_cs(RLCD_CS2_PIN);
#if defined(RLCD_TE_PIN) && defined(RLCD_TE2_PIN)
    display_set_te_pins(RLCD_TE_PIN, RLCD_TE2_PIN);
#endif
#endif
    display_init(RLCD_MOSI_PIN, RLCD_SCK_PIN, RLCD_DC_PIN,
                 RLCD_CS_PIN, RLCD_RST_PIN, -1,
                 DISPLAY_WIDTH, DISPLAY_HEIGHT);
#elif defined(CONFIG_DRAFTLING_DISPLAY_EPDIY)
    /* vroland/epdiy backend. Owns all panel GPIOs via its board
     * definition (epdiy's built-in epd_board_v7 on the LilyGO T5
     * E-Paper S3 Pro / Pro Lite, the in-tree epd_board_papers3 on
     * the M5Stack PaperS3). Pin parameters are ignored. */
    display_init(-1, -1, -1, -1, -1, -1, DISPLAY_WIDTH, DISPLAY_HEIGHT);
#elif defined(CONFIG_DRAFTLING_DISPLAY_H752_EPD) || defined(CONFIG_DRAFTLING_DISPLAY_T5_47_EPD)
    /* Shift-register EPD47 backend (original LilyGO H752, LilyGO T5
     * 4.7" ESP32-S3). Owns all panel GPIOs through the vendored
     * FastEPD panel definition. Pin parameters are ignored. */
    display_init(-1, -1, -1, -1, -1, -1, DISPLAY_WIDTH, DISPLAY_HEIGHT);
#elif defined(CONFIG_DRAFTLING_DISPLAY_XTEINK_EPD)
    /* Xteink X4 Pro / X4 Classic SPI e-paper backend. Owns all panel
     * GPIOs internally (the pin set is picked at build time on the
     * model symbol -- see components/display/display_xteink_epd.cpp)
     * and auto-detects which of three possible controllers (SSD1677,
     * UC8179, UC8279) the panel is wired to. Pin parameters are
     * ignored. */
    display_init(-1, -1, -1, -1, -1, -1, DISPLAY_WIDTH, DISPLAY_HEIGHT);
#elif defined(CONFIG_DRAFTLING_DISPLAY_MIPI_DSI)
    /* M5Stack Tab5 MIPI-DSI panel. All panel GPIOs, the MIPI-DSI
     * PHY LDO, the I/O expander wiring and the LEDC backlight
     * channel are owned by the espressif/m5stack_tab5 BSP, which
     * also auto-detects board v1 (ILI9881C + GT911) vs board v2
     * (ST7123 + ST7123). display_init's pin parameters are ignored
     * by this backend. */
    display_init(-1, -1, -1, -1, -1, -1, DISPLAY_WIDTH, DISPLAY_HEIGHT);
#elif defined(CONFIG_DRAFTLING_DISPLAY_RGB)
    /* Parallel RGB565 color LCD (Sunton ESP32-8048S0xx, Waveshare
     * Touch-LCD-7 / LCD-3.16). All panel data / control / backlight
     * GPIOs are owned by the RGB backend
     * (components/display/display_rgb.cpp); pin parameters are
     * ignored, only width/height are used. On the LCD-3.16 this also
     * sends the ST7701 init sequence and then releases the shared
     * BOOT / SD pins, so it must stay ahead of the SD mount and the
     * BOOT-button poller. */
    display_init(-1, -1, -1, -1, -1, -1, DISPLAY_WIDTH, DISPLAY_HEIGHT);
#elif defined(CONFIG_DRAFTLING_DISPLAY_ILI9341) || defined(CONFIG_DRAFTLING_DISPLAY_ST7796) || \
      defined(CONFIG_DRAFTLING_DISPLAY_ST7365) || defined(CONFIG_DRAFTLING_DISPLAY_ST7789)
    /* Freenove FNK0104A/B (ILI9341) / FNK0104S (ST7796) / Viewe
     * UEDX24320028E-WB-A + UEED035HV (ST7365) / MicroJournal Rev 5
     * (ILI9341 or ST7789, detected at boot) / NiceMCU-C5E-DEV_2.8IPS (ST7789,
     * over PARLIO). Shared 4-wire SPI TFT backend; the panel wiring
     * comes from the board header. display_init()'s pin parameters are
     * ignored. */
    {
        display_spi_tft_config_t tft = {};
        tft.mosi         = LCD_MOSI_PIN;
        tft.miso         = LCD_MISO_PIN;
        tft.sck          = LCD_SCK_PIN;
        tft.cs           = LCD_CS_PIN;
        tft.dc           = LCD_DC_PIN;
        tft.rst          = LCD_RST_PIN;
        tft.bl           = LCD_BL_PIN;
        tft.im0          = LCD_IM0_PIN;
        tft.im1          = LCD_IM1_PIN;
        tft.spi_clock_hz = LCD_SPI_CLOCK_HZ;
        tft.bl_pwm_hz    = LCD_BL_PWM_HZ;
#ifdef LCD_SHARED_BUS_CS_PIN
        tft.shared_cs    = LCD_SHARED_BUS_CS_PIN;
#else
        tft.shared_cs    = -1;
#endif
        display_spi_tft_config(&tft);
    }
    display_init(-1, -1, -1, -1, -1, -1, DISPLAY_WIDTH, DISPLAY_HEIGHT);
#elif defined(CONFIG_DRAFTLING_DISPLAY_ST77922)
    /* Freenove FNK0104N. ST77922 QSPI color LCD; all panel GPIOs are
     * hard-coded in display_st77922.cpp. Works in the panel's native
     * portrait frame; the LVGL port rotates it landscape. Pin
     * parameters are ignored. */
    display_init(-1, -1, -1, -1, -1, -1, DISPLAY_WIDTH, DISPLAY_HEIGHT);
#elif defined(CONFIG_DRAFTLING_DISPLAY_NV3041A)
    /* Guition JC4827W543C. NV3041A QSPI color LCD, native 480x272
     * landscape; pins come from the board header. Pin parameters of
     * display_init() are ignored. */
    {
        display_nv3041a_config_t nv = {};
        nv.cs           = LCD_QSPI_CS_PIN;
        nv.sck          = LCD_QSPI_SCK_PIN;
        nv.d0           = LCD_QSPI_D0_PIN;
        nv.d1           = LCD_QSPI_D1_PIN;
        nv.d2           = LCD_QSPI_D2_PIN;
        nv.d3           = LCD_QSPI_D3_PIN;
        nv.bl           = LCD_BL_PIN;
        nv.spi_clock_hz = LCD_SPI_CLOCK_HZ;
        nv.bl_pwm_hz    = LCD_BL_PWM_HZ;
        display_nv3041a_config(&nv);
    }
    display_init(-1, -1, -1, -1, -1, -1, DISPLAY_WIDTH, DISPLAY_HEIGHT);
#elif defined(CONFIG_DRAFTLING_DISPLAY_SSD1683)
    /* Elecrow CrowPanel 5.79in E-Paper HMI. Dual-SSD1683 SPI panel;
     * all panel GPIOs and the panel power-enable pin are hard-coded
     * inside display_ssd1683.cpp since this backend is used by
     * exactly one board. Pin parameters are ignored. */
    display_init(-1, -1, -1, -1, -1, -1, DISPLAY_WIDTH, DISPLAY_HEIGHT);
#elif defined(CONFIG_DRAFTLING_DISPLAY_WS_EPD397)
    /* Waveshare ESP32-S3-ePaper-3.97 SPI e-paper backend. Owns all
     * panel GPIOs internally (see display_ws_epd397.cpp); a single
     * SSD1677-family controller, no manufacturing-run detection
     * needed. Pin parameters are ignored. The AXP2101 ALDO3 panel
     * rail was already enabled above via display_set_shared_i2c_bus(). */
    display_init(-1, -1, -1, -1, -1, -1, DISPLAY_WIDTH, DISPLAY_HEIGHT);
#elif defined(CONFIG_DRAFTLING_DISPLAY_M5_PAPERMONO)
    /* M5Stack PaperMono SPI e-paper backend. Owns all panel GPIOs
     * internally (see display_m5_papermono.cpp); the panel supply and
     * reset were handled through the M5IOE1 above. Pin parameters
     * are ignored. */
    display_init(-1, -1, -1, -1, -1, -1, DISPLAY_WIDTH, DISPLAY_HEIGHT);
#elif defined(CONFIG_DRAFTLING_DISPLAY_SSD1677_SPI)
    /* Generic SSD1677 SPI e-paper backend (OnePage Reader); pins come
     * from the board header. This call also stands up the SPI bus the
     * MicroSD card below shares with the panel. */
    {
        display_ssd1677_spi_config_t ec = {};
        ec.spi_host     = EPD_SPI_HOST;
        ec.sclk         = EPD_SCLK_PIN;
        ec.mosi         = EPD_MOSI_PIN;
        ec.miso         = EPD_MISO_PIN;
        ec.cs           = EPD_CS_PIN;
        ec.dc           = EPD_DC_PIN;
        ec.rst          = EPD_RST_PIN;
        ec.busy         = EPD_BUSY_PIN;
        ec.spi_clock_hz = EPD_SPI_CLOCK_HZ;
        ec.rst_low_ms    = EPD_RST_LOW_MS;
        ec.rst_settle_ms = EPD_RST_SETTLE_MS;
        display_ssd1677_spi_config(&ec);
    }
    display_init(-1, -1, -1, -1, -1, -1, DISPLAY_WIDTH, DISPLAY_HEIGHT);
#elif defined(CONFIG_DRAFTLING_DISPLAY_SEEED_E1001)
    /* 7.5" 800x480 UC8179 e-paper: Seeed Studio reTerminal E1001,
     * TRMNL 7.5" (OG) DIY Kit and the Draftek experiments (#001: the
     * Waveshare 7.5" e-Paper HAT V2; #002: a 5.83" 648x480 panel), pins
     * and size from the board header. */
    {
        display_uc8179_config_t uc = {};
        uc.sclk     = EPD_SCK_PIN;
        uc.mosi     = EPD_MOSI_PIN;
        uc.miso     = EPD_MISO_PIN;
        uc.cs       = EPD_CS_PIN;
        uc.dc       = EPD_DC_PIN;
        uc.rst      = EPD_RST_PIN;
        uc.busy     = EPD_BUSY_PIN;
#if defined(EPD_POWER_EN_PIN)
        uc.power_en = EPD_POWER_EN_PIN;
#else
        uc.power_en = -1;
#endif
        uc.sd_cs    = SD_SPI_CS_PIN;
        uc.sd_en    = SD_EN_PIN;
#if defined(EPD_PANEL_WIDTH)
        uc.width    = EPD_PANEL_WIDTH;
        uc.height   = EPD_PANEL_HEIGHT;
#endif
        display_uc8179_config(&uc);
    }
    display_init(-1, -1, -1, -1, -1, -1, DISPLAY_WIDTH, DISPLAY_HEIGHT);
#elif defined(CONFIG_DRAFTLING_DISPLAY_ST7586)
    /* ST7586S grey LCD (Draftek experiment #003), pins and voltages
     * from the board header. */
    {
        display_st7586_config_t lcd = {};
        lcd.sclk         = LCD_SCK_PIN;
        lcd.mosi         = LCD_MOSI_PIN;
        lcd.cs           = LCD_CS_PIN;
        lcd.dc           = LCD_DC_PIN;
        lcd.rst          = LCD_RST_PIN;
        lcd.bl           = LCD_BL_PIN;
        lcd.spi_clock_hz = LCD_SPI_CLOCK_HZ;
        lcd.bl_pwm_hz    = LCD_BL_PWM_HZ;
        lcd.vop          = LCD_VOP;
        lcd.bias         = LCD_BIAS;
        display_st7586_config(&lcd);
    }
    display_init(-1, -1, -1, -1, -1, -1, DISPLAY_WIDTH, DISPLAY_HEIGHT);
#elif defined(CONFIG_DRAFTLING_DISPLAY_SPI2HDMI)
    /* SPI2HDMI module (Draftek experiment #006), pins from the board
     * header. This also sets the panel size (DISPLAY_WIDTH / HEIGHT) of
     * the chosen resolution, the display type. */
    {
        display_spi2hdmi_config_t hdmi = {};
        hdmi.sclk         = HDMI_SCK_PIN;
        hdmi.cs           = HDMI_CS_PIN;
        hdmi.rst          = HDMI_RST_PIN;
        hdmi.io[0]        = HDMI_IO0_PIN;
        hdmi.io[1]        = HDMI_IO1_PIN;
        hdmi.io[2]        = HDMI_IO2_PIN;
        hdmi.io[3]        = HDMI_IO3_PIN;
        hdmi.te           = HDMI_TE_PIN;
        hdmi.spi_clock_hz = HDMI_SPI_CLOCK_HZ;
        display_spi2hdmi_config(&hdmi);
    }
    display_init(-1, -1, -1, -1, -1, -1, DISPLAY_WIDTH, DISPLAY_HEIGHT);
#elif defined(CONFIG_DRAFTLING_DISPLAY_SSD2683) || defined(CONFIG_DRAFTLING_DISPLAY_SSD2677)
    display_init(EPD_MOSI_PIN, EPD_SCK_PIN, EPD_DC_PIN, EPD_CS_PIN,
                 EPD_RST_PIN, EPD_BUSY_PIN, DISPLAY_WIDTH, DISPLAY_HEIGHT);
#elif defined(CONFIG_DRAFTLING_DISPLAY_RETERMINAL_STICKY)
    /* Seeed reTerminal Sticky SPI e-paper backend. Owns all panel
     * GPIOs internally (see display_reterminal_sticky.cpp), including
     * its own plain-GPIO panel power-enable pin (no PMIC on this
     * board, unlike the Waveshare ESP32-S3-ePaper-3.97 above). Pin
     * parameters are ignored. This call also stands up the SPI2_HOST
     * bus that the MicroSD card below shares with the panel. */
    display_init(-1, -1, -1, -1, -1, -1, DISPLAY_WIDTH, DISPLAY_HEIGHT);
#elif defined(CONFIG_DRAFTLING_DISPLAY_AXS15231B)
    /* AXS15231B QSPI color LCD. Needs 9 GPIOs (CS/SCK/D0..D3/RST/TE/BL),
     * which do not fit in display_init()'s 6 pin slots, so the backend
     * exposes a dedicated struct-based init. */
    {
        display_axs15231b_config_t cfg = {};
        cfg.cs     = LCD_QSPI_CS_PIN;
        cfg.sck    = LCD_QSPI_SCK_PIN;
        cfg.d0     = LCD_QSPI_D0_PIN;
        cfg.d1     = LCD_QSPI_D1_PIN;
        cfg.d2     = LCD_QSPI_D2_PIN;
        cfg.d3     = LCD_QSPI_D3_PIN;
        cfg.rst    = LCD_RST_PIN;
        cfg.te     = LCD_TE_PIN;
        cfg.bl     = LCD_BL_PIN;
        cfg.width  = DISPLAY_WIDTH;
        cfg.height = DISPLAY_HEIGHT;
        /* Both from the board header. */
        cfg.swap_xy          = (LCD_SWAP_XY != 0);
        cfg.skip_vendor_init = (LCD_SKIP_VENDOR_INIT != 0);
        cfg.bl_deep_sleep_cut = LCD_BL_DEEP_SLEEP_CUT_PIN;
        cfg.bl_active_low     = (LCD_BL_ACTIVE_LOW != 0);
        display_axs15231b_init(&cfg);
    }
#endif
    if (board_ops.after_display) board_ops.after_display();

    /* Initialize LVGL.
     *
     * LVGL renders 1:1 at the panel resolution; DISPLAY_LOGICAL_WIDTH /
     * DISPLAY_LOGICAL_HEIGHT are aliases of the physical panel size
     * (before rotation -- LVGL swaps them internally for a 90/270
     * angle). (High-density boards no longer upscale the framebuffer;
     * they use a larger font instead -- see
     * CONFIG_DRAFTLING_DISPLAY_HIDPI.)
     *
     * DISPLAY_ROTATE_EFFECTIVE folds in the "Display orientation"
     * setting: portrait = the board's base rotation + 90.
     * DISPLAY_SCALE is the "2x scale" setting: with it on, LVGL renders
     * a half-size canvas that the port draws 2x2 per pixel. */
    ESP_LOGI(TAG, "Initializing LVGL...");
    draftling_lvgl_port_init(DISPLAY_LOGICAL_WIDTH, DISPLAY_LOGICAL_HEIGHT,
                             DISPLAY_ROTATE_EFFECTIVE, DISPLAY_SCALE);

    /* Initialize battery voltage monitor before the UI so the editor
     * status bar can show the battery level immediately. battery_init
     * is a no-op when BATT_ADC_PIN is < 0 (HAT case). */
    ESP_LOGI(TAG, "Initializing battery monitor...");
    if (board_ops.battery_init) {
        if (board_ops.battery_init() != 0) {
            ESP_LOGW(TAG, "Battery monitor init failed; battery indicator disabled");
        }
    } else {
#if defined(CONFIG_DRAFTLING_BATTERY_BQ27220)
        /* LilyGO T5 E-Paper S3 Pro / Pro Lite: BQ27220YZFR fuel gauge
         * lives on the same I2C bus we already created above for epdiy
         * + GT911. The ADC backend has no pin (BATT_ADC_PIN == -1) on
         * these boards; battery_init() would early-return, so we drive
         * the BQ27220 backend directly. */
        if (battery_init_bq27220(shared_i2c_bus) != 0) {
            ESP_LOGW(TAG, "BQ27220 fuel gauge init failed; "
                          "falling back to ADC backend");
            battery_init(BATT_ADC_PIN, BATT_EN_PIN, BATT_DIVIDER);
        }
#elif defined(CONFIG_DRAFTLING_BATTERY_CW2017)
        /* Xteink X4 Pro / X4 Classic: CW2017 fuel gauge on the shared I2C
         * bus created above (which also carries the GT911 touch controller
         * on the X4 Pro). No charger IC on this bus, so
         * battery_read_charging() always reports "unknown" for this
         * backend. */
        if (battery_init_cw2017(shared_i2c_bus) != 0) {
            ESP_LOGW(TAG, "CW2017 fuel gauge init failed; battery indicator disabled");
        }
#elif defined(CONFIG_DRAFTLING_BATTERY_AXP2101)
        /* Waveshare ESP32-S3-ePaper-3.97: AXP2101 PMIC on the shared I2C
         * bus created above. This is the same chip whose ALDO3 rail was
         * already enabled (via battery_axp2101_enable_display_rail(),
         * called from display_set_shared_i2c_bus()) before display_init()
         * -- this call reuses that same cached I2C device handle and sets
         * up battery-voltage/percent/charging reporting on top of it. */
        if (battery_init_axp2101(shared_i2c_bus) != 0) {
            ESP_LOGW(TAG, "AXP2101 init failed; battery indicator disabled");
        }
#elif defined(CONFIG_DRAFTLING_BATTERY_M5PM1)
        /* M5Stack PaperMono: already brought up before display_init()
         * (the chip also gates the board's power rails); a second call is
         * a no-op that just reports whether it succeeded. */
        if (battery_init_m5pm1(shared_i2c_bus) != 0) {
            ESP_LOGW(TAG, "M5PM1 init failed; battery indicator disabled");
        }
#else
        battery_init(BATT_ADC_PIN, BATT_EN_PIN, BATT_DIVIDER);
#endif
    }
#if defined(USB_DET_PIN)
    /* "Charging" glyph while USB powers the board (active LOW). */
    battery_set_usb_detect_gpio(USB_DET_PIN, 0);
#endif

#if defined(CONFIG_DRAFTLING_CHARGER_BQ25896)
    /* LilyGO T5 E-Paper S3 Pro / Pro Lite: the on-board BQ25896
     * charger powers up with USB-SDP-class settings (500 mA IINLIM,
     * AUTO_DPDM re-detecting on every plug-in, 40 s I2C watchdog
     * that reverts host writes) and would otherwise charge the cell
     * at ~500 mA regardless of the wall adapter rating. Lift the
     * input current limit, raise the fast-charge current and
     * disable the watchdog so the settings persist. Uses the same
     * shared I2C bus as the BQ27220 fuel gauge (chip at 0x6B). */
    if (battery_init_bq25896(shared_i2c_bus) != 0) {
        ESP_LOGW(TAG, "BQ25896 charger init failed; "
                      "device will charge at reduced rate");
    }
#endif

#if defined(CONFIG_DRAFTLING_DEBUG_POWER)
    /* Boot-time fuel-gauge dump + (if this boot was a wake from
     * deep sleep) drain-rate estimate vs the SOC we persisted on
     * the way into sleep. Cheap (two I2C reads + one NVS read);
     * Kconfig-gated so production builds stay quiet. */
    log_boot_power_telemetry();
#endif
#if defined(CONFIG_DRAFTLING_DEBUG_POWER) || \
    defined(CONFIG_DRAFTLING_CHARGER_WATCHDOG_REASSERT)
    /* Periodic BQ25896 maintenance task (30 s):
     *   - re-asserts ICO_EN=0 + watchdog disabled (tamper-resistance)
     *   - logs full charger status when VBUS is present (DEBUG_POWER)
     * No-op when the chip is not present (the helper API early-exits). */
    charger_maint_start();
#endif

    /* Create editor UI */
    ESP_LOGI(TAG, "Creating editor UI...");
    editor_ui_set_board_name(BOARD_NAME);
    if (draftling_lvgl_port_lock(-1)) {
        editor_ui_init();
        draftling_lvgl_port_unlock();
    }

    /* Initialize SD card */
    esp_err_t sd_ret = ESP_FAIL;
#if defined(CONFIG_DRAFTLING_STORAGE_FLASH)
    /* Documents in internal flash (board without a MicroSD slot): mount
     * the FAT partition at the card's mount point instead of probing a
     * card. A card slot the board may have is left alone. */
    ESP_LOGI(TAG, "Mounting flash document storage...");
    sd_ret = sd_card_init_flash(CONFIG_DRAFTLING_STORAGE_FLASH_PARTITION,
                                SD_MOUNT_POINT);
    if (sd_ret != ESP_OK) {
        ESP_LOGE(TAG, "Flash storage mount failed: %s", esp_err_to_name(sd_ret));
        if (draftling_lvgl_port_lock(-1)) {
            editor_ui_set_status("ERROR: internal storage not ready");
            draftling_lvgl_port_unlock();
        }
    }
#else
    ESP_LOGI(TAG, "Initializing SD card...");
#if defined(CONFIG_DRAFTLING_DISPLAY_EPDIY)
    /* Hold the LVGL port lock across the whole SD mount sequence on
     * epdiy e-paper boards (M5Stack PaperS3, LilyGO T5 E-Paper S3 Pro
     * / Pro Lite).
     *
     * When NO card is inserted, sd_card_init_spi()'s retry ladder
     * spends up to ~800 ms in its slowest attempt (1 MHz), keeping
     * core 0 busy servicing the SPI3 ISR and the sdspi command
     * timeouts. The epdiy LCD render path feeds pixel lines through
     * the ESP32-S3 LCD peripheral on a tight ~25 us-per-line schedule
     * driven by the LCD VSYNC and GDMA end-of-frame interrupts (also
     * on core 0). If an EPD flush starts while that slow probing is
     * hammering core 0, the frame timing is disrupted, the LCD state
     * machine desyncs, and both epdiy "epd_prep" feeder tasks
     * busy-spin forever at top priority -- starving IDLE0 and tripping
     * the task watchdog. The symptom appears only with no card,
     * because a present card mounts on the first 20 MHz attempt and an
     * EPD flush never overlaps a slow attempt.
     *
     * EPD flushes run from the LVGL task inside lv_timer_handler(),
     * which holds this same lock (see lvgl_port.cpp). Taking the lock
     * here lets any in-progress flush finish, then blocks new flushes
     * for the duration of the mount, making SD probing and EPD
     * refreshes mutually exclusive. (NOTE: the SPI master allocates a
     * dedicated, non-shared interrupt, so the earlier "SD mount frees
     * epdiy's shared SPI IRQ" theory does not hold; this serialization
     * is the actual fix.) */
    bool sd_lvgl_held = draftling_lvgl_port_lock(-1);
#endif
    if (board_ops.before_sd) board_ops.before_sd();
#if defined(CONFIG_DRAFTLING_SD_SDMMC)
    /* Boards with the SD slot wired to the on-chip SDMMC peripheral
     * (Waveshare RLCD-4.2). Uses 1-bit mode to keep the pin count
     * down. */
    sd_ret = sd_card_init(SD_CLK_PIN, SD_CMD_PIN, SD_D0_PIN, SD_MOUNT_POINT);
#else
    /* Every other board carries the SD card on a generic SPI bus, which
     * the display may share (SD_SPI_HOST_NUM). sd_card_init_spi()
     * returns gracefully if no card is present. */
    sd_ret = sd_card_init_spi(SD_SPI_HOST_NUM,
                              SD_SPI_MISO_PIN, SD_SPI_MOSI_PIN, SD_SPI_SCK_PIN,
                              SD_SPI_CS_PIN, SD_EN_PIN,
                              SD_MOUNT_POINT);
#endif
    if (sd_ret != ESP_OK) {
        ESP_LOGE(TAG, "SD card init failed: %s", esp_err_to_name(sd_ret));
        if (draftling_lvgl_port_lock(-1)) {
            editor_ui_set_status("ERROR: SD card not ready");
            draftling_lvgl_port_unlock();
        }
    }
#if defined(CONFIG_DRAFTLING_DISPLAY_EPDIY)
    /* Release the LVGL port lock taken before the mount sequence. The
     * pending "ERROR: SD card not ready" status (or the editor's
     * normal first refresh) is flushed by the LVGL task only now that
     * SD probing has finished, so the flush can never overlap it. */
    if (sd_lvgl_held) {
        draftling_lvgl_port_unlock();
    }
#endif
#endif /* CONFIG_DRAFTLING_STORAGE_FLASH */

    if (board_ops.after_sd) board_ops.after_sd();
    if (board_ops.radio_init) board_ops.radio_init();

    /* The board's attachable keyboard, before the USB probe so the
     * combined "is any wired keyboard present?" decision below can
     * suppress the automatic BLE scan when local input already
     * exists. */
    bool board_kbd_present = board_ops.keyboard_init && board_ops.keyboard_init();

    /* Bring up USB Host + HID keyboard driver (Tab5 USB-A, or the
     * ESP32-S3 native USB port with CONFIG_DRAFTLING_USB_HOST_NATIVE:
     * MicroJournal Rev 5 / Rev.7 and any other S3 board built so).
     * If a USB keyboard is enumerated within the probe window we
     * disable BLE so the wired keyboard is the sole input source;
     * if the user later unplugs the USB keyboard, the disconnect
     * handler in usb_kbd.cpp calls ble_keyboard_enable() and BLE
     * resumes scanning. BLE is brought up unconditionally below
     * so this hand-off works in both directions.
     */
    bool usb_kbd_present = false;
#if defined(CONFIG_DRAFTLING_HAS_USB_HOST)
    ESP_LOGI(TAG, "Starting USB host...");
    esp_err_t usb_err = board_ops.usb_host_start ? board_ops.usb_host_start() : ESP_OK;
    if (usb_err != ESP_OK) {
        ESP_LOGW(TAG, "USB host start failed: %s",
                 esp_err_to_name(usb_err));
    } else if (usb_kbd_init() == 0) {
        const int probe_ms = CONFIG_DRAFTLING_USB_KBD_PROBE_MS;
        ESP_LOGI(TAG, "Probing for USB keyboard (%d ms)...", probe_ms);
        /* Poll every 50 ms so we exit as soon as enumeration
         * completes rather than always waiting the full window. */
        for (int waited = 0; waited < probe_ms; waited += 50) {
            if (usb_kbd_is_connected()) break;
            vTaskDelay(pdMS_TO_TICKS(50));
        }
        usb_kbd_present = usb_kbd_is_connected();
    }
#endif

    /* Initialize Bluetooth keyboard.
     *
     * Without a wired keyboard BLE comes up at once and scans. When a
     * wired keyboard (USB or the Tab5 attachable keyboard) is already
     * present at boot, ble_keyboard_init_idle() leaves the BT
     * controller and Bluedroid off (on the Tab5's hosted controller:
     * up but idle); the USB disconnect handler in usb_kbd.cpp or F1 ->
     * Connectivity -> Bluetooth -> "Scan for keyboard" calls
     * ble_keyboard_enable(), which starts them and scans. */
    /* Keyboard matrix wired to GPIO pins (MicroJournal Rev.6, Rev.8):
     * pins and keymap from the board header. Like the Tab5 keyboard it
     * is always there, so the file browser comes up at once (both
     * MicroJournal boards build without Bluetooth). */
    bool matrix_kbd_present = false;
#if defined(CONFIG_DRAFTLING_HAS_MATRIX_KBD)
    {
        static const matrix_kbd_config_t kcfg = {
            KBD_ROW_PINS, KBD_COL_PINS, KBD_ROWS, KBD_COLS,
            &KBD_LAYERS[0][0],
            (uint8_t)(sizeof(KBD_LAYERS) / sizeof(KBD_LAYERS[0])),
            KBD_SHIFT_LAYER,
        };
        matrix_kbd_present = matrix_kbd_init(&kcfg) == 0;
        /* The user's keymap (keyboard.json), when chosen in Settings. */
        if (matrix_kbd_present && draftling_lvgl_port_lock(-1)) {
            editor_ui_keyboard_json_init();
            draftling_lvgl_port_unlock();
        }
    }
#endif

    bool wired_kbd_present = usb_kbd_present || board_kbd_present ||
                             matrix_kbd_present;
    if (wired_kbd_present) {
        if (usb_kbd_present) {
            ESP_LOGI(TAG, "USB keyboard detected; BLE will stay idle "
                          "until the USB keyboard is unplugged");
        } else if (matrix_kbd_present) {
            ESP_LOGI(TAG, "Built-in keyboard");
        } else {
            ESP_LOGI(TAG, "Attached keyboard detected; BLE stays idle "
                          "(connect on demand via the menu)");
        }
        /* editor_ui_init() left the "Searching for BLE keyboard..."
         * prompt screen active because at that point we did not yet
         * know whether a local keyboard would be present. Jump
         * straight to the file browser; the BLE connect callback will
         * not fire while BLE is disabled. */
        if (draftling_lvgl_port_lock(-1)) {
            editor_ui_show_file_browser();
            draftling_lvgl_port_unlock();
        }
#if defined(CONFIG_BT_ENABLED) && !defined(CONFIG_DRAFTLING_NO_BLUETOOTH)
        /* Bond list only; the radio stays off until the USB keyboard
         * is unplugged or a scan is asked for (ble_keyboard_enable()). */
        ble_keyboard_init_idle();
#endif
    } else {
#if defined(CONFIG_BT_ENABLED) && !defined(CONFIG_DRAFTLING_NO_BLUETOOTH)
        ESP_LOGI(TAG, "Initializing Bluetooth keyboard...");
        /* Now that we know we are going down the BLE path, replace
         * the neutral "Initializing..." caption editor_ui_init()
         * put on the boot screen with the actual "Searching for BLE
         * keyboard..." prompt. Doing it here (rather than in
         * editor_ui_init) keeps that message off the screen on the
         * USB-keyboard path. */
        if (draftling_lvgl_port_lock(-1)) {
            editor_ui_set_ble_prompt_text(
                "Searching for BLE keyboard...\nPlease turn on your keyboard");
            draftling_lvgl_port_unlock();
        }
        ble_keyboard_init();
#else
        ESP_LOGI(TAG, "Bluetooth disabled; waiting for USB keyboard");
        if (draftling_lvgl_port_lock(-1)) {
            editor_ui_set_ble_prompt_text("Connect a USB keyboard...");
            draftling_lvgl_port_unlock();
        }
#endif
    }

#if defined(CONFIG_DRAFTLING_TOUCHSCREEN)
    /* Initialize the touchscreen and register the LVGL pointer
     * indev. Must run after the display (LVGL needs the default
     * display) and before standby_init (standby queries the touch
     * INT GPIO when CONFIG_DRAFTLING_STANDBY_WAKE_ON_TOUCH is set).
     *
     * Touch native orientation and mirror flags come from
     * app_config.h's per-board block (TOUCH_NATIVE_W / _H /
     * TOUCH_SWAP_XY / TOUCH_MIRROR_X / TOUCH_MIRROR_Y), so this
     * code stays board-agnostic. logical_width / logical_height
     * are the panel pixel counts that LVGL itself uses (rendering is
     * 1:1, so these equal the physical panel dimensions).
     *
     * On the LilyGO T5 E-Paper S3 Pro / Pro Lite the GT911 sits on
     * the same physical I2C bus as epdiy's PCA9535 + TPS65185, and
     * ESP-IDF allows only one driver-NG i2c_new_master_bus() per
     * port. We therefore reuse the `shared_i2c_bus` handle created
     * above and hand it to the touchscreen component via
     * tcfg.i2c_bus; on every other board tcfg.i2c_bus stays NULL
     * and the component creates its own bus from sda/scl as before. */
    ESP_LOGI(TAG, "Initializing touchscreen...");
    {
        touchscreen_config_t tcfg = {};
        tcfg.sda      = I2C_SDA_PIN;
        tcfg.scl      = I2C_SCL_PIN;
        tcfg.rst      = TOUCH_RST_PIN;
        tcfg.intr     = TOUCH_INT_PIN;
        tcfg.i2c_addr = TOUCH_I2C_ADDR;
#if defined(TOUCH_I2C_ADDR_ALT)
        tcfg.i2c_addr_alt = TOUCH_I2C_ADDR_ALT;
#endif
        tcfg.i2c_port = 0;
        tcfg.i2c_hz   = 400000;
        tcfg.native_width   = TOUCH_NATIVE_W;
        tcfg.native_height  = TOUCH_NATIVE_H;
        /* All boards (including the Tab5 BSP-delegated path) feed
         * LVGL indev coordinates in the *pre-rotation* logical pixel
         * frame -- i.e. (DISPLAY_LOGICAL_WIDTH, DISPLAY_LOGICAL_HEIGHT),
         * the same dimensions handed to lv_display_create() in
         * draftling_lvgl_port_init().
         *
         * LVGL v9.2 itself applies the display rotation to indev
         * points inside indev_pointer_proc() (using disp->hor_res /
         * disp->ver_res, which stay at their unrotated values even
         * after lv_display_set_rotation()). If we also rotated the
         * touch coords in native_to_logical(), the two transforms
         * would stack and the cursor would land at the wrong spot
         * (a middle tap on Tab5 -- DISPLAY_ROTATE=270 -- would map
         * to roughly 1/4 down from the top instead of the centre).
         * Pass user_rotate_deg=0 so the rotation happens exactly
         * once, inside LVGL. */
        /* With the 2x scale on, the LVGL canvas is half the panel in
         * each direction, so touch points are reported in that frame. */
        tcfg.logical_width  = DISPLAY_LOGICAL_WIDTH  / DISPLAY_SCALE;
        tcfg.logical_height = DISPLAY_LOGICAL_HEIGHT / DISPLAY_SCALE;
        tcfg.swap_xy  = TOUCH_SWAP_XY  ? true : false;
        tcfg.mirror_x = TOUCH_MIRROR_X ? true : false;
        tcfg.mirror_y = TOUCH_MIRROR_Y ? true : false;
        tcfg.user_rotate_deg = 0;
        tcfg.i2c_bus = (void *)shared_i2c_bus;
        if (board_ops.touch_config) board_ops.touch_config(&tcfg);
        touchscreen_init(&tcfg);
    }
#endif

    /* WiFi is lazy-initialized on first wifi_manager_connect() call.
     * On boards with a tight internal heap (e.g. M5Stack PaperS3,
     * ~138 KB free) eagerly calling esp_wifi_init() here fails with
     * ESP_ERR_NO_MEM because the WiFi static RX/TX buffers (DMA-
     * capable, must live in internal RAM) cannot fit alongside the
     * Bluedroid stack that ble_keyboard_init() just brought up. */

    /* Initialize Git sync */
    ESP_LOGI(TAG, "Initializing Git sync...");
    git_sync_init();
    standby_set_busy_cb([] { return git_sync_get_state() == GIT_SYNC_IN_PROGRESS; });

    /* Initialize standby manager (deep sleep on inactivity) */
    ESP_LOGI(TAG, "Initializing standby manager...");
    standby_init();
    standby_set_pre_sleep_cb(board_ops.pre_sleep ? board_ops.pre_sleep
                                                 : pre_sleep_autosave);
#if defined(CONFIG_DRAFTLING_TOUCHSCREEN)
    /* Display-off standby: a tap only turns the display on again. */
    touchscreen_set_wake_hook(standby_wake);
#endif

    /* Wire up the physical buttons that can trigger standby_enter_sleep()
     * (the Xteink X4 Pro's Power short-press) only now that
     * standby_init() and the board's pre_sleep_cb above are both in
     * place -- earlier, a press landing in that window would have
     * called standby_enter_sleep() with no pre_sleep_cb registered,
     * silently skipping the autosave/EPD-wipe/peripheral teardown. */
#if CONFIG_DRAFTLING_WAKEUP_GPIO >= 0
    /* Hold the wake button 2 s to forget all stored BLE keyboard
     * pairings and start a fresh scan. */
    if (!board_ops.own_wakeup_button) wakeup_btn_init();
#endif
    if (board_ops.buttons_init) board_ops.buttons_init();

#if CONFIG_DRAFTLING_SLEEP_BUTTON_GPIO >= 0
    /* Second sleep trigger alongside whatever short-press handling
     * the pin already got above (e.g. ws_epaper397_nav_init() on the
     * Waveshare ePaper-3.97): hold DRAFTLING_SLEEP_BUTTON_GPIO for 2 s
     * to enter deep sleep. */
    sleep_button_init();
#endif

#if defined(CONFIG_DRAFTLING_HAS_POWER_LATCH)
    /* On PWR long-press, run the full shutdown sequence via the
     * standby manager: auto-save (pre_sleep_cb above), backlight
     * cut, power-latch cut (battery: rail drops here; USB: no-op),
     * then esp_deep_sleep_start. This is the same sequence used on
     * inactivity timeout, so the behaviour is identical regardless
     * of which path triggers the shutdown. */
    power_set_long_press_cb(standby_enter_sleep);
#endif

#if defined(CONFIG_DRAFTLING_HAS_FW_UPDATE)
    /* Everything is up: accept a firmware image installed from the SD
     * card that boots on probation (otherwise the bootloader would go
     * back to the old one at the next reset), and tell the user how
     * an update before this boot went. */
    {
        char ver[32];
        fw_update_boot_t r = fw_update_boot_done(ver, sizeof(ver));
        if (r != FW_UPDATE_BOOT_NORMAL)
            editor_ui_firmware_update_notice(r == FW_UPDATE_BOOT_ROLLED_BACK, ver);
    }
#endif

#if defined(CONFIG_DRAFTLING_LIGHT_SLEEP)
    light_sleep_start();
#endif

#if defined(CONFIG_DRAFTLING_NO_BLUETOOTH)
    ESP_LOGI(TAG, "Draftling ready. Waiting for a USB keyboard...");
#else
    ESP_LOGI(TAG, "Draftling ready. Waiting for Bluetooth keyboard...");
#endif
}
