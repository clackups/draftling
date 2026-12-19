#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>

/*
 * User-selectable e-paper refresh method on boards whose backend has
 * two (CONFIG_DRAFTLING_DISPLAY_FAST_REFRESH_OPTION: the
 * epd_ssd1677_quick.h and epd_uc8179_quick.h boards and the Elecrow
 * CrowPanel 5.79"): "standard" or "fast". F1 -> Settings -> Display ->
 * "Refresh". Until the user picks one, fast on
 * CONFIG_DRAFTLING_EPD_FAST_REFRESH_DEFAULT boards (all of these), else
 * standard.
 *
 * FROZEN for the life of the session, like display_flip.h: main.cpp
 * calls display_refresh_mode_init() before display_init(), and the
 * backend reads display_refresh_fast() once there, so the panel runs
 * one method from its first refresh on. A change takes effect after a
 * restart, offered by the Settings UI.
 */
void display_refresh_mode_init(void);

/* Frozen session value: true = fast method. */
bool display_refresh_fast(void);

/* Persist a new value for the next boot; does not change
 * display_refresh_fast() this session. */
void display_refresh_set_fast(bool fast);

/* Raw NVS value (the next boot's), for the Settings UI. */
bool display_refresh_get_pending_fast(void);

/*
 * Ink colour of black / white / red panels (F1 -> Settings -> Display
 * -> "Ink", NVS key "redink" in the same namespace, black by default):
 * with red the backend draws ink in red, which only the panel's own
 * slow three-colour refresh can do, so it uses that for every update
 * and the fast method is off. Frozen like the refresh method: read by
 * display_refresh_mode_init().
 */
bool display_ink_red(void);
void display_ink_set_red(bool red);
bool display_ink_get_pending_red(void);

/* Whether the panel can show red ink; false unless the backend says so
 * (weak default). Valid after display_init(). */
bool display_red_ink_supported(void);

/* Implemented by the display backend: whether the panel fitted has the
 * fast method (the reTerminal Sticky: only the SSD1677, not the
 * SSD2677). Valid after display_init(). */
bool display_fast_refresh_supported(void);

#ifdef __cplusplus
}
#endif
