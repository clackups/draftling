/*
 * M5Stack Tab5 (ESP32-P4): board code (hooks of board.h). The system I2C
 * bus, the IO expanders and the USB-A port belong to the
 * espressif/m5stack_tab5 BSP.
 */
#include <cstdio>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/event_groups.h>
#include <esp_log.h>
#include <esp_event.h>
#include <esp_sleep.h>
#include <driver/gpio.h>
#include <driver/i2c_master.h>

#include "bsp/m5stack_tab5.h"
#include "esp_hosted.h"
#include "esp_hosted_event.h"
#include "app_config.h"
#include "board.h"
#include "battery.h"
#include "ble_keyboard.h"
#include "display.h"
#include "editor_ui.h"
#include "lvgl_port.h"
#include "tab5_kbd.h"
#include "touchscreen.h"

static const char *TAG = "Draftling";

/* M5Stack Tab5 (ESP32-P4): pre-sleep teardown and power-off.
 *
 * On battery the Tab5 switches itself off completely: the power
 * circuit cuts the supply after a pulse train on PWROFF_PULSE
 * (PI4IOE5V6408 #2 at 0x44, P4), the same sequence M5Unified's
 * Power_Class::powerOff() sends (ten level changes, 50 ms apart). The
 * side power button turns the board back on and app_main() runs from
 * a cold boot. On USB power the supply stays up, the hook returns and
 * standby_enter_sleep() falls back to deep sleep (the Tab5 has no
 * LP_IO-capable user input, so RESET wakes it).
 *
 * Before that, everything that would stay powered in deep sleep is
 * switched off, while the BSP's I2C bus is still up:
 *
 *   touch controller       held in reset (0x43 P5) BSP_FEATURE_TOUCH
 *   MIPI-DSI panel         display off + SLPIN    display_deep_sleep_prepare()
 *   backlight (GPIO22)     LEDC stopped LOW, held display_deep_sleep_prepare()
 *   INA226 battery monitor power-down mode        battery_ina226_prepare_sleep()
 *   ESP32-C6 (WLAN_PWR_EN, 0x44 P0)   off         BSP_FEATURE_WIFI
 *   USB-A 5 V boost (USB5V_EN, 0x44 P3) off       BSP_FEATURE_USB
 *   speaker amp (SPK_EN, 0x43 P1)     off         BSP_FEATURE_SPEAKER
 *   camera (0x43 P6)                  off         BSP_FEATURE_CAMERA
 *   external 5 V (EXT5V_EN, 0x43 P2)  off         direct expander write
 *   RTC peripherals domain            powered down
 *
 * CHG_EN (0x44 P7) stays HIGH so the battery charges while the Tab5
 * is off. The expander pins are set through the BSP's expander
 * handles so the drivers' shadow registers stay in sync with the
 * chips. app_main() turns the rails back on at the next boot. */
#define TAB5_EXT5V_EN      IO_EXPANDER_PIN_NUM_2   /* PI4IOE5V6408 #1 (0x43) */
#define TAB5_PWROFF_PULSE  IO_EXPANDER_PIN_NUM_4   /* PI4IOE5V6408 #2 (0x44) */

static void tab5_feature_off(bsp_feature_t feature, const char *name)
{
    esp_err_t err = bsp_feature_enable(feature, false);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Tab5: %s off failed: %s", name, esp_err_to_name(err));
    }
}

static void tab5_expander_pin_low(esp_io_expander_handle_t ioe,
                                  uint32_t pin, const char *name)
{
    esp_err_t err = ESP_ERR_INVALID_STATE;
    if (ioe) {
        err = esp_io_expander_set_dir(ioe, pin, IO_EXPANDER_OUTPUT);
        if (err == ESP_OK) {
            err = esp_io_expander_set_output_mode(
                ioe, pin, IO_EXPANDER_OUTPUT_MODE_PUSH_PULL);
        }
        if (err == ESP_OK) err = esp_io_expander_set_level(ioe, pin, 0);
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Tab5: %s low failed: %s", name, esp_err_to_name(err));
    }
}

