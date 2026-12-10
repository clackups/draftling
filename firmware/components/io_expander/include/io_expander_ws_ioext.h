/*
 * Waveshare "IO EXTENSION" I2C expander driver (EXIO0..EXIO7, a PWM
 * output and a 10-bit ADC input).
 *
 * Used on the Waveshare ESP32-S3-Touch-LCD-7B, where the touch and
 * LCD reset lines, the backlight enable and brightness, the MicroSD
 * card's CS / D3 line, the USB / CAN select and the battery voltage
 * sit behind this chip (a microcontroller programmed by Waveshare,
 * not a CH422G) at 0x24 on the touch I2C bus. Compiled in only when
 * CONFIG_DRAFTLING_HAS_WS_IOEXT is set; on every other board the
 * functions are no-op stubs so callers do not need conditional
 * compilation.
 *
 * Register map (Waveshare's io_extension.c for that board; each
 * write is the register number followed by one data byte, reads send
 * the register number and read the data):
 *   0x02 MODE    1 bit per EXIO, 1 = output
 *   0x03 OUTPUT  output levels
 *   0x04 INPUT   input levels
 *   0x05 PWM     backlight dimming, 0..255; 0 = full brightness
 *   0x06 ADC     battery divider, 16-bit little-endian, 10-bit value
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <esp_err.h>
#include "sdkconfig.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Attach to the chip at 0x24 on an already created driver-NG I2C
 * master bus (i2c_master_bus_handle_t, passed as void*), make every
 * EXIO an output and drive them to init_levels (bit n = EXIO n), so
 * the chip's state left by earlier firmware does not matter.
 * Idempotent.
 *
 * No-op (returns ESP_OK) without CONFIG_DRAFTLING_HAS_WS_IOEXT.
 */
esp_err_t ws_ioext_init(void *i2c_bus, uint8_t init_levels);

/* Drive EXIO<pin> (0..7) high (level = true) or low. Returns
 * ESP_ERR_INVALID_STATE before ws_ioext_init(). */
esp_err_t ws_ioext_set_pin(int pin, bool level);

/* Write the PWM register (0 = full brightness, 255 = darkest). */
esp_err_t ws_ioext_set_pwm(uint8_t value);

/* Read the 10-bit ADC (0..1023) into *raw. */
esp_err_t ws_ioext_read_adc(uint16_t *raw);

#ifdef __cplusplus
}
#endif
