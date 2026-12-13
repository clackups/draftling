#pragma once

/*
 * The pulse refresh (epd_pulse.h) on SSD1677 panels of 800x480, all
 * addressed the same way (X counting up, Y down from the bottom gate,
 * as epd_ssd1677_quick.h): SolarOS's SSD1677 pulse mode with the Mode 2
 * waveform of Fastwave. See epd_ssd1677_pulse.cpp.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    /* Command byte; parameter bytes, sent before the call returns;
     * frame data, which may be queued (a later command waits). */
    void (*cmd)(uint8_t c);
    void (*param)(const uint8_t *d, size_t n);
    void (*data)(const uint8_t *d, size_t n);
    /* BUSY input, HIGH while the controller is busy. */
    int busy_gpio;
    int width;
    int height;
    /* Drives per changed pixel. */
    int drives;
    /* Clean refresh: false = the standard method's full refresh (0xFC,
     * RED = inverse frame); true = SolarOS's Mode 1 full refresh for
     * the Seeed reTerminal Sticky (0xF7, border 0x01). */
    bool mode1_clean;
    /* Hardware reset and the backend's controller init (booster,
     * driver output, both RAM planes cleared). */
    bool (*reinit)(void);
} epd_ssd1677_pulse_cfg_t;

/* Starts the pulse engine on this controller. False on failure: the
 * backend keeps its standard method. Then: epd_pulse_submit(),
 * epd_pulse_drain(). */
bool epd_ssd1677_pulse_start(const epd_ssd1677_pulse_cfg_t *cfg);

#ifdef __cplusplus
}
#endif