static void pre_sleep_tab5_deinit(void)
{
    ESP_LOGI(TAG, "Pre-sleep: M5Stack Tab5 peripheral teardown");

    /* Editor autosave first while every bus is still up. */
    pre_sleep_autosave();

    display_deep_sleep_prepare();
    battery_ina226_prepare_sleep();

    /* The BSP's touch drivers have no sleep command (touchscreen_sleep()
     * only logs "Sleep mode not supported"), so hold the controller in
     * reset instead (0x43 P5 LOW). */
    tab5_feature_off(BSP_FEATURE_TOUCH, "touch controller");

    /* Stop all traffic to the C6 before its supply goes. Without this,
     * cutting USB 5 V below disconnected a USB keyboard, usb_kbd turned
     * BLE back on, the scan went to the unpowered C6, and ESP-Hosted
     * aborted on the SDIO failure. ble_keyboard_shutdown() keeps BLE
     * off; esp_hosted_deinit() closes the C6's data path and stops the
     * SDIO tasks, so nothing reads or writes the bus afterwards. */
    ble_keyboard_shutdown();
    vTaskDelay(pdMS_TO_TICKS(100)); /* let the HCI stop-scan go out */
    int hosted_err = esp_hosted_deinit();
    if (hosted_err != 0) {
        ESP_LOGW(TAG, "Tab5: esp_hosted_deinit failed: %d", hosted_err);
    }

    tab5_feature_off(BSP_FEATURE_WIFI, "ESP32-C6 power");
    tab5_feature_off(BSP_FEATURE_USB, "USB-A 5 V");
    tab5_feature_off(BSP_FEATURE_SPEAKER, "speaker amplifier");
    tab5_feature_off(BSP_FEATURE_CAMERA, "camera");
    tab5_expander_pin_low(bsp_io_expander_init(), TAB5_EXT5V_EN,
                          "EXT5V_EN");

    /* Draftling has no ULP and no RTC SLOW data to keep. */
    esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH, ESP_PD_OPTION_OFF);

    /* Power off. On battery the supply drops during this loop. */
    esp_io_expander_handle_t ioe2 = bsp_io_expander1_init();
    tab5_expander_pin_low(ioe2, TAB5_PWROFF_PULSE, "PWROFF_PULSE");
    if (ioe2) {
        ESP_LOGI(TAG, "Tab5: power-off pulse");
        for (int i = 0; i < 10; i++) {
            esp_io_expander_set_level(ioe2, TAB5_PWROFF_PULSE, i & 1);
            vTaskDelay(pdMS_TO_TICKS(50));
        }
    }
    ESP_LOGI(TAG, "Tab5: still powered (USB), entering deep sleep");
}

