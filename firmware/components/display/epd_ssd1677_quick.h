#pragma once

/*
 * Quick ("fast") refresh for SSD1677 e-paper panels, after XType
 * (github.com/arussellturner/XType, MIT licensed, src/Hw.cpp): short
 * custom waveforms on the window of the frame that changed, with the
 * analog rails kept up while writing. Used by the SSD1677 backends of
 * 800x480 panels (all addressed the same way: X counting up, Y down
 * from the bottom gate) when the user picks "Refresh: fast" (F1 ->
 * Settings -> Display, display_refresh_mode.h).
 *
 * The engine owns what the glass shows (its own copy of the frame) and
 * talks to the controller through the backend's SPI functions. It
 * runs from the LVGL task: display_flush() and the engine's own LVGL
 * timer (settle pass, rails off, idle deep sleep).
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    /* Command byte; parameter bytes, sent before the call returns
     * (they may be on the stack); frame data, which may be queued (a
     * later command waits for it), so it must stay valid until the
     * next command. */
    void (*cmd)(uint8_t c);
    void (*param)(const uint8_t *d, size_t n);
    void (*data)(const uint8_t *d, size_t n);
    /* BUSY input, HIGH while the controller is busy. */
    int busy_gpio;
    /* Panel size in pixels; width a multiple of 8. */
    int width;
    int height;
    /* Frames (20 ms each) of the typing waveform. */
    int type_frames;
    /* Hardware reset and controller init (the backend's own, ending
     * with both RAM planes cleared), used to wake the controller from
     * the deep sleep the engine puts it in when idle. NULL: the engine
     * only switches the rails off when idle. */
    bool (*reinit)(void);
} epd_quick_cfg_t;

/* Allocates the engine's buffers (PSRAM). False on failure: the
 * backend then keeps its standard method. */
bool epd_quick_init(const epd_quick_cfg_t *cfg);

/* Shows fb (row-major, 1 bpp, 1 = white): the changed window with the
 * typing waveform, a large change with the panel's own partial
 * waveform, or a clean full refresh: with full (Ctrl+R, a repaint
 * after display_clear()), for the first update and once enough quick
 * updates piled up. Starts the update and
 * returns; the next call waits for it. */
void epd_quick_show(const uint8_t *fb, bool full);

/* Before the backend puts the controller into deep sleep: waits for
 * the update, runs a pending settle pass and switches the rails off.
 * Returns true when the controller is already in deep sleep (the
 * backend then sends nothing more). */
bool epd_quick_prepare_sleep(void);

#ifdef __cplusplus
}
#endif
