#pragma once

/*
 * The user's keymap for the matrix keyboard, read from keyboard.json
 * (MicroJournal Rev.6 and Rev.8, in the format of the upstream Micro
 * Journal firmware's editor keymap):
 *
 *   {
 *     "main":       [ "ESC", "q", "w", ... ],
 *     "main-shift": [ "ESC", "Q", "W", ... ],
 *     "lower":      [ ... ], "lower-shift": [ ... ],
 *     "raise":      [ ... ], "raise-shift": [ ... ],
 *     "alt":        [ ... ], "alt-shift":   [ ... ],
 *     "fn":         [ ... ], "fn-shift":    [ ... ]
 *   }
 *
 * Each array lists the keys in the keyboard's key order (the key
 * numbers of the board header: row * columns + column). "main" is
 * required; LOWER, RAISE, ALT and FN keys select their layer while
 * held. A "-shift" layer is used while Shift is held; without one, the
 * layer's own keys are typed with Shift. A layer that is missing, or a
 * key past the end of a layer's array, falls back to the main layer.
 *
 * An entry is:
 *   - a string of one character (any Unicode character, written in
 *     UTF-8 or as a JSON \uXXXX escape): types it. "\n" is Enter, "\t"
 *     Tab, "\b" Backspace, " " Space;
 *   - a number: 0 = nothing, 8 Backspace, 9 Tab, 10 / 13 Enter, 27
 *     Esc, 127 Delete, 32-126 that ASCII character, 128-255 the
 *     Windows-1252 character (151 = em dash, 233 = e-acute), above 255
 *     a Unicode code point; 1000-1009 (the upstream file shortcuts) do
 *     nothing;
 *   - "" or null: nothing;
 *   - a key name (any case): ESC, MENU (F1, the menu), BACKSPACE, DEL /
 *     DELETE, ENTER / RETURN, TAB, SPACE, INSERT, CAPS_LOCK, LEFT,
 *     RIGHT, UP, DOWN (also LEFT_ARROW ...), HOME, END, PGUP / PAGE_UP,
 *     PGDN / PAGE_DOWN, F1 .. F12; the modifiers SHIFT / LEFT_SHIFT,
 *     RIGHT_SHIFT, CTRL / LEFT_CTRL, RIGHT_CTRL, LEFT_ALT, RIGHT_ALT,
 *     GUI / LEFT_GUI, RIGHT_GUI and the one-shot ONESHOT_CTRL,
 *     ONESHOT_ALT, ONESHOT_SHIFT (tap, then the next key); the layer
 *     keys LOWER, RAISE, ALT, FN; FILE0 .. FILE9 do nothing.
 *
 * Characters of the US layout are sent as its keys (so Ctrl + a
 * letter is a shortcut, and Caps Lock works); others as the custom
 * characters of kb_layout (kb_layout_set_custom_chars()), at most
 * KB_LAYOUT_CUSTOM_KEY_COUNT different ones. The editor uses the US
 * layout while the keymap is loaded.
 */

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Parse the JSON text for a keyboard of nkeys keys. On success returns
 * 0 and installs the keymap (matrix_kbd_set_keymap()) and its custom
 * characters (kb_layout_set_custom_chars()). On failure returns -1,
 * changes nothing and writes the reason (one line) into err. */
int matrix_kbd_json_apply(const char *text, size_t len, char *err, size_t errlen);

/* Read path and matrix_kbd_json_apply() it. err: "keyboard.json not
 * found", ... */
int matrix_kbd_json_load(const char *path, char *err, size_t errlen);

/* Back to the board's keymap; removes the custom characters. */
void matrix_kbd_json_unload(void);

#ifdef __cplusplus
}
#endif
