#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

/* Default standby timeout in seconds (10 minutes). 0 = disabled. */
#define STANDBY_DEFAULT_TIMEOUT_SEC  600

/*
 * Initialize standby manager.
 * Loads timeout from NVS and starts the inactivity timer.
 * Must be called after nvs_flash_init().
 */
void standby_init(void);

/*
 * Reset the inactivity timer.
 * Call this on every keyboard event or user activity.
 */
void standby_reset_timer(void);

/*
 * Get/set the standby timeout in seconds.  0 = disabled.
 * set persists the value in NVS.
 */
uint32_t standby_get_timeout(void);
void     standby_set_timeout(uint32_t seconds);

/*
 * Register a callback invoked just before entering deep sleep.
 * Use this to auto-save editor state or perform other cleanup.
 * Only one callback is supported; a later call replaces the previous one.
 */
typedef void (*standby_pre_sleep_cb_t)(void);
void standby_set_pre_sleep_cb(standby_pre_sleep_cb_t cb);

/*
 * Keep the device awake while inhibited: the inactivity and
 * no-keyboard timers do nothing and standby_enter_sleep() returns at
 * once, so every sleep request (Ctrl+P, power buttons) is ignored.
 * Clearing the inhibit restarts the inactivity timer.
 */
void standby_set_inhibit(bool inhibit);

/*
 * Keep the device from sleeping on its own: while set, the inactivity
 * and no-keyboard timers do nothing, but standby_enter_sleep() still
 * works, so Ctrl+P and the power buttons put the device to sleep.
 * Clearing it restarts the inactivity timer. Used by the editor's
 * Ctrl+T writing timer.
 */
void standby_set_idle_inhibit(bool inhibit);

/*
 * busy() is asked when the inactivity or no-keyboard timer runs out;
 * while it says true (a Git sync) the timer starts over instead of the
 * device going to sleep. Called on the esp_timer task.
 */
void standby_set_busy_cb(bool (*busy)(void));

/*
 * Enter deep sleep immediately (unless inhibited, see above).
 * On Waveshare RLCD: wakes on GPIO18 low.
 * If a pre-sleep callback is registered it is invoked first.
 * Called on the esp_timer task (timers, button pollers) it returns at
 * once and a task of its own does the work: that stack is too small.
 */
void standby_enter_sleep(void);

/**
 * Display-off standby (CONFIG_DRAFTLING_STANDBY_DISPLAY_OFF): if the
 * display is off, turn it on again and return true -- the caller then
 * drops the input that woke it (a key press, a tap). Returns false
 * otherwise, and always on builds that deep-sleep. Call on the LVGL
 * task.
 */
bool standby_wake(void);

/* Boards with CONFIG_DRAFTLING_HAS_QUIT (the Linux application) only:
 * run the pre-sleep hook (saves every document) and end the program.
 * Does not return. The F1 menu's "Quit Draftling" calls it. */
void standby_quit(void);

#ifdef __cplusplus
}
#endif
