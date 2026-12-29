#pragma once

/*
 * Pulse refresh engine for e-paper controllers with custom waveforms:
 * the pulse mode of SolarOS (github.com/nilseuropa/solar_os, commit
 * e2e415f, Apache-2.0: src/drivers/epd_pixel_budget.c and
 * src/services/solar_os_epd.c), reimplemented. The engine keeps the
 * per-pixel drive budget, the drive-mask window and the worker task;
 * the controller is driven through the backend's callbacks
 * (epd_pulse_ops_t). See epd_pulse.cpp.
 *
 * One engine per firmware (one panel): the backend calls
 * epd_pulse_start() from display_init() and then hands every frame to
 * epd_pulse_submit(); only the worker task talks to the controller
 * until epd_pulse_drain().
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    /* Frame size in pixels (row-major, 1 bpp, MSB = leftmost pixel,
     * 1 = white); width a multiple of 8. */
    int width;
    int height;
    /* Drives each pixel whose target changes gets (1..31). */
    int drives;
    /* The same for a pixel that turns white, when the panel needs more
     * to erase than to draw (0: drives). */
    int drives_white;
    /* The drive-mask window's rows start and end on multiples of this
     * (1 or 8). */
    int row_align;
    /* Write the whole mask before every activation instead of the
     * changed window when it changes: for a panel on which repeated
     * windows leave edge artifacts. */
    bool full_mask;
    /* Keep the analog rails on for this long after the last drive, so
     * the next key does not wait for them (0: off at once). */
    int idle_ms;
    /* Run the worker on core 1 above the LVGL task's priority: for a
     * panel the CPU scans itself, where a preempted scan is a longer
     * drive. Its activate() must sleep now and then. */
    bool own_core;
    /* Show every large change (over 1/6 of the frame) with a clean
     * refresh, not only when one is due. */
    bool clean_large;
    /* Optional: settle() runs once settle_ms after the last drive, or
     * after settle_frames changed frames without such a pause (0: only
     * after a pause). */
    int settle_ms;
    int settle_frames;
    /* Loads the custom waveform (after a clean refresh, which leaves
     * the controller with its OTP one). */
    void (*load)(void);
    /* Writes the drive mask of byte columns [c0, c1] and rows [y0, y1]:
     * a pixel with cur = 1, drv = 1 is driven white, cur = 0, drv = 1
     * black, drv = 0 not at all. cur and drv are frame-sized, stay
     * valid until the next callback. */
    void (*write_mask)(const uint8_t *cur, const uint8_t *drv,
                       int c0, int c1, int y0, int y1);
    /* Optional: how many drives the next activation counts as (1 if
     * NULL), with `pending` pixels to drive: when updating their
     * budgets takes longer than a drive, a few long activations are
     * quicker than many short ones. activate() must then drive that
     * long; a divisor of drives (and drives_white) fits best. */
    int (*units)(size_t pending);
    /* One drive of the mask in RAM; waits for it. False when the panel
     * did not answer (its power state is then unknown: forget it). */
    bool (*activate)(void);
    /* Analog rails off, if on. */
    void (*power_off)(void);
    /* Clean refresh of frame with the controller's OTP waveform,
     * leaving both RAM planes (or the previous-frame buffer) holding
     * it. The frame stays valid until the next callback. */
    void (*clean)(const uint8_t *frame);
    /* Touches up the panel, which shows (or is being driven to) frame;
     * may leave the rails on, power_off() follows. */
    /* pause: after a typing pause, not between frames. */
    void (*settle)(const uint8_t *frame, bool pause);
} epd_pulse_ops_t;

/* Allocates the engine's buffers (PSRAM) and starts the worker. False
 * on failure: the backend keeps its standard method. */
bool epd_pulse_start(const epd_pulse_ops_t *ops);

/* Hands fb over (copied); clean: show it with a clean refresh. */
void epd_pulse_submit(const uint8_t *fb, bool clean);

/* The same when only rows [y0, y1] changed since the last submit: the
 * others are neither copied nor compared. */
void epd_pulse_submit_rows(const uint8_t *fb, bool clean, int y0, int y1);

/* Waits until every frame handed over is on the glass and the rails
 * are off, then stops the worker (before deep sleep). */
void epd_pulse_drain(void);

#ifdef __cplusplus
}
#endif
