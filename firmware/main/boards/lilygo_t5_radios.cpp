/*
 * LilyGO T5 E-Paper S3 Pro / Pro Lite and the original H752: the LoRa and
 * GPS chips Draftling does not use (lilygo_t5_radios.h).
 */
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <esp_log.h>
#include <driver/gpio.h>
#include <driver/spi_master.h>
#include <driver/uart.h>

#include "app_config.h"
#include "board.h"
#include "boards/lilygo_t5_radios.h"

static const char *TAG = "Draftling";

/* LilyGO T5 E-Paper S3 Pro / Pro Lite: deep-sleep current budget.
 *
 * Without this hook the board pulls ~30 mA in deep sleep (a 1500 mAh
 * NP-F battery dies in ~2 days). Target after this hook is < 100 uA,
 * giving > 2 weeks idle. Each step plugs one peripheral:
 *
 *   Peripheral             Sleep state we drive it to            Source
 *   --------------------   ----------------------------------    ----------
 *   GT911 touch ctrlr      cmd 0x05 -> "sleep" (~8 uA)           GT911 DS sec.6
 *   SX1262 LoRa (Pro)      SetSleep(0x00) (~600 nA cold)         SX126x DS sec.13.1.7
 *   SD card (SPI)          SPI3 bus freed; card to standby        sd_card_deinit()
 *   EPDIY (TPS65185+exp)   epd_poweroff() -> WAKEUP low (<1 uA)   epdiy README
 *   Front-light LED (G11)  driven LOW + RTC IO hold                display_deep_sleep_prepare()
 *   ESP32-S3 RTC_PERIPH    powered down                            esp_sleep_pd_config()
 *
 * The display + touch deinit must happen with the I2C bus still
 * alive, so the sequence is:
 *   touchscreen_sleep()              (uses I2C)
 *   display_deep_sleep_prepare()     (uses I2C, then tears it down)
 *   sd_card_deinit()                 (releases SPI3)
 *   SX1262 SetSleep over SPI3        (must run BEFORE spi_bus_free,
 *                                     but sd_card_deinit closes the
 *                                     bus, so we do LoRa first)
 *   esp_sleep_pd_config(RTC_PERIPH)  (final hint to PMU)
 *   gpio_deep_sleep_hold_en()        (latch all gpio_hold_en pads)
 *
 * `standby_enter_sleep()` does the actual `esp_deep_sleep_start()`
 * after this callback returns.
 */

/* SX1262 SetSleep opcode (sx126x datasheet sec.13.1.7). We issue a
 * cold-start sleep (no register retention -- we don't have any
 * persistent radio state to keep). 1-byte opcode + 1-byte param.
 *
 * Before issuing SetSleep we read a GetStatus byte. If the chip is
 * depopulated (Lite variant) the MISO line will read 0xFF or 0x00
 * idle and we skip the sleep write; on the Pro variant a healthy
 * SX1262 returns a non-trivial status byte and we proceed. This
 * prevents two failure modes:
 *   - on Lite, a stale "SX1262 entered sleep" log when no radio
 *     actually responded;
 *   - on Pro, a SetSleep being NAK'd because the radio is mid-FSK
 *     RX after a stray init -- a state we cannot recover from
 *     blind. */
