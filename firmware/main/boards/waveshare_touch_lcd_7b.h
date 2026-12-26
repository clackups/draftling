#pragma once
/* ----- Waveshare ESP32-S3-Touch-LCD-7B -----
 *
 * 7" IPS color LCD, 1024 x 600 native landscape, on the ESP32-S3 LCD
 * RGB peripheral (display_rgb.cpp with DRAFTLING_RGB_BOARD_CONFIGURED:
 * waveshare_touch_lcd_7b.cpp passes the pins and timings below through
 * display_rgb_config()). ESP32-S3-WROOM-1-N16R8: 16 MB flash, 8 MB
 * octal PSRAM. Not the 800x480 ESP32-S3-Touch-LCD-7, whose expander is
 * a CH422G.
 *
 * Most control lines sit behind Waveshare's "IO EXTENSION" chip at
 * 0x24 on the touch I2C bus (components/io_expander/
 * io_expander_ws_ioext.cpp): EXIO1 touch reset, EXIO2 backlight enable,
 * EXIO3 LCD reset, EXIO4 MicroSD CS / D3, EXIO5 USB (low) / CAN (high)
 * select, EXIO6 LCD VDD (VCOM) enable; its PWM output dims the
 * backlight and its ADC reads the battery through a 1:3 divider.
 *
 * Pins, timings and the expander protocol are from Waveshare's ESP-IDF
 * examples for this board (github.com/waveshareteam/
 * ESP32-S3-Touch-LCD-7B, examples/ESP-IDF: rgb_lcd_port.h,
 * io_extension.c, gt911.c, sd.h, 15_LVGL_SLIDER) and the pin tables of
 * https://docs.waveshare.com/ESP32-S3-Touch-LCD-7B.
 *
 * Included by main/app_config.h when
 * CONFIG_DRAFTLING_MODEL_WAVESHARE_TOUCH_LCD_7B is selected.
 */

#define BOARD_NAME      "Waveshare ESP32-S3-Touch-LCD-7B"

/* ---- RGB display ----
 * 16-bit RGB565 on the panel's R3-R7, G2-G7, B3-B7 lines; data[] is
 * listed LSB first (B3..B7, G2..G7, R3..R7). */
#define LCD_RGB_DATA_PINS { 14, 38, 18, 17, 10,         \
                            39, 0, 45, 48, 47, 21,      \
                            1, 2, 42, 41, 40 }
#define LCD_RGB_PCLK_PIN  7
#define LCD_RGB_DE_PIN    5
#define LCD_RGB_HSYNC_PIN 46
#define LCD_RGB_VSYNC_PIN 3
#define LCD_RGB_PCLK_HZ   (30 * 1000 * 1000)
#define LCD_RGB_HSYNC_PULSE 162
#define LCD_RGB_HSYNC_BACK  152
#define LCD_RGB_HSYNC_FRONT 48
#define LCD_RGB_VSYNC_PULSE 45
#define LCD_RGB_VSYNC_BACK  13
#define LCD_RGB_VSYNC_FRONT 3

/* ---- IO EXTENSION pins (EXIO0..7) ---- */
#define IOEXT_TOUCH_RST_PIN 1
#define IOEXT_BL_EN_PIN     2
#define IOEXT_LCD_RST_PIN   3
#define IOEXT_SD_CS_PIN     4
#define IOEXT_USB_SEL_PIN   5   /* low = USB on GPIO19 / 20, high = CAN */
#define IOEXT_LCD_VDD_PIN   6
/* Levels at boot: everything high (Waveshare's default) except the
 * USB / CAN select, so the native USB port reaches the USB PHY ("SD
 * card via USB", "Sync via browser"), and the backlight, which
 * display_init() switches on. */
#define IOEXT_BOOT_LEVELS   ((uint8_t)(0xFF & ~(1u << IOEXT_USB_SEL_PIN) & \
                                       ~(1u << IOEXT_BL_EN_PIN)))
/* The PWM register dims (0 = full brightness); Waveshare's examples
 * never write more than 97 % of 255, so the screen never goes black
 * while the backlight is enabled. */
#define IOEXT_PWM_MAX_DIM_PCT 97

/* ---- Battery: 1:3 divider into the expander's 10-bit, 3.3 V ADC ---- */
#define IOEXT_BATT_MV(raw)  ((int)((raw) * 3 * 3300 / 1023))

/* ---- MicroSD: SDMMC 1-bit; D3 / CS is EXIO4, held high ---- */
#define SD_CLK_PIN      12
#define SD_CMD_PIN      11
#define SD_D0_PIN       13

/* ---- I2C: touch, IO EXTENSION ---- */
#define I2C_SDA_PIN     8
#define I2C_SCL_PIN     9

/* GT911: INT on GPIO4, RST on EXIO1. waveshare_touch_lcd_7b.cpp resets it with INT held
 * LOW so it answers at 0x5D, then touchscreen_init() takes INT as an
 * input; TOUCH_RST_PIN is -1 (no GPIO reset). */
#define TOUCH_I2C_ADDR  0x5D
#define TOUCH_INT_PIN   CONFIG_DRAFTLING_TOUCH_INT_GPIO
#define TOUCH_RST_PIN   CONFIG_DRAFTLING_TOUCH_RST_GPIO
#define TOUCH_NATIVE_W  1024
#define TOUCH_NATIVE_H  600
#define TOUCH_SWAP_XY   0
#define TOUCH_MIRROR_X  0
#define TOUCH_MIRROR_Y  0

/* The battery is read through the expander (battery_init_external()). */
#define BATT_ADC_PIN    -1
#define BATT_EN_PIN     -1
#define BATT_DIVIDER    1

/* No wake button: GPIO0 (BOOT) is the panel's G3 data line. The device
 * wakes by RESET. */
#define WAKEUP_GPIO_NUM CONFIG_DRAFTLING_WAKEUP_GPIO
