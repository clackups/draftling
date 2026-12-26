/*
 * LilyGO T5 E-Paper S3 Pro / Pro Lite: board code (hooks of board.h).
 * Power figures: docs/lilygo-t5-power.md.
 */
#include <esp_log.h>
#include <esp_sleep.h>
#include <nvs.h>
#include <driver/gpio.h>
#include <driver/rtc_io.h>

#include "app_config.h"
#include "board.h"
#include "battery.h"
#include "display.h"
#include "sd_card.h"
#include "touchscreen.h"
#include "boards/lilygo_t5_radios.h"

static const char *TAG = "Draftling";

/* Sweep a hard-coded list of GPIOs that are not wired to any
 * peripheral on the T5 (per the LilyGO factory schematic) and
 * isolate them so they don't leak through floating inputs in deep
 * sleep. We restrict the list to RTC-capable pins because
 * rtc_gpio_isolate() is the documented low-power state for those.
 * Non-RTC pins are released to high-Z via gpio_reset_pin -- the
 * pad's analog input is already off in deep sleep, so a high-Z
 * output is the lowest-leakage state available.
 *
 * Only the original Pro variant uses the deep-sleep path that
 * calls into these helpers; the H752 build has its own teardown
 * and would warn-as-unused if these were compiled in. */
static void t5_isolate_unused_gpios(void)
{
    /* ESP32-S3 RTC-IO range is GPIO0..GPIO21. Skip pins that are
     * actively used in deep sleep OR are otherwise NOT spare:
     *   GPIO0           -- BOOT button, EXT0 wake (handled by standby.cpp)
     *   GPIO5..GPIO10   -- EPD 8-bit parallel data bus (epd_board_v7
     *                      pins D0..D5; released by epd_lcd_deinit()
     *                      inside display_deep_sleep_prepare(), so
     *                      isolating them again here is redundant and
     *                      historically mis-described as "unused").
     *   GPIO11          -- front-light LED, held LOW with gpio_hold_en
     *                      (display_deep_sleep_prepare); must NOT be
     *                      reclaimed by an isolate call.
     *   GPIO12          -- SD CS (released by sd_card_deinit).
     *   GPIO13          -- SD MOSI / shared SPI3 (released by sd_card_deinit).
     *   GPIO14          -- SD SCK  / shared SPI3 (released by sd_card_deinit).
     *   GPIO15..GPIO18  -- EPD 8-bit parallel data bus (epd_board_v7
     *                      pins D3, D4, D5, D6; same rationale as
     *                      GPIO5..GPIO10).
     *   GPIO19, GPIO20  -- ESP32-S3 USB-Serial-JTAG (USB CDC console).
     *                      Isolating these silently kills the last
     *                      few lines of log output before
     *                      esp_deep_sleep_start(), which makes any
     *                      pre-sleep crash invisible to `idf.py
     *                      monitor`. Leave them alone -- the
     *                      USB-Serial-JTAG controller is powered
     *                      down by the digital domain in deep sleep
     *                      regardless.
     *   GPIO21          -- SD MISO / shared SPI3 (released by sd_card_deinit).
     *
     * That leaves GPIO1, GPIO2, GPIO3, GPIO4 as the genuinely spare
     * RTC-IO pins on this board. GPIO3 (TOUCH_INT on the T5) is
     * normally driven by the GT911; once display_deep_sleep_prepare()
     * has collapsed the EPD rail the GT911 is unpowered and its INT
     * line floats, so isolating GPIO3 here is appropriate. */
    static const int rtc_unused[] = {
        1, 2, 3, 4
    };
    for (size_t i = 0; i < sizeof(rtc_unused) / sizeof(rtc_unused[0]); ++i) {
        gpio_num_t g = (gpio_num_t)rtc_unused[i];
        if (rtc_gpio_is_valid_gpio(g)) {
            (void)rtc_gpio_isolate(g);
        }
    }
}

