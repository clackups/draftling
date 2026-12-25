#pragma once

/*
 * Board configuration: Draftek experiment #004
 * (github.com/clackups/draftek, experimental/004)
 *
 * A WEMOS LOLIN S3 Pro wired to two YDP420H001-V3 modules, 4.2-inch
 * 400x300 monochrome reflective LCDs (ST7306), driven by
 * display_rlcd.cpp as two displays (CONFIG_DRAFTLING_DISPLAY_DUAL).
 *
 *   - MCU: ESP32-S3-WROOM-1, 16 MB quad flash, 8 MB octal PSRAM
 *   - LCD SPI (SPI3_HOST, write only), shared by both displays:
 *       * RES:  GPIO4
 *       * D/C:  GPIO5
 *       * SCLK: GPIO6
 *       * SDI:  GPIO7
 *     display 1: CS GPIO16, TE GPIO15
 *     display 2: CS GPIO18, TE GPIO17
 *     (TE only tells at boot which displays are there)
 *   - MicroSD (TF) slot on SPI (SPI2_HOST, since the LCD driver uses
 *     SPI3_HOST): MOSI GPIO11, MISO GPIO13, SCK GPIO12, CS GPIO46
 *     (LOLIN pin diagram)
 *   - Battery: GPIO3, through a 1:2 divider once the board's "VBAT"
 *     solder jumper (back side) is closed
 *   - BOOT button GPIO0: deep-sleep wake, 2 s hold = forget keyboards
 *   - RGB LED (WS2812) on GPIO38, switched off at boot
 *   - USB-C: the ESP32-S3's native USB
 */

#define BOARD_NAME          "Draftek experiment #004 (LOLIN S3 Pro + two 4.2\" reflective LCDs)"

/* Two reflective LCDs (YDP420H001-V3, ST7306, 400x300) - SPI */
#define RLCD_MOSI_PIN       7
#define RLCD_SCK_PIN        6
#define RLCD_DC_PIN         5
#define RLCD_RST_PIN        4
#define RLCD_CS_PIN         16
#define RLCD_CS2_PIN        18
#define RLCD_TE_PIN         15
#define RLCD_TE2_PIN        17

/* MicroSD card - SPI interface, its own bus */
#define SD_SPI_MOSI_PIN     11
#define SD_SPI_MISO_PIN     13
#define SD_SPI_SCK_PIN      12
#define SD_SPI_CS_PIN       46
#define SD_EN_PIN           -1
#define SD_SPI_HOST_NUM     SPI2_HOST

/* Battery voltage ADC (GPIO3, 1:2 divider, "VBAT" jumper closed) */
#define BATT_ADC_PIN        3
#define BATT_EN_PIN         -1
#define BATT_DIVIDER        2

/* BOOT button: deep-sleep wakeup, 2 s hold = forget keyboards */
#define WAKEUP_GPIO_NUM     0

/* On-board WS2812 RGB LED, switched off at boot (ws2812_off()) */
#define BOARD_WS2812_PIN    38
