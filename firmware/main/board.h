#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "driver/i2c_master.h"
#include "esp_err.h"
#include "touchscreen.h"

/*
 * Board-specific code.
 *
 * main.cpp holds what the boards have in common. Whatever only one
 * board (or one family of boards) needs is in main/boards/<board>.cpp,
 * which defines `board_ops`: the hooks app_main() calls at fixed points
 * of the boot, listed here in the order they are called. A hook left
 * NULL does nothing, unless noted otherwise. Boards that need no hook
 * at all use main/boards/default.cpp; main/CMakeLists.txt picks the
 * source file.
 */
typedef struct {
    /* First thing in app_main(), before NVS and the first log line:
     * power latches, pads held through deep sleep. */
    void (*early_init)(void) = nullptr;

    /* Settings are loaded; supplies, resets and shared chip-selects to
     * be set before the shared I2C bus is created. */
    void (*power_on)(void) = nullptr;

    /* The shared I2C bus exists (only on boards where main.cpp creates
     * one; NULL when that failed): expanders and power-management chips
     * the display needs. */
    void (*i2c_ready)(i2c_master_bus_handle_t bus) = nullptr;

    /* Right before / after display_init(). */
    void (*before_display)(void) = nullptr;
    void (*after_display)(void) = nullptr;

    /* Starts the battery monitor instead of main.cpp's choice by the
     * CONFIG_DRAFTLING_BATTERY_* flags. 0 = started. */
    int (*battery_init)(void) = nullptr;

    /* Right before the MicroSD card is mounted (not with documents in
     * internal flash), and after the storage is mounted (or failed). */
    void (*before_sd)(void) = nullptr;
    void (*after_sd)(void) = nullptr;

    /* Radio co-processor, before anything uses Bluetooth or WiFi. */
    void (*radio_init)(void) = nullptr;

    /* The board's own attachable keyboard. True when it is there: a
     * wired keyboard, so Bluetooth stays off. */
    bool (*keyboard_init)(void) = nullptr;

    /* USB host PHY, VBUS and library, where the board's BSP owns them
     * (CONFIG_DRAFTLING_USB_HOST_BSP_MANAGED). */
    esp_err_t (*usb_host_start)(void) = nullptr;

    /* Right before touchscreen_init(), with everything filled in from
     * the board header: change what differs, reset the controller. */
    void (*touch_config)(touchscreen_config_t *tcfg) = nullptr;

    /* Standby's pre-sleep hook. NULL = pre_sleep_autosave(); a board's
     * own hook calls that first. */
    void (*pre_sleep)(void) = nullptr;

    /* The board's buttons, once standby is ready. main.cpp also polls
     * the wake button (2 s hold = forget all keyboards) unless
     * own_wakeup_button is set, i.e. buttons_init() serves it. */
    void (*buttons_init)(void) = nullptr;
    bool own_wakeup_button = false;

    /* A short press of the wake button main.cpp polls (esp_timer
     * task). */
    void (*wakeup_short_press)(void) = nullptr;
} board_ops_t;

extern const board_ops_t board_ops;

/* ---- Helpers for the board files (board_common.cpp) ---- */

/* Save every open document and the session, wipe an e-paper panel. */
void pre_sleep_autosave(void);

/* Press and release one key, as if typed on a keyboard: how the board
 * buttons (page turn, Esc, F1, ...) drive the editor. */
void inject_key(uint8_t keycode);

#if defined(CONFIG_DRAFTLING_LIGHT_SLEEP) && defined(CONFIG_DRAFTLING_NATIVE_USB_PORT)
/* Stay awake for 10 s, so that a computer on the USB port can find the
 * device. btn_update() calls it. */
void light_sleep_pause_for_usb(void);
#endif

/* wakeup_short_press of boards whose wake button is labelled Power. */
void board_power_button_sleep(void);

/* Poll period and long-press threshold shared by the board button
 * pollers. */
#define BTN_POLL_PERIOD_MS    30
/* The period while no button is pressed: every poll ends a light
 * sleep. */
#if defined(CONFIG_DRAFTLING_LIGHT_SLEEP)
#define BTN_IDLE_PERIOD_MS    60
#else
#define BTN_IDLE_PERIOD_MS    BTN_POLL_PERIOD_MS
#endif
#define BTN_LONG_PRESS_MS     2000
#define BTN_LONG_PRESS_TICKS  (BTN_LONG_PRESS_MS / BTN_POLL_PERIOD_MS)

/* Debounced button sampled every BTN_POLL_PERIOD_MS (active low, the
 * caller passes the sampled "is pressed"). A change of state counts
 * after `samples` consecutive samples agree. btn_update() returns
 * BTN_EV_LONG once when the button has been held for long_ticks samples
 * (0 = no long press), and BTN_EV_SHORT on a release that came before
 * that. */
typedef struct {
    bool down;
    int  stable;
    int  hold;
    bool long_fired;
} btn_state_t;

typedef enum { BTN_EV_NONE, BTN_EV_SHORT, BTN_EV_LONG } btn_event_t;

btn_event_t btn_update(btn_state_t *b, bool raw_down, int samples, int long_ticks);

/* Calls poll, which samples buttons with btn_update(), every
 * BTN_POLL_PERIOD_MS on the esp_timer task (BTN_IDLE_PERIOD_MS while
 * btn_update() saw no button pressed). At most BTN_POLLERS_MAX. */
#define BTN_POLLERS_MAX 4
void btn_poll_start(void (*poll)(void *arg));

/* A row of buttons that each inject one key on release (no long
 * press). */
typedef struct { int pin; uint8_t keycode; } btn_key_t;

void btn_keys_poll(const btn_key_t *keys, btn_state_t *st, int n, int samples);