void t5_lora_sleep(void)
{
#if defined(BOARD_LORA_CS_PIN) && (BOARD_LORA_CS_PIN >= 0)
    /* The SX1262 sits on SPI3 (shared with the SD card). Talk to it
     * directly via spi_bus_add_device using the LoRa CS, then remove
     * the device when done. Failure is non-fatal -- the radio chip
     * is depopulated on the Lite variant, so a NACK / no-response is
     * the expected outcome there. */
    spi_device_handle_t lora = NULL;
    spi_device_interface_config_t devcfg = {};
    devcfg.clock_speed_hz = 1 * 1000 * 1000;  /* 1 MHz is safe for SetSleep */
    devcfg.mode           = 0;
    devcfg.spics_io_num   = BOARD_LORA_CS_PIN;
    devcfg.queue_size     = 1;
    esp_err_t err = spi_bus_add_device(SPI3_HOST, &devcfg, &lora);
    if (err != ESP_OK) {
        ESP_LOGD(TAG, "SX1262 spi_bus_add_device failed: %s",
                 esp_err_to_name(err));
        goto repark_cs;
    }

    /* GetStatus (opcode 0xC0) returns the chip mode + command status
     * in the byte clocked back as we send a 0x00 dummy. SX1262
     * datasheet sec. 13.5.1: bits[6:4] = ChipMode (1..6 == valid;
     * 0/7 == invalid/reserved). On a depopulated bus we'll read 0x00
     * or 0xFF here -- both invalid -- and bail out without spamming
     * the log. */
    {
        uint8_t gs_tx[2] = { 0xC0, 0x00 };
        uint8_t gs_rx[2] = { 0xFF, 0xFF };
        spi_transaction_t gs = {};
        gs.length    = sizeof(gs_tx) * 8;
        gs.tx_buffer = gs_tx;
        gs.rx_buffer = gs_rx;
        err = spi_device_polling_transmit(lora, &gs);
        if (err != ESP_OK) {
            ESP_LOGD(TAG, "SX1262 GetStatus transmit failed: %s",
                     esp_err_to_name(err));
            goto remove_device;
        }
        uint8_t chip_mode = (gs_rx[1] >> 4) & 0x07;
        if (chip_mode == 0 || chip_mode == 7) {
            ESP_LOGD(TAG, "SX1262 GetStatus=0x%02X (no chip response) -- "
                     "skipping SetSleep", gs_rx[1]);
            goto remove_device;
        }

        uint8_t tx[2] = { 0x84 /* SetSleep */, 0x00 /* cold start */ };
        spi_transaction_t t = {};
        t.length    = sizeof(tx) * 8;
        t.tx_buffer = tx;
        err = spi_device_polling_transmit(lora, &t);
        if (err == ESP_OK) {
            ESP_LOGI(TAG, "SX1262 entered sleep mode (was ChipMode=%u)",
                     (unsigned)chip_mode);
        } else {
            ESP_LOGD(TAG, "SX1262 SetSleep transmit failed: %s",
                     esp_err_to_name(err));
        }
    }

remove_device:
    spi_bus_remove_device(lora);

repark_cs:
    /* spi_bus_remove_device() releases the CS GPIO back to the GPIO
     * matrix with no defined level. If the SX1262 CS is then left
     * floating again the radio resumes snooping on subsequent SD
     * traffic over the shared SPI3 bus -- exactly the
     * "LilyGO T5S3-4.7-e-paper-PRO issue #3" we work around at SD
     * mount time. Observed symptom: SD card mounts, multi-sector
     * data-phase probe passes, but FatFs's first cluster-chain read
     * a few hundred ms later returns 0x107 ESP_ERR_TIMEOUT or
     * 0x108 ESP_ERR_INVALID_RESPONSE from sdmmc_read_sectors_dma.
     * Re-pin LoRa CS HIGH as a plain GPIO output on every exit path
     * (including the early bail-outs above for a depopulated /
     * unresponsive radio) so the radio stays deselected for the rest
     * of the active session. */
    {
        gpio_config_t lora_cs = {};
        lora_cs.intr_type    = GPIO_INTR_DISABLE;
        lora_cs.mode         = GPIO_MODE_OUTPUT;
        lora_cs.pin_bit_mask = (1ULL << BOARD_LORA_CS_PIN);
        gpio_config(&lora_cs);
        gpio_set_level((gpio_num_t)BOARD_LORA_CS_PIN, 1);
    }
#endif
}

/* MIA-M10Q GPS (Pro variant) -> UBX-RXM-PMREQ "backup" mode.
 *
 * The T5 E-Paper S3 Pro / Pro Lite carries the MIA-M10Q on UART2
 * (TX=43, RX=44, default baud 38400 -- see the factory firmware
 * peri_gps.cpp comment "Set u-blox m10q gps baudrate 38400"). The
 * chip has *no* dedicated power-enable GPIO -- it is hard-wired to
 * the 3V3 rail -- so the only software lever for its ~25 mA run
 * draw is the receiver's own RXM-PMREQ command (u-blox M10 interface
 * description, sec.3.13.6.4). In backup the chip idles at ~15 uA
 * until a level transition on its RX pin or a hardware reset wakes
 * it up again. Draftling never uses GPS during normal operation, so
 * we issue PMREQ once at boot and again from pre_sleep_t5_deinit().
 *
 * The Lite variant has the GPS chip depopulated; we still drive
 * the UART pins, the bytes clock into a floating line, and the
 * gpio_reset_pin() at the end releases them. No harm done. */