static void tab5_before_display(void)
{
    /* M5Stack Tab5 shares its on-board I2C bus (SDA=31, SCL=32)
     * between the PI4IOE5V6408 I/O expander (LCD_EN, TOUCH_EN, ...),
     * the GT911 / ST7123 touch controller, the BMI270 IMU and the
     * audio codec. The espressif/m5stack_tab5 BSP creates and owns
     * the driver-NG bus inside bsp_i2c_init(); the touchscreen
     * component picks it up in tab5_touch_config() via bsp_i2c_get_handle()
     * + touchscreen_config_t.i2c_bus. Call bsp_i2c_init() once
     * here, before display_init(), so the panel auto-detect probe
     * inside the BSP can issue the read on a ready bus. */
    {
        esp_err_t bus_err = bsp_i2c_init();
        if (bus_err != ESP_OK) {
            ESP_LOGE(TAG, "bsp_i2c_init failed: %s", esp_err_to_name(bus_err));
        }
    }

    /* M5Stack Tab5 GT911 I2C address selection.
     *
     * The GT911 latches its 7-bit I2C address from the level on its
     * INT pin at the *rising edge* of its internal power-on reset:
     *   INT low  during reset -> backup  address 0x14
     *   INT high during reset -> primary address 0x5D
     *
     * The Tab5 has a hardware pull-up to 3V3 on the GT911 INT
     * (ESP32-P4 GPIO23). If we leave that pull-up to win, the
     * GT911 latches 0x5D, but the BSP only ever probes the backup
     * 0x14 (and our own TOUCH_I2C_ADDR is 0x14 to match) so touch
     * is effectively dead.
     *
     * Crucially, on this board the GT911 has NO dedicated RST line
     * exposed to the SoC -- the BSP sets `rst_gpio_num = GPIO_NUM_NC`
     * and `BSP_LCD_RST = GPIO_NUM_NC`. The only way to force the
     * GT911 to re-run its internal power-on reset (and re-latch
     * its I2C address) is to power-cycle the TOUCH_EN rail driven
     * by the first PI4IOE5V6408 I/O expander (I2C 0x43, pin P5 =
     * BSP_TOUCH_EN). On a cold boot the PI4IOE5V6408 starts with
     * every pin in high-impedance, so TOUCH_EN is effectively low
     * and the GT911 is unpowered until `bsp_feature_enable(TOUCH)`
     * brings it up inside `bsp_get_board_version()`. But on a warm
     * reboot (esp_restart, panic, watchdog, wake-from-reset) the
     * PI4IOE5V6408 retains its previous register state -- TOUCH_EN
     * is already high, the GT911 already latched 0x5D against the
     * INT pull-up before we ever got control, and any amount of
     * INT-low driving afterwards has no effect.
     *
     * So do both, in this order:
     *   (a) drive GPIO23 LOW as a push-pull output (override the
     *       3V3 pull-up at the SoC pin),
     *   (b) ask the BSP for the first PI4IOE5V6408 handle, switch
     *       BSP_TOUCH_EN (P5) to push-pull output, then drive it
     *       low for >=10 ms and high again, holding INT low across
     *       the whole edge so the GT911 latches 0x14.
     *
     * `touchscreen_init()` later reconfigures GPIO23 to
     * INPUT + pull-up for the normal "data ready" signalling.
     * By then the GT911 has already latched its address, so the
     * 3V3 idle level on INT no longer matters.
     *
     * The subsequent `bsp_feature_enable(BSP_FEATURE_TOUCH, true)`
     * call inside `bsp_get_board_version()` (which is inside
     * `display_init()`) is idempotent: it just rewrites P5
     * to the same `high` we already set here. */
#if defined(CONFIG_DRAFTLING_TOUCHSCREEN) && TOUCH_INT_PIN >= 0
    {
        /* (a) Hold INT low at the SoC pin. Not with gpio_config():
         * that reserves the pin as an output, and the BSP's touch
         * driver configures it again in bsp_touch_new(), which logs
         * "gpio: conflict found for GPIO[23]". The calls below set
         * the same state without a reservation. */
        const gpio_num_t int_pin = (gpio_num_t)TOUCH_INT_PIN;
        gpio_reset_pin(int_pin);
        gpio_set_pull_mode(int_pin, GPIO_FLOATING);
        gpio_set_level(int_pin, 0);
        gpio_set_direction(int_pin, GPIO_MODE_OUTPUT);

        /* (b) Power-cycle TOUCH_EN through the first PI4IOE5V6408
         * so the GT911 actually re-runs its internal POR and
         * latches the INT=low we just established. */
        esp_io_expander_handle_t pi4 = bsp_io_expander_init();
        if (pi4 == NULL) {
            ESP_LOGW(TAG, "Tab5 touch: bsp_io_expander_init returned NULL; "
                          "skipping GT911 power-cycle (touch may stay at 0x5D)");
        } else {
            esp_err_t err = esp_io_expander_set_dir(
                pi4, BSP_TOUCH_EN, IO_EXPANDER_OUTPUT);
            if (err == ESP_OK) {
                err = esp_io_expander_set_output_mode(
                    pi4, BSP_TOUCH_EN, IO_EXPANDER_OUTPUT_MODE_PUSH_PULL);
            }
            if (err == ESP_OK) {
                err = esp_io_expander_set_level(pi4, BSP_TOUCH_EN, 0);
            }
            if (err == ESP_OK) {
                /* GT911 datasheet: hold reset (here: VDD removed) for
                 * at least 10 ms to drain rail capacitance and ensure
                 * the internal POR actually fires on the next rise. */
                vTaskDelay(pdMS_TO_TICKS(20));
                err = esp_io_expander_set_level(pi4, BSP_TOUCH_EN, 1);
            }
            if (err == ESP_OK) {
                /* GT911 typical boot time is ~50 ms; the BSP itself
                 * waits 500 ms before probing 0x14. We just need the
                 * chip to have latched the address before we release
                 * the INT line as input later in touchscreen_init(),
                 * so a short delay here is enough -- the BSP's own
                 * 500 ms inside bsp_get_board_version() covers the
                 * rest. */
                vTaskDelay(pdMS_TO_TICKS(60));
                ESP_LOGI(TAG, "Tab5 touch: TOUCH_EN power-cycled with "
                              "INT held low (selects GT911 0x14 on v1; "
                              "v2 ST7123 at 0x55 ignores INT)");
            } else {
                ESP_LOGW(TAG, "Tab5 touch: TOUCH_EN power-cycle failed: %s",
                         esp_err_to_name(err));
            }
        }
    }
#endif

    /* Speaker amplifier (SPK_EN, 0x43 P1): Draftling plays no sound.
     * The expander boots with the pin in high impedance, which leaves
     * the amplifier on; drive it LOW so it does not drain the battery. */
    tab5_feature_off(BSP_FEATURE_SPEAKER, "speaker amplifier");
    ESP_LOGI(TAG, "Tab5: speaker amplifier off");

    /* M5Stack Tab5 battery charger enable (CHG_EN, P7 on the second
     * PI4IOE5V6408) is asserted later, AFTER `bsp_feature_enable()`
     * has had a chance to bring up the second I/O expander (its
     * driver's reset() routine wipes the output register and forces
     * every pin into high-impedance, which would clobber any CHG_EN
     * setting we did here). See tab5_radio_init(),
     * immediately after the BSP_FEATURE_WIFI bring-up. */
}