/* Undo, at boot, every IO state we forced into deep sleep:
 *
 *   * gpio_deep_sleep_hold_en() -- chip-wide latch enable. On
 *     ESP32-S3 the per-pin hold registers survive the wake reset
 *     and keep latched pads driven (or, for inputs, isolated)
 *     until explicitly released. Without this, the front-light
 *     stays dark and the touchscreen INT line never goes back to
 *     a normal digital input.
 *
 *   * gpio_hold_en() on the front-light (GPIO11). Pinned LOW by
 *     display_deep_sleep_prepare() so the LED does not glow on
 *     leakage during sleep. Released here so display_init() ->
 *     backlight_pwm_init() can route LEDC back to the pin.
 *
 *   * rtc_gpio_isolate() on the spare RTC-IO pads (GPIO1..GPIO4)
 *     from t5_isolate_unused_gpios(). Isolation switches the pad
 *     to the RTC GPIO mux with both input and output buffers
 *     disabled, *and engages an RTC-domain pad hold* via
 *     rtc_gpio_hold_en(). That selection AND the hold survive the
 *     wake reset on ESP32-S3. The chip-wide gpio_deep_sleep_hold_dis()
 *     above only releases *digital* pad holds (the ones armed by
 *     gpio_hold_en()), and rtc_gpio_deinit() only flips the IO
 *     mux back to the digital matrix -- neither of them clears the
 *     RTC hold register. So we have to call rtc_gpio_hold_dis()
 *     explicitly first, before rtc_gpio_deinit(), or the pad stays
 *     clamped at its isolated level. GPIO3 (the GT911 TOUCH_INT)
 *     in particular has to come back to a normal digital input
 *     before touchscreen_init() configures it as an input with
 *     pull-up, otherwise the INT line never reads a valid level
 *     and the touchscreen appears dead after wake even though the
 *     I2C side of the controller responds.
 *
 * Safe to call unconditionally on every boot: gpio_hold_dis /
 * rtc_gpio_hold_dis on a pad that was never latched is a no-op,
 * and rtc_gpio_deinit on a pad already in the digital mux just
 * rewrites the (same) mux selection. */
static void t5_release_held_gpios_after_wake(void)
{
    gpio_deep_sleep_hold_dis();

    /* Front-light pin must match EPDIY_BL_PIN in display_epdiy.cpp. */
    gpio_hold_dis((gpio_num_t)11);

    static const int rtc_isolated[] = {
        1, 2, 3, 4
    };
    for (size_t i = 0; i < sizeof(rtc_isolated) / sizeof(rtc_isolated[0]); ++i) {
        gpio_num_t g = (gpio_num_t)rtc_isolated[i];
        if (rtc_gpio_is_valid_gpio(g)) {
            /* Release the RTC pad hold engaged by rtc_gpio_isolate()
             * before flipping the mux back to the digital GPIO
             * matrix; otherwise the pad stays clamped at its
             * isolated level. */
            (void)rtc_gpio_hold_dis(g);
            (void)rtc_gpio_deinit(g);
        }
    }
}

