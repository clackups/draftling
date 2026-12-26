#pragma once
/* ----- Zerowriter Ink -----
 *
 * github.com/zerowriter/zerowriter_ink. The display unit is a Soldered
 * Inkplate 5 Gen2 made for Zerowriter (design/src/Zerowriter Inkplate 5
 * Gen2, v1.2.0; pins below from its KiCad PCB): ESP32-WROVER (4 MB
 * flash, 8 MB PSRAM, 4 MB of it mapped), 5.2" 1280x720 ED052TC4 e-paper,
 * TPS65186 e-paper power IC (I2C 0x48), PCAL6416A IO expander (I2C
 * 0x20), PCF85063A RTC, BQ25306 charger, CH340C USB-UART.
 *
 * The panel lines belong to the in-tree epdiy board definition
 * (components/display/epd_board_inkplate5v2.c): data D0-D7 = GPIO 4, 5,
 * 18, 19, 23, 25, 26, 27, CL = GPIO0 (through a buffer), LE = GPIO2,
 * CKV = GPIO32, SPH = GPIO33; OE, GMODE, SPV, WAKEUP, PWRUP, VCOM_CTRL on
 * expander port 0 (P0_0 .. P0_5), the TPS65186's INT / PWR_GOOD on P0_6
 * / P0_7. Expander port 1 is used here (zerowriter_ink.cpp, IOEXP_* below).
 *
 * The keyboard (design/zw_keyboard, src/keyboard) is an ESP32 of its own
 * that scans a 5 x 14 matrix and writes one byte per key at 921600 baud
 * into the display board's RXD0 (GPIO3), where the CH340C's TXD also
 * arrives through 1 kohm: key numbers 0..60 for a press (and its
 * repeats), 240..247 for Shift / Ctrl / Alt / Meta down and up. No key
 * releases for the other keys. components/matrix_kbd reads it on UART1
 * (RX on GPIO3 through the GPIO matrix), so the console keeps UART0 TX
 * at 115200.
 *
 * Included by main/app_config.h when CONFIG_DRAFTLING_MODEL_ZEROWRITER_INK
 * is selected.
 */

#define BOARD_NAME      "Zerowriter Ink"

/* I2C: TPS65186, PCAL6416A, PCF85063A, the qwiic connector. */
#define I2C_SDA_PIN     21
#define I2C_SCL_PIN     22

/* PCAL6416A port 1 (P1_0 .. P1_7 = bits 0..7 of the port-1 registers;
 * the expander is register-compatible with the PCA9555 for inputs,
 * outputs and directions). Port 0 belongs to the epdiy board file. */
#define IOEXP_I2C_ADDR      0x20
#define IOEXP_BATT_EN_BIT   1   /* P1_1: battery divider on (HIGH) */
#define IOEXP_SD_PWR_BIT    2   /* P1_2: MicroSD supply on (LOW; pulled up) */

/* MicroSD on HSPI (the ESP32's SPI2 IOMUX pins). The card's supply is
 * switched by IOEXP_SD_PWR_BIT. GPIO12 (MISO) is the ESP32's flash-
 * voltage strap; the card is unpowered at reset, so it reads LOW. */
#define SD_SPI_HOST_NUM SPI2_HOST
#define SD_SPI_MOSI_PIN 13
#define SD_SPI_MISO_PIN 12
#define SD_SPI_SCK_PIN  14
#define SD_SPI_CS_PIN   15
#define SD_EN_PIN       -1

/* Battery: 1:2 divider (2 x 100 kohm) into GPIO35 (ADC1 channel 7),
 * connected by IOEXP_BATT_EN_BIT. */
#define BATT_ADC_PIN    35
#define BATT_EN_PIN     -1
#define BATT_DIVIDER    2

/* WAKE button (SW3) on GPIO36, external 100 kohm pull-up, active LOW:
 * the deep-sleep wake source (EXT0) and the 2 s forget-keyboards hold. */
#define WAKEUP_GPIO_NUM 36

/* ---- Keyboard ---- */