/* TI INA226 current/voltage monitor at I2C 0x41 on the system bus owned
 * by the BSP (bsp_i2c_init() ran in tab5_before_display()). The battery
 * pack is a 2S NP-F550 (~6.0-8.4 V); the INA226 backend divides the bus
 * voltage by the cell count before looking up the per-cell SoC table. */
static int tab5_battery_init(void)
{
    return battery_init_ina226(bsp_i2c_get_handle(), 0x41, 2);
}

#if defined(CONFIG_ESP_HOSTED_HOST)
/* Bring up the ESP-Hosted SDIO link to the on-board ESP32-C6
 * co-processor before Bluetooth or Wi-Fi. The C6 provides the
 * BLE controller (attached to Bluedroid via VHCI in
 * ble_keyboard.cpp) and the 2.4 GHz Wi-Fi radio (used through
 * esp_wifi_remote by wifi_manager.cpp).
 *
 * esp_hosted_init() / esp_hosted_connect_to_slave() return
 * success even when the SDIO slave does not respond (the
 * underlying transport_drv_reconfigure() failure is logged via
 * ESP_ERROR_CHECK_WITHOUT_ABORT and swallowed). We therefore
 * subscribe to the ESP_HOSTED_EVENT_TRANSPORT_UP event and
 * require it to fire within a short timeout before continuing.
 * If it doesn't, the most common cause is that the on-board
 * ESP32-C6 is not flashed with the matching ESP-Hosted slave
 * firmware (see docs/tab5-esp-hosted.md). In that case we show a
 * persistent on-screen message and halt instead of letting later
 * BLE/Wi-Fi initialisation abort the firmware. */
