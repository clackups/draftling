#pragma once

/* ZECTRIX NOTE4 Developer Kit, monochrome PCB v1.0.
 * ESP32-S3 N16R8, native USB-C, no MicroSD. Documents use flash.
 * Pin map and power sequencing:
 * https://wiki.zectrix.com/en/software/note4-development-guide
 * https://github.com/itopinion/zectrix-note4-epd-demo
 */
#define BOARD_NAME          "ZECTRIX NOTE4"

/* SSD2683, 400x300. BUSY is active low. The controller reads back
 * over the same data line it writes (3-wire SPI). */
#define EPD_MOSI_PIN        13
#define EPD_SCK_PIN         12
#define EPD_CS_PIN          11
#define EPD_DC_PIN          10
#define EPD_RST_PIN         9
#define EPD_BUSY_PIN        8
#define EPD_POWER_EN_PIN    6

/* Keep VBAT latched HIGH as soon as the Down / Power key starts
 * the board. The LED is active low. All power enables are active high. */
#define PWR_HOLD_PIN        17
#define POWER_LED_PIN       3
#define NFC_EN_PIN          21
#define AUDIO_EN_PIN        42
#define AUDIO_PA_PIN        46

/* ADC1 channel 3, always connected through a 2:1 divider.
 * CHRG_L goes low during charging and high again at full charge. */
#define BATT_ADC_PIN        4
#define BATT_EN_PIN         -1
#define BATT_DIVIDER        2
#define USB_DET_PIN         2

/* Active-low Up, Down / Power and front BOOT / Confirm. */
#define BTN_UP_PIN          39
#define BTN_DOWN_PIN        18
#define BTN_OK_PIN          0
#define WAKEUP_GPIO_NUM     BTN_DOWN_PIN
