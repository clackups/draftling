# Your own keyboard layout: keyboard.json

On the Micro Journal Rev.6 and Rev.8, the built-in keyboard can take its
keys from a file, `keyboard.json`, as with the Micro Journal firmware. The
file has the same format as that firmware's editor key map, so a
`keyboard.json` made for it works in Draftling too.

## Turning it on

1. Put `keyboard.json` in the top folder of the SD card (Rev.6) or of the
   internal storage (Rev.8; copy it with the web file server or Sync via
   browser), next to the project folders.
2. F1 -> Settings -> Editor -> "Use keyboard.json": on. It takes effect at
   once.

The file is read when the setting is turned on and at every start. After
changing the file, turn the setting off and on again, or restart.

If the file is missing or has a mistake, Draftling says so (with the line
of the mistake) and the keyboard keeps its built-in keys, with the
US-English layout. "Use keyboard.json: on (not loaded)" in Settings means
that.

While the setting is on, the keyboard types only what the file says: the
keyboard layouts (Ctrl+L, F1 -> Settings -> Keyboard -> Active layouts)
are not used. They come back when the setting is turned off.

## The format

```json
{
  "main":       [ "ESC", "q", "w", "e", ... ],
  "main-shift": [ "ESC", "Q", "W", "E", ... ],
  "lower":      [ ... ],
  "lower-shift":[ ... ]
}
```

Each list names what the keys do, in the order of the keys on the
keyboard: left to right, top row first.

- Rev.6: 48 keys, 12 per row.
- Rev.8: 69 keys (Esc, the number row, Backspace and Del are the first 15;
  the bottom row ends with Home, Left, Down, Right), plus a 70th entry for
  the optional rotary knob's push.

The layers:

- `main` is required: the keys as they are.
- `lower`, `raise`, `alt` and `fn` are used while a `LOWER`, `RAISE`,
  `ALT` or `FN` key is held.
- A layer with `-shift` (`main-shift`, `lower-shift`, ...) is used while
  Shift is held. Without one, the layer's keys are typed with Shift: `q`
  gives `Q`, `1` gives `!`.
- A layer that is missing, or a key after the end of a layer's list, does
  what it does in `main`.

## Keys

| Entry | What it does |
| --- | --- |
| `"q"`, `"Q"`, `";"`, `"\\"`, `"\""` | types that character |
| `"\u00e8"`, or the character itself in UTF-8 | types that character (any character the fonts have) |
| `" "` | Space |
| `"\n"` | Enter |
| `"\t"` | Tab |
| `"\b"` | Backspace |
| `""`, `0`, `null` | nothing |
| `151`, `233`, ... | a numbered character: 32-126 ASCII, 128-255 as on Windows (Alt + 0151 = em dash, 0233 = e-acute), larger numbers a Unicode character |
| `8`, `9`, `10`, `27`, `127` | Backspace, Tab, Enter, Esc, Delete |
| `1000` - `1009`, `"FILE0"` - `"FILE9"` | nothing (the Micro Journal file shortcuts) |
| `"ESC"` | Esc |
| `"MENU"` | F1, the Draftling menu |
| `"BACKSPACE"`, `"DEL"` / `"DELETE"`, `"ENTER"`, `"TAB"`, `"SPACE"`, `"INSERT"`, `"CAPS_LOCK"` | those keys |
| `"LEFT"`, `"RIGHT"`, `"UP"`, `"DOWN"` (or `"LEFT_ARROW"`, ...) | arrows |
| `"HOME"`, `"END"`, `"PGUP"` / `"PAGE_UP"`, `"PGDN"` / `"PAGE_DOWN"` | those keys |
| `"F1"` - `"F12"` | function keys (F2 rename, F10 help, ...) |
| `"SHIFT"`, `"RIGHT_SHIFT"` | Shift |
| `"CTRL"` / `"LEFT_CTRL"`, `"RIGHT_CTRL"` | Ctrl, held |
| `"LEFT_ALT"`, `"RIGHT_ALT"` | Alt, held |
| `"GUI"` / `"LEFT_GUI"`, `"RIGHT_GUI"` | the Windows key |
| `"ONESHOT_CTRL"`, `"ONESHOT_ALT"`, `"ONESHOT_SHIFT"` | press and let go, then press the next key: as if the modifier were held for it |
| `"LOWER"`, `"RAISE"`, `"ALT"`, `"FN"` | use that layer while held |

