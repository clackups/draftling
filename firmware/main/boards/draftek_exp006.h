#pragma once

/*
 * Board configuration: Draftek experiment #006
 * (github.com/clackups/draftek, experimental/006)
 *
 * A WEMOS LOLIN S3 Pro wired to a Sipeed SPI2HDMI module, which shows
 * the picture on an HDMI monitor or TV; driven by display_spi2hdmi.cpp.
 *
 *   - MCU: ESP32-S3-WROOM-1, 16 MB quad flash, 8 MB octal PSRAM
 *   - SPI2HDMI module on QSPI (SPI2_HOST, write only): SCK GPIO4,
 *     CS GPIO5, RST GPIO6, IO0-IO3 GPIO7 / 15 / 16 / 17, TE GPIO18
 *   - The module needs 5 V (about 0.1 A), so the board runs from USB:
 *     no battery level
 *   - MicroSD (TF) slot on SPI (SPI3_HOST): MOSI GPIO11, MISO GPIO13,
 *     SCK GPIO12, CS GPIO46 (LOLIN pin diagram)
 *   - BOOT button GPIO0: deep-sleep wake, 2 s hold = forget keyboards
 *   - RGB LED (WS2812) on GPIO38, switched off at boot
 *   - USB-C: the ESP32-S3's native USB
 */

#define BOARD_NAME          "Draftek experiment #006 (LOLIN S3 Pro + SPI2HDMI)"

/* SPI2HDMI module - QSPI */
#define HDMI_SCK_PIN        4
#define HDMI_CS_PIN         5
#define HDMI_RST_PIN        6
#define HDMI_IO0_PIN        7
#define HDMI_IO1_PIN        15
#define HDMI_IO2_PIN        16
#define HDMI_IO3_PIN        17
#define HDMI_TE_PIN         18
/* The module's limit on QSPI. Noise or jitter in the picture: the wires
 * are too long for it, try 26666666 or 20000000. */
#define HDMI_SPI_CLOCK_HZ   (40 * 1000 * 1000)

/* MicroSD card - SPI interface, its own bus */
#define SD_SPI_MOSI_PIN     11
#define SD_SPI_MISO_PIN     13
#define SD_SPI_SCK_PIN      12
#define SD_SPI_CS_PIN       46
#define SD_EN_PIN           -1
#define SD_SPI_HOST_NUM     SPI3_HOST

/* No battery monitor */
#define BATT_ADC_PIN        -1
#define BATT_EN_PIN         -1
#define BATT_DIVIDER        2

/* BOOT button: deep-sleep wakeup, 2 s hold = forget keyboards */
#define WAKEUP_GPIO_NUM     0

/* On-board WS2812 RGB LED, switched off at boot (ws2812_off()) */
#define BOARD_WS2812_PIN    38