void t5_gps_sleep(void)
{
#if defined(BOARD_GPS_TX_PIN) && defined(BOARD_GPS_RX_PIN) && \
    (BOARD_GPS_TX_PIN >= 0) && (BOARD_GPS_RX_PIN >= 0)
    /* UBX-RXM-PMREQ v0 (CLASS=0x02, ID=0x41, len=8):
     *   duration[4] = 0   (infinite)
     *   flags[4]    = 0x06 (bit1=backup, bit2=force)
     * Checksum is 8-bit Fletcher over class..payload (sec.3.4 of
     * the M10 interface description). Pre-computed and frozen here
     * so we don't have to drag a checksum helper in here. */
    static const uint8_t kPmreqBackup[] = {
        0xB5, 0x62,                         /* sync chars                  */
        0x02, 0x41,                         /* class=RXM, id=PMREQ         */
        0x08, 0x00,                         /* payload length = 8 (LE)     */
        0x00, 0x00, 0x00, 0x00,             /* duration = 0 (infinite)     */
        0x06, 0x00, 0x00, 0x00,             /* flags = backup | force      */
        0x51, 0x4B                          /* CK_A, CK_B                  */
    };

    static const uart_port_t kPort = UART_NUM_1;
    uart_config_t cfg = {};
    cfg.baud_rate = 38400;
    cfg.data_bits = UART_DATA_8_BITS;
    cfg.parity    = UART_PARITY_DISABLE;
    cfg.stop_bits = UART_STOP_BITS_1;
    cfg.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
    cfg.source_clk = UART_SCLK_DEFAULT;

    esp_err_t err = uart_driver_install(kPort, 256, 0, 0, NULL, 0);
    bool installed_here = (err == ESP_OK);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGD(TAG, "GPS UART install failed: %s", esp_err_to_name(err));
        return;
    }
    (void)uart_param_config(kPort, &cfg);
    (void)uart_set_pin(kPort, BOARD_GPS_TX_PIN, BOARD_GPS_RX_PIN,
                       UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);

    int n = uart_write_bytes(kPort, (const char *)kPmreqBackup,
                             sizeof(kPmreqBackup));
    if (n == (int)sizeof(kPmreqBackup)) {
        (void)uart_wait_tx_done(kPort, pdMS_TO_TICKS(100));
        ESP_LOGI(TAG, "MIA-M10Q GPS: sent UBX-RXM-PMREQ backup (%d bytes)", n);
    } else {
        ESP_LOGD(TAG, "GPS UART write returned %d", n);
    }

    if (installed_here) {
        (void)uart_driver_delete(kPort);
    }
    /* Release the UART pins so they go to high-Z and don't drive
     * against the GPS once it has entered backup. The pads are not
     * RTC-IO (GPIO 43/44 sit outside the 0..21 RTC range) so they
     * default to high-Z in deep sleep automatically; this just
     * detaches the UART matrix early. */
    gpio_reset_pin((gpio_num_t)BOARD_GPS_TX_PIN);
    gpio_reset_pin((gpio_num_t)BOARD_GPS_RX_PIN);
#endif
}

/* One-shot "shut every Pro-only radio up" helper: the after_sd hook of
 * both boards, right after SD init (so SPI3 is available to the LoRa
 * sleep path). Idempotent and safe to re-invoke later.
 *
 * LilyGO T5 E-Paper S3 Pro / Pro Lite: this firmware does not use
 * the SX1262 LoRa radio or the MIA-M10Q GPS receiver. Both come
 * up live after POR (SX1262 in STBY_RC ~600 uA, MIA-M10Q in full
 * acquisition mode ~25 mA), which would burn ~25 mA on the
 * battery for the entire active session before standby kicks in.
 * Park them in their lowest-power state right now -- SPI3 has
 * just been initialised by sd_card_init_spi(), which is
 * the bus the LoRa sleep helper needs. pre_sleep_t5_deinit()
 * re-issues the same commands before deep sleep so a peripheral
 * that was somehow re-armed in between still gets parked.
 * disable_radios_at_boot(); */
void t5_disable_radios_at_boot(void)
{
    ESP_LOGI(TAG, "Pro: disabling SX1262 LoRa and MIA-M10Q GPS at boot");
    t5_lora_sleep();
    t5_gps_sleep();
}

void t5_deselect_lora(void)
{
#if defined(BOARD_LORA_CS_PIN) && (BOARD_LORA_CS_PIN >= 0)
    /* LilyGO T5 E-Paper S3 Pro: the on-board MicroSD slot shares its
     * SPI bus with the SX1262 LoRa radio. If the LoRa CS line is
     * left floating, SD init can fail intermittently because the
     * LoRa chip latches onto SPI traffic intended for the SD card
     * (LilyGO T5S3-4.7-e-paper-PRO issue #3). Drive LoRa CS HIGH
     * here -- on the Pro Lite variant the LoRa silicon is
     * depopulated, so this is just a harmless drive on an
     * unconnected output. */
    {
        gpio_config_t lora_cs = {};
        lora_cs.intr_type    = GPIO_INTR_DISABLE;
        lora_cs.mode         = GPIO_MODE_OUTPUT;
        lora_cs.pin_bit_mask = (1ULL << BOARD_LORA_CS_PIN);
        gpio_config(&lora_cs);
        gpio_set_level((gpio_num_t)BOARD_LORA_CS_PIN, 1);
    }
#endif
}