Key names may be written in any case. Note that `"ALT"` is the `alt`
layer, as in the Micro Journal firmware; the Alt key itself is
`"LEFT_ALT"`.

In a `-shift` layer, a key that differs from the layer without Shift is
sent without Shift: the Micro Journal default has Left in `main` and Home
in `main-shift`, so Shift + Left is Home. A key that is the same in both
keeps Shift, so Shift + an arrow selects text.

At most 59 different characters outside the US keyboard (accented
letters, dashes, other scripts) can be used in one file.

## Shortcuts

Draftling's shortcuts need Ctrl (Ctrl+S save, Ctrl+O open, Ctrl+P sleep,
...) and Alt (Alt+I file information, ...). The Micro Journal key maps
have no Ctrl key, so give one a place, for example:

- Rev.8: make the bottom row's Ctrl key `"CTRL"` and the left Alt key
  `"LEFT_ALT"` in every layer, and keep `"ALT"` (the layer) on the others.
- Rev.6: put `"ONESHOT_CTRL"` and `"ONESHOT_ALT"` on two keys of the
  `lower` layer, as the built-in keys do (Lower + `-` and Lower + `=`).

Esc leaves the editor and closes dialogs; `"MENU"` opens the F1 menu.

## Example (Rev.6)

The Micro Journal default with Esc, the menu, Ctrl, Alt and Tab where the
built-in Draftling keys have them:

```json
{
  "main": [
    "ESC", "q", "w", "e", "r", "t", "y", "u", "i", "o", "p", "BACKSPACE",
    "\\", "a", "s", "d", "f", "g", "h", "j", "k", "l", ";", "'",
    "SHIFT", "z", "x", "c", "v", "b", "n", "m", ",", ".", "/", "SHIFT",
    "-", "=", "[", "]", "LOWER", " ", " ", "LEFT", "DOWN", "UP", "RIGHT", "\n"
  ],
  "main-shift": [
    "ESC", "Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P", "DEL",
    "|", "A", "S", "D", "F", "G", "H", "J", "K", "L", ":", "\"",
    "SHIFT", "Z", "X", "C", "V", "B", "N", "M", "<", ">", "?", "SHIFT",
    "_", "+", "{", "}", "LOWER", " ", " ", "LEFT", "DOWN", "UP", "RIGHT", "\n"
  ],
  "lower": [
    "MENU", "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "DEL",
    "`", "a", "s", "d", "f", "g", "h", "j", "k", "l", ";", "'",
    "SHIFT", "z", "x", "c", "v", "b", "n", "m", ",", ".", "/", "SHIFT",
    "ONESHOT_CTRL", "ONESHOT_ALT", "TAB", 151, "LOWER", " ", " ", "HOME", "PGDN", "PGUP", "END", "\n"
  ],
  "lower-shift": [
    "MENU", "!", "@", "#", "$", "%", "^", "&", "*", "(", ")", "DEL",
    "~", "A", "S", "D", "F", "G", "H", "J", "K", "L", ":", "\"",
    "SHIFT", "Z", "X", "C", "V", "B", "N", "M", "<", ">", "?", "SHIFT",
    "ONESHOT_CTRL", "ONESHOT_ALT", "TAB", 151, "LOWER", " ", " ", "HOME", "PGDN", "PGUP", "END", "\n"
  ]
}
```

Lower + `]` types an em dash (151).