static void pre_sleep_t5_deinit(void)
{
    ESP_LOGI(TAG, "Pre-sleep: LilyGO T5 peripheral teardown");
    /* Run the editor autosave + EPD wipe first; that path uses the
     * touch / display / I2C / SD subsystems while they are still up. */
    pre_sleep_autosave();

    /* GT911 touch controller -> sleep (uses the shared I2C bus).
     * Issued before EPD power-down because the GT911 lives on the
     * same bus that epd_deinit() will tear down. */
    touchscreen_sleep();

#if defined(CONFIG_DRAFTLING_DEBUG_POWER)
    /* Snapshot the fuel gauge's current draw and SOC immediately
     * before we start cutting peripherals. The next cold boot will
     * read the persisted SOC delta and estimate average sleep draw
     * in uA without needing a bench meter. */
    {
        int mv_now   = battery_read_mv();
        int soc_now  = battery_read_percent();
        int cur_now  = battery_read_current_ma();
        ESP_LOGI(TAG, "Pre-sleep telemetry: %dmV %d%% %dmA (active draw)",
                 mv_now, soc_now, cur_now);
        if (soc_now >= 0) {
            nvs_handle_t h;
            if (nvs_open("draftling_pwr", NVS_READWRITE, &h) == ESP_OK) {
                /* Persist the entry SOC and a wall-clock anchor. We
                 * use uptime in microseconds (esp_timer_get_time)
                 * because no RTC time-of-day is guaranteed to be
                 * synced; on the next cold boot we can read RTC
                 * residual time via esp_sleep_get_wakeup_causes +
                 * gpio_dump_io_configuration, but the simplest
                 * portable proxy is "store wall time if SNTP got us
                 * one, else nothing". Always store SOC. */
                (void)nvs_set_u8(h,  "entry_soc",  (uint8_t)soc_now);
                (void)nvs_set_i32(h, "entry_curr", (int32_t)cur_now);
                (void)nvs_set_i32(h, "entry_mv",   (int32_t)mv_now);
                (void)nvs_commit(h);
                nvs_close(h);
            }
        }
    }
#endif

    /* SX1262 LoRa -> sleep (Pro variant only; harmless NACK on Lite). */
    t5_lora_sleep();

    /* MIA-M10Q GPS -> backup mode (Pro variant only; bytes clock into
     * an unconnected line on Lite, which is harmless). Done before the
     * RTC-IO isolation sweep so the UART pins are released cleanly. */
    t5_gps_sleep();

    /* If we are about to enter deep sleep on battery (no USB plugged
     * in), put the BQ25896 charger into HIZ so it stops drawing its
     * ~1.5 mA idle bias current from the cell. No-op when VBUS is
     * present (user wants to keep charging through sleep) or when
     * the chip was never initialised. Cold-boot re-init clears HIZ.
     *
     * Done here -- BEFORE display_deep_sleep_prepare() tears down the
     * shared I2C bus inside epd_deinit() -- so all the I2C-attached
     * peripherals on this board (GT911 touch, BQ27220 fuel gauge,
     * BQ25896 charger, TPS65185 EPD PMIC, PCA9535 expander) are
     * touched in a single linear sweep with the bus still alive. */
    battery_bq25896_prepare_sleep();

    /* Release the SD card + SPI3 bus so the card itself drops to
     * standby and the bus pins float free. After this point any SPI3
     * transaction (including the LoRa one above) is illegal -- which
     * is why we do LoRa first. */
    (void)sd_card_deinit();

    /* Tear down the EPD power IC + epdiy I2C state. After this call
     * the shared I2C bus may have been released by epd_deinit(),
     * so any further I2C work (touchscreen, BQ27220, BQ25896) must
     * have already happened above.
     *
     * We deliberately do NOT re-issue touchscreen_sleep() afterwards.
     * The GT911's RST line is wired through the TPS65185 / PCA9535
     * expander, so epd_poweroff() can yank reset and the controller
     * may come back at its backup I2C address 0x14 instead of 0x5D;
     * blindly retrying a sleep command into that state is racy.
     * The authoritative GT911 sleep already happened above (before
     * any EPD teardown), with the bus still in a known-good state. */
    display_deep_sleep_prepare();

    /* Isolate every unused RTC-IO pin so floating inputs don't leak. */
    t5_isolate_unused_gpios();

    /* Power down the RTC peripherals domain. We have no ULP and no
     * RTC SLOW memory data to retain across wake (the SoC cold-boots
     * on wake and the editor restores from autosave), so dropping
     * this domain saves ~40 uA on ESP32-S3 over the default. The
     * ESP32-S3 does not expose separate ESP_PD_DOMAIN_RTC_SLOW_MEM /
     * RTC_FAST_MEM controls in current ESP-IDF -- those memories
     * follow the RTC_PERIPH / VDD_SDIO domains automatically. */
    esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH,   ESP_PD_OPTION_OFF);

    /* Latch every pad that called gpio_hold_en() (the front-light,
     * specifically) so the level stays driven through deep sleep. */
    gpio_deep_sleep_hold_en();
}

extern const board_ops_t board_ops = {
    .power_on = t5_release_held_gpios_after_wake,
    .before_sd = t5_deselect_lora,
    .after_sd = t5_disable_radios_at_boot,
    .pre_sleep = pre_sleep_t5_deinit,
};
