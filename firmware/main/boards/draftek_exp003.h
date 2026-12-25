#pragma once

/*
 * Board configuration: Draftek experiment #003
 * (github.com/clackups/draftek, experimental/003)
 *
 * A WEMOS LOLIN S3 Pro wired to a JLX384160G-9805-PN module, a
 * 5.1-inch 384x160 graphic LCD with 4 grey levels and a backlight
 * (ST7586S controller), driven by display_st7586.cpp.
 *
 *   - MCU: ESP32-S3-WROOM-1, 16 MB quad flash, 8 MB octal PSRAM
 *   - LCD SPI (SPI2_HOST, write only), the module's pins:
 *       * 5  LEDA (backlight +): GPIO4, PWM, active high
 *       * 8  RS / SCL (clock):   GPIO5
 *       * 9  RST:                GPIO6
 *       * 10 CS:                 GPIO7
 *       * 17 D1 / RS (D/C):      GPIO15
 *       * 18 D0 / SDA (data):    GPIO16
 *     LEDA wired straight to the GPIO gets at most the pad's current
 *     (about 20 mA; the module's LEDs take 64-120 mA at 3.0 V).
 *   - MicroSD (TF) slot on SPI (SPI3_HOST): MOSI GPIO11, MISO GPIO13,
 *     SCK GPIO12, CS GPIO46 (LOLIN pin diagram)
 *   - Battery: GPIO3, through a 1:2 divider once the board's "VBAT"
 *     solder jumper (back side) is closed
 *   - BOOT button GPIO0: deep-sleep wake, 2 s hold = forget keyboards
 *   - RGB LED (WS2812) on GPIO38, switched off at boot
 *   - USB-C: the ESP32-S3's native USB
 */

#define BOARD_NAME          "Draftek experiment #003 (LOLIN S3 Pro + 5.1\" 384x160 LCD)"

/* LCD (ST7586S, 384x160, 4 grey levels) - SPI */
#define LCD_MOSI_PIN        16
#define LCD_SCK_PIN         5
#define LCD_CS_PIN          7
#define LCD_DC_PIN          15
#define LCD_RST_PIN         6
#define LCD_BL_PIN          4
/* 200 ns clock period, the shortest the module's manual allows */
#define LCD_SPI_CLOCK_HZ    (5 * 1000 * 1000)
#define LCD_BL_PWM_HZ       25000
/* LCD voltage (contrast; higher = darker, about 0.037 V a step) and
 * bias ratio (0x02 = 1/12), from the module's manual */
#define LCD_VOP             0x12C
#define LCD_BIAS            0x02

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