static void tab5_radio_init(void)
{
    /* On the M5Stack Tab5 the ESP32-C6 co-processor's 3V3 rail is
     * gated by WLAN_PWR_EN (PI4IOE5V6408 #2, address 0x44, P0).
     * Until this pin is driven HIGH the C6 has no power, so the
     * host's reset pulse on GPIO15 below targets a dead chip and
     * the SDIO handshake never completes. Drive the rail high via
     * the espressif/m5stack_tab5 BSP and wait briefly for the C6
     * LDO to settle and the ROM bootloader to come up. bsp_i2c_init()
     * has already been called (tab5_before_display()), and
     * bsp_feature_enable() is idempotent.
     *
     * A 50 ms post-enable delay was empirically insufficient on cold
     * boot (SDIO CMD5 then times out with sdmmc_init_ocr: send_op_cond
     * returned 0x107 even though the host pulses Slave_Reset on GPIO15
     * afterwards). 200 ms gives the C6 LDO + CHIP_PU + ROM bootloader
     * comfortable headroom before SDIO probing starts. */
    esp_err_t pwr_err = bsp_feature_enable(BSP_FEATURE_WIFI, true);
    if (pwr_err != ESP_OK) {
        ESP_LOGE(TAG, "bsp_feature_enable(BSP_FEATURE_WIFI) failed: %s",
                 esp_err_to_name(pwr_err));
    } else {
        ESP_LOGI(TAG, "ESP32-C6 power rail (WLAN_PWR_EN) enabled");
    }
    vTaskDelay(pdMS_TO_TICKS(200));

    /* M5Stack Tab5: enable battery charging from the USB-C input.
     *
     * The Tab5 carries an IP2326 autonomous Li-ion charger gated
     * by the CHG_EN signal, which is wired to P7 of the second
     * PI4IOE5V6408 I/O expander (I2C address 0x44). The
     * espressif/m5stack_tab5 BSP does not expose the charger pin
     * in `bsp_feature_enable()`, and M5Stack's reference
     * `bsp_io_expander_pi4ioe_init()` deliberately boots with
     * CHG_EN = 0, which is why the battery never charges when
     * USB is plugged in.
     *
     * This block must run AFTER `bsp_feature_enable(BSP_FEATURE_WIFI)`
     * above. That call goes through `bsp_io_expander1_init()`,
     * which constructs the espressif/esp_io_expander_pi4ioe5v6408
     * driver; that driver's reset() routine issues a chip-reset
     * and then re-writes the default register values
     * (OUT_SET = 0x00, OUT_H_IM = 0xFF, IO_DIR = 0xFF), which
     * would clobber any direct I2C write we did before the BSP
     * initialised the expander.
     *
     * We deliberately use the BSP-managed `esp_io_expander_handle_t`
     * (rather than raw I2C writes) so the driver's cached shadow
     * registers stay in sync with the chip. Otherwise a later
     * BSP `esp_io_expander_set_level()` call on any OTHER pin
     * (the BSP performs read-modify-write on its own shadow,
     * never reading back the chip) would overwrite CHG_EN
     * because the shadow still believes P7 is 0.
     *
     * Switching the pin to PUSH_PULL is required: the
     * PI4IOE5V6408 powers up with every pin in high-impedance
     * (OUT_H_IM = 0xFF), and the driver's reset() restores that
     * default. Even with IO_DIR = output and OUT_SET = 1 the
     * pin would otherwise stay floating and the IP2326 would
     * never see CHG_EN go high.
     */
    {
        esp_io_expander_handle_t pi4 = bsp_io_expander1_init();
        if (pi4 == NULL) {
            ESP_LOGW(TAG, "Tab5 CHG_EN: bsp_io_expander1_init returned NULL");
        } else {
            esp_err_t err = esp_io_expander_set_dir(
                pi4, IO_EXPANDER_PIN_NUM_7, IO_EXPANDER_OUTPUT);
            if (err == ESP_OK) {
                err = esp_io_expander_set_output_mode(
                    pi4, IO_EXPANDER_PIN_NUM_7,
                    IO_EXPANDER_OUTPUT_MODE_PUSH_PULL);
            }
            if (err == ESP_OK) {
                err = esp_io_expander_set_level(
                    pi4, IO_EXPANDER_PIN_NUM_7, 1);
            }
            if (err == ESP_OK) {
                ESP_LOGI(TAG, "Tab5 CHG_EN asserted (PI4IOE5V6408 #2 P7 = 1)");
            } else {
                ESP_LOGW(TAG, "Tab5 CHG_EN setup failed: %s",
                         esp_err_to_name(err));
            }
        }
    }
    ESP_LOGI(TAG, "Initializing ESP-Hosted link to ESP32-C6...");

    /* esp_hosted_init() posts ESP_HOSTED_EVENT_TRANSPORT_UP via
     * the default event loop, so it must exist before we call
     * into ESP-Hosted. wifi_manager_init() creates it later; here
     * we just ensure it's already up. ESP_ERR_INVALID_STATE means
     * "already created", which is fine. */
    esp_err_t loop_err = esp_event_loop_create_default();
    if (loop_err != ESP_OK && loop_err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "esp_event_loop_create_default failed: %s",
                 esp_err_to_name(loop_err));
    }

    static EventGroupHandle_t s_hosted_evt = NULL;
    s_hosted_evt = xEventGroupCreate();
    constexpr EventBits_t HOSTED_UP_BIT = BIT0;

    auto hosted_event_cb = [](void *arg, esp_event_base_t /*base*/,
                              int32_t id, void * /*data*/) {
        if (id == ESP_HOSTED_EVENT_TRANSPORT_UP) {
            xEventGroupSetBits(reinterpret_cast<EventGroupHandle_t>(arg),
                               HOSTED_UP_BIT);
        }
    };

    esp_err_t reg_err = esp_event_handler_register(
        ESP_HOSTED_EVENT, ESP_EVENT_ANY_ID,
        hosted_event_cb, s_hosted_evt);
    if (reg_err != ESP_OK) {
        ESP_LOGE(TAG, "esp_event_handler_register(ESP_HOSTED_EVENT) "
                      "failed: %s", esp_err_to_name(reg_err));
    }

    int hosted_err = esp_hosted_init();
    if (hosted_err == 0) {
        hosted_err = esp_hosted_connect_to_slave();
    }

    /* Wait up to 5 seconds for the SDIO transport to come up. The
     * normal handshake completes in well under a second on a
     * healthy Tab5; 5 s leaves generous margin for slower retries
     * without keeping the user staring at an empty screen for
     * long. */
    const TickType_t timeout = pdMS_TO_TICKS(5000);
    EventBits_t bits = xEventGroupWaitBits(
        s_hosted_evt, HOSTED_UP_BIT,
        pdFALSE /* clear */, pdTRUE /* wait all */, timeout);

    esp_event_handler_unregister(ESP_HOSTED_EVENT, ESP_EVENT_ANY_ID,
                                 hosted_event_cb);

    if ((bits & HOSTED_UP_BIT) == 0) {
        ESP_LOGE(TAG, "ESP-Hosted link did not come up "
                      "(hosted_err=%d). The on-board ESP32-C6 is "
                      "probably not flashed with the matching "
                      "ESP-Hosted slave firmware. Halting.",
                 hosted_err);
        const char *fatal_msg =
            "ESP32-C6 not responding.\n\n"
            "The on-board ESP32-C6 co-processor is not "
            "responding over the ESP-Hosted SDIO link. "
            "This usually means it does not run ESP-Hosted "
            "firmware.\n\n"
            "Run the Tab5 C6 upgrade tool "
            "(misc/p4_upgrade_cp in the Draftling "
            "repository), then flash Draftling again.\n\n"
            "See docs/tab5-esp-hosted.md for instructions.";
        if (draftling_lvgl_port_lock(-1)) {
            editor_ui_show_fatal(fatal_msg);
            draftling_lvgl_port_unlock();
        }
        /* Stop here. Do not proceed to ble_keyboard_init() /
         * wifi_manager / etc.: those abort the firmware when the
         * hosted link is down, which would wipe the message we
         * just put on screen. */
        while (true) {
            vTaskDelay(pdMS_TO_TICKS(1000));
        }
    }
    ESP_LOGI(TAG, "ESP-Hosted link up");

    /* ESP-Hosted 3.x keeps the link up with older C6 firmware (so
     * that the C6 can be upgraded over it), but the Bluetooth
     * bring-up in ble_keyboard_init() needs esp-hosted 3.1 on the
     * C6 and would abort, reboot and abort again. Check the C6's
     * version first. Every esp-hosted generation answers this
     * request. */
    esp_hosted_coprocessor_fwver_t cp_ver = {};
    bool cp_ver_ok = esp_hosted_get_coprocessor_fwversion(&cp_ver) == 0;
    if (cp_ver_ok) {
        ESP_LOGI(TAG, "ESP32-C6 runs esp-hosted %u.%u.%u",
                 (unsigned)cp_ver.major1, (unsigned)cp_ver.minor1,
                 (unsigned)cp_ver.patch1);
        /* For F1 -> Hardware information. */
        static char cp_fw_str[32];
        snprintf(cp_fw_str, sizeof(cp_fw_str), "esp-hosted %u.%u.%u",
                 (unsigned)cp_ver.major1, (unsigned)cp_ver.minor1,
                 (unsigned)cp_ver.patch1);
        editor_ui_set_coprocessor("ESP32-C6", cp_fw_str);
    }
    if (!cp_ver_ok || cp_ver.major1 < 3 ||
        (cp_ver.major1 == 3 && cp_ver.minor1 < 1)) {
        static char old_msg[400];
        char ver[24] = "an unknown version";
        if (cp_ver_ok) {
            snprintf(ver, sizeof(ver), "esp-hosted %u.%u.%u",
                     (unsigned)cp_ver.major1, (unsigned)cp_ver.minor1,
                     (unsigned)cp_ver.patch1);
        }
        snprintf(old_msg, sizeof(old_msg),
                 "ESP32-C6 firmware too old.\n\n"
                 "The on-board ESP32-C6 runs %s; this Draftling "
                 "needs esp-hosted 3.1.\n\n"
                 "Run the Tab5 C6 upgrade tool once "
                 "(misc/p4_upgrade_cp in the Draftling "
                 "repository), then flash Draftling again.\n\n"
                 "See docs/tab5-esp-hosted.md for instructions.",
                 ver);
        ESP_LOGE(TAG, "%s", old_msg);
        if (draftling_lvgl_port_lock(-1)) {
            editor_ui_show_fatal(old_msg);
            draftling_lvgl_port_unlock();
        }
        while (true) {
            vTaskDelay(pdMS_TO_TICKS(1000));
        }
    }
}
#endif

