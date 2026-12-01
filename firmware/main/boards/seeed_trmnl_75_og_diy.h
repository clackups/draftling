#pragma once

/*
 * Board configuration: Seeed Studio TRMNL 7.5" (OG) DIY Kit
 *
 * A XIAO ESP32-S3 Plus on Seeed's "XIAO ePaper Display Board EE04"
 * driver board, a 7.5-inch 800x480 monochrome e-paper (UC8179, the
 * reTerminal E1001's panel) on its 24-pin connector, three user
 * buttons and a battery input. No MicroSD slot: documents live in the
 * internal flash (sdkconfig.defaults.storage_flash_16mb).
 *
 * Pin assignments, the same in Seeed's TRMNL firmware
 * (Seeed_TRMNL_Eink_Project, BOARD_XIAO_EPAPER_DISPLAY), Seeed_GFX
 * (USE_XIAO_EPAPER_DISPLAY_BOARD_EE04) and the kit's Arduino / ESPHome
 * guides:
 *   - MCU: ESP32-S3 (XIAO ESP32-S3 Plus), 16 MB flash, 8 MB octal PSRAM
 *   - E-paper SPI (SPI2_HOST, write only):
 *       * SCLK: GPIO7 (D8), MOSI: GPIO9 (D10), no MISO
 *       * CS:   GPIO44 (D7, also U0RXD)
 *       * DC:   GPIO10
 *       * RST:  GPIO38
 *       * BUSY: GPIO4 (D3, low while busy)
 *       * Panel supply enable: GPIO43 (D6, also U0TXD), HIGH = on
 *     GPIO43 / GPIO44 are the UART0 console pins, so the console is on
 *     the XIAO's native USB (USB-Serial/JTAG) instead.
 *   - Battery: ADC GPIO1 (D0), 1:2 divider enabled by GPIO6 (HIGH)
 *   - Buttons (active low): D1 = GPIO2, D2 = GPIO3, D4 = GPIO5
 *     ("KEY3", the wake button of Seeed's TRMNL firmware)
 */

#define BOARD_NAME          "Seeed Studio TRMNL 7.5\" (OG) DIY Kit"

/* E-paper display (UC8179, 800x480) - SPI interface */
#define EPD_MOSI_PIN        9
#define EPD_MISO_PIN        -1
#define EPD_SCK_PIN         7
#define EPD_CS_PIN          44
#define EPD_DC_PIN          10
#define EPD_RST_PIN         38
#define EPD_BUSY_PIN        4
#define EPD_POWER_EN_PIN    43

/* No MicroSD slot */
#define SD_SPI_CS_PIN       -1
#define SD_EN_PIN           -1

/* Battery voltage ADC (GPIO1, 2:1 divider, enable on GPIO6) */
#define BATT_ADC_PIN        1
#define BATT_EN_PIN         6
#define BATT_DIVIDER        2

/* Buttons:
 *   - D4 / KEY3 (GPIO5): deep-sleep wakeup, 2 s hold = forget keyboards
 *   - D1 (GPIO2): Page Up
 *   - D2 (GPIO3): Page Down
 */
#define WAKEUP_GPIO_NUM     5
#define BTN_UP_PIN          2
#define BTN_DOWN_PIN        3
