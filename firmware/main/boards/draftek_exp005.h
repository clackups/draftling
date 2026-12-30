#pragma once

/*
 * Board configuration: Draftek experiment #005
 * (github.com/clackups/draftek, experimental/005)
 *
 * A WEMOS LOLIN S3 Pro wired to a GoodDisplay GDEH0576T81, a 5.76-inch
 * 920x680 monochrome e-paper panel with an SSD2677 controller, on a
 * GoodDisplay DESPI-C02 adapter board (its RESE switch at 2.2 ohm),
 * driven by display_ssd2677.cpp.
 *
 *   - MCU: ESP32-S3-WROOM-1, 16 MB quad flash, 8 MB octal PSRAM
 *   - E-paper SPI (SPI2_HOST), the adapter's pin names:
 *       * SDI (MOSI): GPIO4, also read back (3-wire)
 *       * SCK:        GPIO5
 *       * CS:         GPIO6
 *       * D/C:        GPIO7
 *       * RES:        GPIO15
 *       * BUSY:       GPIO16 (low while busy)
 *     The adapter has no supply switch.
 *   - MicroSD (TF) slot on SPI (SPI3_HOST): MOSI GPIO11, MISO GPIO13,
 *     SCK GPIO12, CS GPIO46 (LOLIN pin diagram)
 *   - Battery: GPIO3, through a 1:2 divider once the board's "VBAT"
 *     solder jumper (back side) is closed
 *   - BOOT button GPIO0: deep-sleep wake, 2 s hold = forget keyboards
 *   - RGB LED (WS2812) on GPIO38, switched off at boot
 *   - USB-C: the ESP32-S3's native USB
 */

#define BOARD_NAME          "Draftek experiment #005 (LOLIN S3 Pro + 5.76\" 920x680 e-paper)"

/* E-paper display (SSD2677, 920x680) - 3-wire SPI */
#define EPD_MOSI_PIN        4
#define EPD_SCK_PIN         5
#define EPD_CS_PIN          6
#define EPD_DC_PIN          7
#define EPD_RST_PIN         15
#define EPD_BUSY_PIN        16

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
