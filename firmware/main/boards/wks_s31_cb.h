#pragma once
/* ----- WKS ESP32-S31 CB V1.1 -----
 *
 * Waiken-Smart development board: ESP32-S31-WROOM-3-N16R16V module
 * (dual-core RISC-V, WiFi 6, BLE, 16 MB flash, 16 MB octal PSRAM), a
 * 40-pin RGB connector for one of the vendor's displays, a MicroSD
 * slot on SDMMC, a USB-A port on the chip's USB OTG controller (USB
 * keyboard host), a CH343P USB-to-UART bridge (console and flashing,
 * auto-reset), an ES8389 codec with speaker amplifiers and a camera
 * connector (both unused). Pins from the V1.1 schematic and the
 * esp-gbx project (github.com/zhing2006/esp-gbx,
 * docs/boards/wks_s31_cb.md).
 *
 * The display is sold separately in four variants that share the
 * connector's wiring; the firmware cannot tell them apart, so the
 * display type (components/display/display_type.cpp) picks one and
 * Ctrl+Alt+D steps to the next (CONFIG_DRAFTLING_DISPLAY_SWITCHABLE).
 * The first boot uses type 1, the smallest display, whose picture
 * shows on the larger ones as well (on the 5" 800x480 display twice,
 * one copy above the other), so the keyboard prompt can be read on any
 * of them. wks_s31_cb.cpp takes the
 * entry of the type in use from WKS_DISPLAYS[] below: panel size,
 * RGB timings and touch controller.
 *
 * Included by main/app_config.h when
 * CONFIG_DRAFTLING_MODEL_WKS_S31_CB is selected.
 */

#include <stdint.h>

#define BOARD_NAME      "WKS ESP32-S31 CB"

/* ---- RGB display connector ----
 *
 * 16-bit RGB565: the panel's colour lines R3-R7, G2-G7, B3-B7 come from
 * the module; its low bits are tied to the high ones on the board.
 * data[] is listed LSB first (B0-B4, G0-G5, R0-R4 of the RGB565 word),
 * i.e. panel B3..B7, G2..G7, R3..R7. */
#define LCD_RGB_DATA_PINS { 8, 9, 10, 11, 12,          \
                            13, 14, 15, 16, 17, 18,    \
                            19, 33, 34, 36, 35 }
#define LCD_RGB_PCLK_PIN  40
#define LCD_RGB_DE_PIN    43
#define LCD_RGB_HSYNC_PIN 44
#define LCD_RGB_VSYNC_PIN 45
/* MP3302 LED boost driver EN: active-high PWM, pulled down. */
#define LCD_BL_PIN        38
/* LCD_RST: the displays do not use it (pin 40 of the connector is not
 * connected); it is the camera's RESET. wks_s31_cb.cpp holds it LOW. */
#define LCD_RST_PIN       60

/* One entry per display type (display_type_get() - 1). Type 2's timings
 * are the vendor's for the WKS43WV067; the others are the usual values
 * for these panel sizes (a rolling or shifted picture means the porches
 * or the clock are off). Touch: GT1151 / GT911 at 0x14 (INT held high through the reset
 * by wks_s31_cb.cpp; touchscreen_init() also tries 0x5D), FT5446 at 0x38. */
typedef struct {
    const char *name;        /* Hardware information page */
    int width, height;
    int pclk_hz;
    int hsync_pulse, hsync_back, hsync_front;
    int vsync_pulse, vsync_back, vsync_front;
    uint8_t touch_ctrl;      /* TOUCHSCREEN_CTRL_* */
    uint8_t touch_addr;
} wks_s31_display_t;

static const wks_s31_display_t WKS_DISPLAYS[4] = {
    /* 1: WKS43WQV063-WCT, 4.3" 480x272, GT1151 touch */
    { "4.3\" 480x272 (WKS43WQV063, RGB)", 480, 272,
      9 * 1000 * 1000, 4, 43, 8, 4, 12, 8,
      1 /* TOUCHSCREEN_CTRL_GT911 */, 0x14 },
    /* 2: WKS43WV067-WCT, 4.3" 800x480, GT1151 touch */
    { "4.3\" 800x480 (WKS43WV067, RGB)", 800, 480,
      25 * 1000 * 1000, 48, 88, 40, 3, 32, 13,
      1 /* TOUCHSCREEN_CTRL_GT911 */, 0x14 },
    /* 3: WKS50WV050-WCT, 5.0" 800x480, GT911 touch */
    { "5.0\" 800x480 (WKS50WV050, RGB)", 800, 480,
      25 * 1000 * 1000, 48, 88, 40, 3, 32, 13,
      1 /* TOUCHSCREEN_CTRL_GT911 */, 0x14 },
    /* 4: WKS70WSV078-WCT, 7.0" 1024x600, FT5446 touch */
    { "7.0\" 1024x600 (WKS70WSV078, RGB)", 1024, 600,
      25 * 1000 * 1000, 20, 140, 160, 3, 20, 12,
      2 /* TOUCHSCREEN_CTRL_FT6336U */, 0x38 },
};

/* ---- MicroSD: SDMMC slot 0 (IOMUX), used in 1-bit mode ----
 * D1-D3 are GPIO21-23; no card-detect line. */
#define SD_CLK_PIN      24
#define SD_CMD_PIN      25
#define SD_D0_PIN       20

/* ---- I2C: touch (connector), ES8389 codec (0x10), camera ---- */
#define I2C_SDA_PIN     0
#define I2C_SCL_PIN     1

#define TOUCH_I2C_ADDR  0x14
#define TOUCH_INT_PIN   CONFIG_DRAFTLING_TOUCH_INT_GPIO   /* 55 */
#define TOUCH_RST_PIN   CONFIG_DRAFTLING_TOUCH_RST_GPIO   /* 39 */
/* The touch panels report in the display's own landscape frame;
 * wks_s31_cb.cpp sets the native size from WKS_DISPLAYS[]. */
#define TOUCH_NATIVE_W  480
#define TOUCH_NATIVE_H  272
#define TOUCH_SWAP_XY   0
#define TOUCH_MIRROR_X  0
#define TOUCH_MIRROR_Y  0

/* Speaker amplifiers (two NS4150B) enable, pulled down: driven LOW. */
#define BOARD_PA_CTRL_PIN 7

/* ES8389 codec (unused) at 0x10 on the touch I2C bus, on an always-on
 * LDO: powered down over I2C at boot. Its I2S inputs are driven LOW,
 * its data output pulled down. */
#define ES8389_I2C_ADDR   0x10
#define I2S_MCLK_PIN      2
#define I2S_SCLK_PIN      3
#define I2S_LRCK_PIN      4
#define I2S_DSDIN_PIN     5
#define I2S_ASDOUT_PIN    6

/* Camera connector (unused) PWDN, 10k pull-down (= powered up): driven
 * HIGH so a fitted camera stays powered down. */
#define CAM_PWDN_PIN      42

/* WS2812 RGB LED (through a level shifter): switched off at boot. */
#define BOARD_WS2812_PIN  37

/* No battery. */
#define BATT_ADC_PIN    -1
#define BATT_EN_PIN     -1
#define BATT_DIVIDER    1

/* KEY0 (BOOT): polled for the 2 s "forget keyboards" hold. Not an LP
 * IO, so it cannot wake the chip: the RESET button does. */
#define WAKEUP_GPIO_NUM CONFIG_DRAFTLING_WAKEUP_GPIO
