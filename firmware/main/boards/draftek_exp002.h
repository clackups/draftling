#pragma once

/*
 * Board configuration: Draftek experiment #002
 * (github.com/clackups/draftek, experimental/002)
 *
 * A WEMOS LOLIN S3 Pro wired to a 5.83-inch 648x480 black / white /
 * red SPI e-paper module with a UC8179 controller (the GDEW0583Z83
 * class), driven by display_seeed_e1001.cpp in its black / white / red
 * mode (EPD_TRICOLOR): red is never drawn, and its OTP refresh takes
 * about 23 s, so typing uses the fast method's custom LUTs.
 *
 *   - MCU: ESP32-S3-WROOM-1, 16 MB quad flash, 8 MB octal PSRAM
 *   - E-paper SPI (SPI2_HOST, write only), the module's pin names:
 *       * SCL (CLK):  GPIO4
 *       * SDA (MOSI): GPIO5
 *       * RES:        GPIO6
 *       * DC:         GPIO7
 *       * CS:         GPIO15
 *       * BUSY:       GPIO16 (low while busy)
 *     The module has no supply switch.
 *   - MicroSD (TF) slot on SPI (SPI3_HOST): MOSI GPIO11, MISO GPIO13,
 *     SCK GPIO12, CS GPIO46 (LOLIN pin diagram)
 *   - Battery: GPIO3, through a 1:2 divider once the board's "VBAT"
 *     solder jumper (back side) is closed
 *   - BOOT button GPIO0: deep-sleep wake, 2 s hold = forget keyboards
 *   - RGB LED (WS2812) on GPIO38, switched off at boot
 *   - USB-C: the ESP32-S3's native USB
 */

#define BOARD_NAME          "Draftek experiment #002 (LOLIN S3 Pro + 5.83\" black/white/red e-paper)"

/* E-paper display (UC8179, 648x480, black / white / red) - SPI */
#define EPD_MOSI_PIN        5
#define EPD_MISO_PIN        -1
#define EPD_SCK_PIN         4
#define EPD_CS_PIN          15
#define EPD_DC_PIN          7
#define EPD_RST_PIN         6
#define EPD_BUSY_PIN        16
#define EPD_POWER_EN_PIN    -1
#define EPD_PANEL_WIDTH     648
#define EPD_PANEL_HEIGHT    480
#define EPD_TRICOLOR        1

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
