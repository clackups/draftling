#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include "sdkconfig.h"
#if defined(CONFIG_DRAFTLING_DISPLAY_DUAL)
#include "lvgl.h"
#endif

/* width / height: the panel area in physical pixels (pre-rotation).
 * scale: 1, or 2 for the "2x scale" setting (display_scale.h) -- LVGL
 * then renders a (width / 2) x (height / 2) canvas and every pixel is
 * drawn as a 2x2 block. */
void draftling_lvgl_port_init(int width, int height, int rotate_deg, int scale);

#if defined(CONFIG_DRAFTLING_DISPLAY_DUAL)
/* The LVGL display of the second panel (the first one is LVGL's default
 * display). Same size, rotation and scale as the first. */
lv_display_t *draftling_lvgl_port_second_display(void);
#endif

bool draftling_lvgl_port_lock(int timeout_ms);
void draftling_lvgl_port_unlock(void);

#if defined(CONFIG_DRAFTLING_LIGHT_SLEEP)
/* Run the LVGL task now instead of when its next timer is due: called
 * after a key was queued, from any task (not an ISR). The hook runs on
 * the LVGL task, with the lock held, before the LVGL timers. */
void draftling_lvgl_port_wake(void);
void draftling_lvgl_port_set_wake_hook(void (*hook)(void));
#endif

/* Runtime 180-degree display flip. The effective rotation is the
 * build-time base rotation plus an optional 180 degrees; a 180 flip
 * does not change the reported resolution, so it can be toggled live
 * without rebuilding the LVGL widget tree. */
void draftling_lvgl_port_set_flip180(bool flip);

/* Zero both LVGL draw buffers to drop stale rendered pixels after a
 * layout change (e.g. a base-font-size change), so old glyphs are not
 * reused.
 * Call with the LVGL lock held. */
void draftling_lvgl_port_clear_buffers(void);

/* Map a rectangle from LVGL's logical (post-rotation) coordinate space
 * into physical panel coordinates, applying the same transform
 * flush_cb() uses to place each rendered tile -- the 2x scale, the current base
 * rotation, the "Display orientation" portrait setting (folded into
 * the base rotation at boot) and the runtime 180-degree flip all
 * together.
 *
 * display_set_partial_clip() takes a one-shot clip rectangle that is
 * intersected against the dirty bounding box display_push_rgb565()
 * already accumulated in *physical* coordinates (flush_cb maps every
 * pushed tile through this same transform first). A caller outside
 * lvgl_port.cpp that computes a clip rectangle from LVGL widget
 * positions -- which are logical, i.e. pre-rotation -- must map it
 * through here first, or the clip is nonsensical whenever a rotation
 * is in effect (portrait, or a non-zero base/flip rotation): it either
 * intersects to nothing, silently dropping every partial-refresh flush
 * so the panel stops updating until a full, unclipped refresh runs. */
void draftling_lvgl_port_map_to_physical(int x, int y, int w, int h,
                                         int *px, int *py, int *pw, int *ph);

#ifdef __cplusplus
}
#endif
