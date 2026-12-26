#pragma once

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

void editor_ui_init(void);
void editor_ui_refresh(void);
void editor_ui_handle_key(const void *event);
void editor_ui_show_file_browser(void);
void editor_ui_show_editor(void);
void editor_ui_set_status(const char *msg);

/* Ask the editor to enter deep sleep, as Ctrl+P does: with unsaved
 * changes in the open document the Save / Discard / Cancel prompt is
 * shown instead. For a hardware Power button. Safe to call from any
 * task; the request is handled by the UI task. */
void editor_ui_request_sleep(void);

/* Before deep sleep: remember whether a book is being read (the focused
 * pane shows it), so that the next start opens it again where it was
 * left, instead of stopping at the file browser. */
void editor_ui_save_session(void);

/* Save every open document with unsaved changes -- an untitled one with
 * text under a new draft_NNN name in the last project, since nothing
 * else keeps it over a deep sleep or a restart -- and write every
 * cursor sidecar. For the pre-sleep / quit hooks and before a restart.
 * Returns the number of documents that could not be saved. */
int editor_ui_save_all_docs(void);

/* Display a persistent (non-auto-clearing) status message. Used for
 * fatal boot-time errors where the firmware halts and the message
 * must remain on screen until the user resets the device. */
void editor_ui_show_fatal(const char *msg);

/* Tell the user, the next time the file browser shows, how the
 * firmware update before this boot went (main.cpp, from
 * fw_update_boot_done()): ver is the version replaced, or with
 * rolled_back the one that did not start. CONFIG_DRAFTLING_HAS_FW_UPDATE
 * builds only. */
void editor_ui_firmware_update_notice(bool rolled_back, const char *ver);
/* The updater could not install a staged update (why). */
void editor_ui_firmware_update_failed(const char *why);

/* The built-in keyboard (CONFIG_DRAFTLING_HAS_MATRIX_KBD builds): with
 * F1 -> Settings -> Editor -> "Use keyboard.json" on, read the keymap
 * from keyboard.json in the root of the card. main.cpp calls it once
 * the storage is mounted and the keyboard runs, with the LVGL lock
 * held; a missing or broken file is reported when the file browser
 * shows. */
void editor_ui_keyboard_json_init(void);

/* Replace the text on the boot "BLE prompt" screen. Used by main.cpp
 * to delay the "Searching for BLE keyboard..." prompt until after
 * the USB host probe window, so a wired keyboard never sees that
 * message at boot. Safe to call before editor_ui_init() (no-op) and
 * after the BLE prompt screen has been torn down. */
void editor_ui_set_ble_prompt_text(const char *text);

/* Board name shown on the F1 -> "Hardware information" page. The
 * string must stay valid for the life of the program. */
void editor_ui_set_board_name(const char *name);

/* Radio co-processor shown on the "Hardware information" page, for
 * boards whose Wi-Fi / Bluetooth come from a second chip (e.g. "ESP32-C6"
 * and "esp-hosted 3.1.0"). Without a call the section is left out. The
 * strings must stay valid for the life of the program. */
void editor_ui_set_coprocessor(const char *chip, const char *firmware);

/* Boards with CONFIG_DRAFTLING_DISPLAY_RESIZABLE (a window): after the
 * window changed size, the LVGL port asks editor_ui_can_relayout()
 * (false while a dialog, picker or pop-up is open -- ask again later),
 * then sets the LVGL display's new resolution and calls
 * editor_ui_relayout(), both with the LVGL lock held. */
bool editor_ui_can_relayout(void);
void editor_ui_relayout(void);

/* Boards with CONFIG_DRAFTLING_DISPLAY_ROUND_CORNERS (the web client):
 * the host reports which corners of the canvas are rounded corners of
 * the screen (EDITOR_CORNER_* bits; 0 while not in full screen) and
 * how many canvas pixels make one unit of the "Rounded screen corners"
 * setting (CSS pixels in a browser), x 1000. With the LVGL lock held.
 * False while a dialog keeps the screens from being laid out again:
 * call again later. editor_host_corners_changed() (weak, no-op) tells
 * the host the setting (0 = off) at start and on every change. */
enum {
    EDITOR_CORNER_TOP_LEFT     = 1,
    EDITOR_CORNER_TOP_RIGHT    = 2,
    EDITOR_CORNER_BOTTOM_LEFT  = 4,
    EDITOR_CORNER_BOTTOM_RIGHT = 8,
};
bool editor_ui_set_screen_corners(unsigned mask, int px_per_unit_milli);
void editor_host_corners_changed(int size);

/* Boards with CONFIG_DRAFTLING_DISPLAY_HOST_ROTATE (the web client): the
 * host turns the screen. editor_host_rotation_changed() (weak, no-op)
 * tells it Settings -> Display -> Orientation (EDITOR_ORIENT_*) and
 * Rotate 180 at start and on every change; the host then reports the
 * new size as for a resized window. */
enum {
    EDITOR_ORIENT_AS_SCREEN = 0,
    EDITOR_ORIENT_LANDSCAPE = 1,
    EDITOR_ORIENT_PORTRAIT  = 2,
};
void editor_host_rotation_changed(int orient, bool rotate180);

/* Call before editor_ui_init(): name the modifier keys the way a Mac or
 * iOS keyboard labels them in hints and help ("Cmd+", "Opt+" for the
 * Ctrl+ and Alt+ shortcuts). Only with CONFIG_DRAFTLING_WEB_PAGE. */
void editor_ui_set_mac_key_names(bool on);

/* Files changed on the SD card behind the editor's back (the web
 * client's Files panel uploaded one): reload the open documents of
 * path (unless they have unsaved changes; path may be NULL) and list
 * the file browser's folder again. Call with the LVGL lock held. */
void editor_ui_files_changed(const char *path);

/* The host's desktop clipboard (the Linux program; on a device the
 * editor's weak defaults do nothing). Ctrl+C / Ctrl+X hand the copied
 * text to editor_host_clipboard_set() (NULL: the copy is not in
 * memory, give the clipboard up). Ctrl+V asks
 * editor_host_clipboard_request(): false means "use the editor's own
 * clipboard" (Draftling owns the host's, or it has no text); true
 * means the text follows through editor_ui_host_clipboard_text()
 * (NULL: there was none), called with the LVGL lock held. All three
 * run on the LVGL thread. */
void editor_host_clipboard_set(const char *text, size_t len);
bool editor_host_clipboard_request(void);
void editor_ui_host_clipboard_text(const char *text, size_t len);

#ifdef __cplusplus
}
#endif