#if defined(CONFIG_DRAFTLING_HAS_TAB5_KBD)
/* Bring up the M5Stack Tab5 attachable keyboard (I2C + GPIO INT).
 * Probed once here: if the keyboard is attached it is initialised
 * in HID interrupt mode and feeds the editor alongside any USB
 * keyboard; if it is absent the driver goes idle and issues no
 * further I2C traffic this boot. Runs before the USB probe so the
 * combined "is any wired keyboard present?" decision in main.cpp can
 * suppress the automatic BLE scan when local input already
 * exists. */
static bool tab5_keyboard_init(void)
{
    ESP_LOGI(TAG, "Probing for Tab5 keyboard...");
    /* The Tab5 keyboard sits on its own I2C bus (SDA/SCL configured
     * via CONFIG_DRAFTLING_TAB5_KBD_I2C_SDA_GPIO / _SCL_GPIO), not on
     * the shared system bus (touch / IMU / codec). Create a dedicated
     * master bus for it here. The system bus owned by bsp_i2c_init()
     * already holds one controller, so let ESP-IDF auto-pick a free
     * port (i2c_port = -1) instead of hard-coding one and colliding. */
    i2c_master_bus_handle_t tab5_kbd_bus = NULL;
    {
        i2c_master_bus_config_t kbd_bus_cfg = {};
        kbd_bus_cfg.i2c_port          = -1;
        kbd_bus_cfg.sda_io_num        = (gpio_num_t)CONFIG_DRAFTLING_TAB5_KBD_I2C_SDA_GPIO;
        kbd_bus_cfg.scl_io_num        = (gpio_num_t)CONFIG_DRAFTLING_TAB5_KBD_I2C_SCL_GPIO;
        kbd_bus_cfg.clk_source        = I2C_CLK_SRC_DEFAULT;
        kbd_bus_cfg.glitch_ignore_cnt = 7;
        kbd_bus_cfg.flags.enable_internal_pullup = true;
        esp_err_t kbd_bus_err = i2c_new_master_bus(&kbd_bus_cfg, &tab5_kbd_bus);
        if (kbd_bus_err != ESP_OK) {
            ESP_LOGE(TAG, "Tab5 keyboard I2C bus init failed: %s",
                     esp_err_to_name(kbd_bus_err));
            tab5_kbd_bus = NULL;
        }
    }
    return tab5_kbd_bus &&
           tab5_kbd_init(tab5_kbd_bus, CONFIG_DRAFTLING_TAB5_KBD_INT_GPIO) == 0;
}
#endif