#include "matrix_kbd.h"
#define KBD_UART_NUM    1
#define KBD_UART_RX_PIN 3
#define KBD_UART_BAUD   921600

/* Byte -> key number: a key number byte (0..60) is a tap of that key;
 * the modifier bytes are a press / release of the modifier's key
 * number (both Shift keys send the same bytes, key 41). */
#define KBD_ROWS 4
#define KBD_COLS 16          /* 64 key numbers, 0..60 used */
#define KBD_KEY_SHIFT 41
#define KBD_KEY_CTRL  53
#define KBD_KEY_ALT   54
#define KBD_KEY_META  55

/* Keymap. Key numbers as in the Zerowriter's own keymap.json
 * (utils/keymaps/keymap.json):
 *
 *   0   `  1  2  3  4  5  6  7  8  9  0  -  =  Backspace(13)
 *   14  Tab q  w  e  r  t  y  u  i  o  p  [  ]  \(27)
 *   28  Caps a  s  d  f  g  h  j  k  l  ;  '  Enter(40)
 *   41  Shift z  x  c  v  b  n  m  ,  .  /  Shift(52)
 *   53  Ctrl  54 Alt  55 Meta  56 Space  57 Left  58 Up  59 Down  60 Right
 *
 * The keyboard has no Esc, function keys or Delete: Meta is a layer
 * (Fn) that adds them -- Meta + ` = Esc, Meta + 1..0 / - / = = F1..F12,
 * Meta + Backspace = Delete, Meta + Left / Right = Home / End, Meta +
 * Up / Down = Page Up / Page Down. HARDWARE.md has the user's table; keep the two in
 * step. */
#define K(x)  MKBD_KC(x)
#define TR    MKBD_TRANS
#define NO    MKBD_NONE
static const uint16_t KBD_LAYERS[2][KBD_ROWS * KBD_COLS] = {
    {
        /* 0..13 */
        K(0x35), K(0x1E), K(0x1F), K(0x20), K(0x21), K(0x22), K(0x23),
        K(0x24), K(0x25), K(0x26), K(0x27), K(0x2D), K(0x2E), K(0x2A),
        /* 14..27 */
        K(0x2B), K(0x14), K(0x1A), K(0x08), K(0x15), K(0x17), K(0x1C),
        K(0x18), K(0x0C), K(0x12), K(0x13), K(0x2F), K(0x30), K(0x31),
        /* 28..40 */
        K(0x39), K(0x04), K(0x16), K(0x07), K(0x09), K(0x0A), K(0x0B),
        K(0x0D), K(0x0E), K(0x0F), K(0x33), K(0x34), K(0x28),
        /* 41..52 */
        MKBD_MOD(KB_MOD_LSHIFT), K(0x1D), K(0x1B), K(0x06), K(0x19), K(0x05),
        K(0x11), K(0x10), K(0x36), K(0x37), K(0x38), MKBD_MOD(KB_MOD_RSHIFT),
        /* 53..60 */
        MKBD_MOD(KB_MOD_LCTRL), MKBD_MOD(KB_MOD_LALT), MKBD_LAYER(1), K(0x2C),
        K(0x50), K(0x52), K(0x51), K(0x4F),
        /* 61..63 */
        NO, NO, NO,
    },
    {
        /* Meta layer */
        K(0x29), K(0x3A), K(0x3B), K(0x3C), K(0x3D), K(0x3E), K(0x3F),
        K(0x40), K(0x41), K(0x42), K(0x43), K(0x44), K(0x45), K(0x4C),
        TR, TR, TR, TR, TR, TR, TR, TR, TR, TR, TR, TR, TR, TR,
        TR, TR, TR, TR, TR, TR, TR, TR, TR, TR, TR, TR, TR,
        TR, TR, TR, TR, TR, TR, TR, TR, TR, TR, TR, TR,
        TR, TR, TR, TR,
        K(0x4A), K(0x4B), K(0x4E), K(0x4D),
        NO, NO, NO,
    },
};
#define KBD_SHIFT_LAYER NULL
#undef K
#undef TR
#undef NO
