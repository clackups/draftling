#pragma once

/*
 * Fast refresh ("Refresh: fast") for UltraChip UC8179 e-paper panels,
 * after the quick update of the XType firmware
 * (github.com/arussellturner/XType, MIT, src/Hw.cpp). See
 * epd_uc8179_quick.cpp. The backend keeps its own init, clean (full)
 * refresh, OTP partial refresh and deep sleep; the engine drives the
 * typing updates with custom LUTs and calls back for the rest.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    /* A command (D/C low) with its parameter bytes, sent before the
     * call returns (n may be 0). */
    void (*param)(uint8_t cmd, const uint8_t *d, size_t n);
    /* Data bytes after a command; may be queued (the next command
     * waits for them). */
    void (*cmd)(uint8_t cmd);
    void (*data)(const uint8_t *d, size_t n);
    int busy_gpio;               /* BUSY_N: LOW while busy */
    int width, height;           /* frame size; width a multiple of 8 */
    bool rows_bottom_first;      /* frame row r is gate height - 1 - r */
    uint8_t psr_custom[2];       /* PANEL_SETTING with REG = 1 */
    uint8_t psr_otp[2];          /* PANEL_SETTING the backend uses */
    uint8_t psr_len;             /* 1 or 2 */
    uint8_t cdi_idle[2];         /* VCOM_DATA_INTERVAL between updates */
    /* POWER_OFF_SEQUENCE (0x03) and GATE_SCAN (0xE1) values the
     * backend's own init uses, re-sent before each update; -1: the
     * backend never sets it, not sent (0xE1 0x02 on a panel set up
     * without it drew every gate twice: double-height text). */
    int pfs;
    int gate_scan;
    int frames;                  /* typing waveform frames at PLL 0x0F */
    int settle_frames;           /* the settle pass's; 0: 16 */
    bool *power_on;              /* the backend's POWER_ON state */
    /* Clean refresh: every pixel re-driven, both RAM planes = fb, the
     * engine's LUT registers and PANEL_SETTING may be changed. */
    void (*clean)(const uint8_t *fb);
    /* Whole-frame OTP partial refresh (OLD holds the shown frame),
     * both planes = fb afterwards. NULL: none (black / white / red
     * panels); windows over 8192 bytes get the custom TypeHold LUT. */
    void (*otp_partial)(const uint8_t *fb);
} epd_uc8179_quick_cfg_t;

/* Call from display_init() (LVGL need not run yet). */
bool epd_uc8179_quick_init(const epd_uc8179_quick_cfg_t *cfg);

/* Shows fb (from display_flush(), on the LVGL task). full: a clean
 * refresh (Ctrl+R, after display_clear()). */
void epd_uc8179_quick_show(const uint8_t *fb, bool full);

#ifdef __cplusplus
}
#endif
