#pragma once

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Display type of boards that come with one of several display modules
 * the firmware cannot tell apart (CONFIG_DRAFTLING_DISPLAY_SWITCHABLE,
 * e.g. the MicroJournal Rev.8's "type 1" and "type 2" modules, whose
 * panels are write-only). Types are numbered 1 ..
 * CONFIG_DRAFTLING_DISPLAY_TYPES; the display backend documents what
 * each number means, and the board picks the first boot's type with
 * CONFIG_DRAFTLING_DISPLAY_TYPE_DEFAULT. Ctrl+Alt+D in the editor
 * stores the next type (display_type_select_next()) and restarts.
 *
 * Like display_flip.h, the value is FROZEN for the session: main.cpp
 * calls display_type_init() once, before display_init(), and
 * display_type_get() returns that copy. On boards without the option
 * display_type_get() is 1 and display_type_count() is 1.
 *
 * With CONFIG_DRAFTLING_DISPLAY_RESOLUTIONS the types are resolutions of
 * one display, also offered in F1 -> Settings -> Display
 * (display_type_select(), display_resolution_name() in display.h).
 */
void display_type_init(void);

/* Frozen session value, 1 .. display_type_count(). */
int display_type_get(void);

/* True when this boot follows display_type_select_next(), i.e. the
 * display type was just switched (the editor then shows the new type
 * for a moment). */
bool display_type_just_switched(void);

/* Number of display types this board offers (1 = no choice). */
int display_type_count(void);

/* The type stored for the next boot. */
int display_type_get_pending(void);

/* Store a type (1 .. display_type_count()) for the next boot; false when
 * it could not be stored. Does not change display_type_get(). */
bool display_type_select(int type);

/* Store the type after the current one (wrapping) in NVS for the next
 * boot and return it, or 0 when it could not be stored. Does not
 * change display_type_get(). */
int display_type_select_next(void);

#ifdef __cplusplus
}
#endif