#if defined(CONFIG_DRAFTLING_USB_HOST_BSP_MANAGED)
static esp_err_t tab5_usb_host_start(void)
{
    return bsp_usb_host_start(BSP_USB_HOST_POWER_MODE_USB_DEV,
                              true /* limit to 500 mA */);
}
#endif

#if defined(CONFIG_DRAFTLING_TOUCHSCREEN)
static void tab5_touch_config(touchscreen_config_t *tcfg)
{
    /* The BSP owns the I2C master bus (created by bsp_i2c_init() in
     * tab5_before_display()); hand its handle to the touchscreen
     * component so we do not collide on i2c_new_master_bus() for the
     * same port. */
    tcfg->i2c_bus = (void *)bsp_i2c_get_handle();
}
#endif

extern const board_ops_t board_ops = {
    .before_display = tab5_before_display,
    .battery_init = tab5_battery_init,
#if defined(CONFIG_ESP_HOSTED_HOST)
    .radio_init = tab5_radio_init,
#endif
#if defined(CONFIG_DRAFTLING_HAS_TAB5_KBD)
    .keyboard_init = tab5_keyboard_init,
#endif
#if defined(CONFIG_DRAFTLING_USB_HOST_BSP_MANAGED)
    .usb_host_start = tab5_usb_host_start,
#endif
#if defined(CONFIG_DRAFTLING_TOUCHSCREEN)
    .touch_config = tab5_touch_config,
#endif
    .pre_sleep = pre_sleep_tab5_deinit,
};
