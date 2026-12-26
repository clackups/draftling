#pragma once

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Panel size in pixels, before the screen margins and the rotation.
 *
 * CONFIG_DRAFTLING_DISPLAY_WIDTH / HEIGHT unless the board changes it
 * at boot: on a board with several display modules of different sizes
 * (CONFIG_DRAFTLING_DISPLAY_SWITCHABLE, e.g. the WKS ESP32-S31 CB)
 * the board code calls display_panel_set_size() with the size of the display
 * type in use (display_type_get()) right after display_type_init(),
 * before anything sizes the LVGL display, the touch frame or the
 * editor's screen from it. Like the display type it is frozen for the
 * session. main/app_config.h's DISPLAY_WIDTH / DISPLAY_HEIGHT read it.
 */
void display_panel_set_size(int width, int height);
int display_panel_width(void);
int display_panel_height(void);

#ifdef __cplusplus
}
#endif
