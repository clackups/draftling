#pragma once

/*
 * Board configuration: Draftek experiment #001
 * (github.com/clackups/draftek, experimental/001)
 *
 * A WEMOS LOLIN S3 Pro wired to a Waveshare 7.5inch e-Paper HAT (V2):
 * the 7.5-inch 800x480 monochrome panel with a UC8179 controller,
 * driven by display_seeed_e1001.cpp (the reTerminal E1001 and TRMNL
 * kit backend) with the pins below.
 *
 *   - MCU: ESP32-S3-WROOM-1, 16 MB quad flash, 8 MB octal PSRAM
 *   - E-paper SPI (SPI2_HOST, write only), the experiment's temporary
 *     wiring to the HAT's header (the LOLIN DISPLAY SH1.0-10P port is
 *     not used yet):
 *       * DIN (MOSI): GPIO4
 *       * CLK:        GPIO5
 *       * CS:         GPIO6
 *       * DC:         GPIO7
 *       * RST:        GPIO15
 *       * BUSY:       GPIO16 (low while busy)
 *       * PWR:        GPIO17, the HAT's panel supply switch, HIGH = on
 *   - MicroSD (TF) slot on SPI (SPI3_HOST): MOSI GPIO11, MISO GPIO13,
 *     SCK GPIO12, CS GPIO46 (LOLIN pin diagram)
 *   - Battery: GPIO3, through a 1:2 divider once the board's "VBAT"
 *     solder jumper (back side) is closed
 *   - BOOT button GPIO0: deep-sleep wake, 2 s hold = forget keyboards
 *   - RGB LED (WS2812) on GPIO38, switched off at boot
 *   - USB-C: the ESP32-S3's native USB
 */

#define BOARD_NAME          "Draftek experiment #001 (LOLIN S3 Pro + Waveshare 7.5\" e-Paper HAT V2)"

/* E-paper display (UC8179, 800x480) - SPI interface */
#define EPD_MOSI_PIN        4
#define EPD_MISO_PIN        -1
#define EPD_SCK_PIN         5
#define EPD_CS_PIN          6
#define EPD_DC_PIN          7
#define EPD_RST_PIN         15
#define EPD_BUSY_PIN        16
#define EPD_POWER_EN_PIN    17

/* MicroSD card - SPI interface, its own bus */
#define SD_SPI_MOSI_PIN     11
#define SD_SPI_MISO_PIN     13
#define SD_SPI_SCK_PIN      12
#define SD_SPI_CS_PIN       46
#define SD_EN_PIN           -1
#define SD_SPI_HOST_NUM     SPI3_HOST

/* Battery voltage ADC (GPIO3, 1:2 divider, "VBAT" jumper closed) */
#define BATT_ADC_PIN        3
#define BATT_EN_PIN         -1
#define BATT_DIVIDER        2

/* BOOT button: deep-sleep wakeup, 2 s hold = forget keyboards */
#define WAKEUP_GPIO_NUM     0

/* On-board WS2812 RGB LED, switched off at boot (ws2812_off()) */
#define BOARD_WS2812_PIN    38
