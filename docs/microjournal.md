# Draftling on the Micro Journal

[Micro Journal](https://github.com/unkyulee/micro-journal) is a family
of open-hardware writerdecks by Un Kyu Lee: small, single-purpose writing
machines with a keyboard and a screen. Draftling runs on most of them
and replaces the stock firmware or software. This page explains what
Draftling gives you on each revision and how to install it.

| Revision | What it is | Draftling | Keyboard | Documents |
| --- | --- | --- | --- | --- |
| [Rev.2](#rev2-raspberry-pi) | Raspberry Pi Zero 2 W with a wide 1280x400 screen | the Linux program | the device's USB keyboard | the Pi's SD card |
| [Rev 5.0 / 5.1](#rev-50--51) | ESP32-S3 screen for an external keyboard | firmware `microjournal_rev5` | USB keyboard (hubs work) | MicroSD card |
| [Rev.6](#rev6) | ESP32-S3 with a built-in 48-key keyboard | firmware `microjournal_rev6` (N16R8) or `microjournal_rev6_n8r2` (N8R2) | built-in | MicroSD card |
| [Rev.7](#rev7) | ESP32-S3 with a 4.7" e-paper screen | firmware `microjournal_rev7` | built-in (USB) | MicroSD card |
| [Rev.8](#rev8) | ESP32-S3 with a 4.2" reflective LCD | firmware `microjournal_rev8` (both display types) | built-in | internal flash |

Rev.3 (a phone with a keyboard) and Rev.4 (a keyboard that becomes a
writing device) have no Draftling version.

## What changes compared with the stock firmware

Draftling is a Markdown editor: headings, emphasis and lists are shown
formatted as you type, and you can also write Fountain screenplays and
plain text. On top of that it has:

- projects (one folder per piece of work), split screen with two
  documents side by side, find and replace, word counts, a writing
  timer and a word goal (Ctrl+T);
- Git synchronization with any Git server over WiFi, with a commit
  history kept on the device ([docs/git-sync.md](git-sync.md));
- Sync via browser: copy files to and from a computer over USB in a web
  browser, where the board's USB port allows it
  ([docs/sync-via-browser.md](sync-via-browser.md));
- 25 keyboard layouts in the default firmware, and language packs for
  Japanese, Korean and Vietnamese, Chinese and the Indic scripts
  ([docs/language-packs.md](language-packs.md));
- an EPUB book viewer, for notes next to a book in the split screen.

F1 opens the menu and F10 the help page, which lists every shortcut.
The [README](../README.md) describes the editor in full.

**Documents.** Draftling keeps one folder per project on the card (or
in the internal storage). Files the stock firmware left in the root of
the card are offered for moving into a project the first time
Draftling starts; nothing is deleted.

## Installing the firmware (Rev 5 to Rev.8)

The easiest way is the web flasher, https://flasher.draftling.art/, in
Chrome or Edge on a computer: pick the revision, connect the device
with a USB cable, and click Install. The
[BUILDING.md](../BUILDING.md) guide explains how to build the firmware
yourself (`idf.py --preset microjournal_rev8 build`, and so on).

Which USB port to use, and how to get the board into download mode if
the flasher cannot connect, is in each revision's section below.

Later updates on the Rev.7 need no USB cable: see
[Updating the Rev.7 firmware](#updating-the-rev7-firmware).

To go back to the stock firmware, flash it the way the Micro Journal
instructions describe.

Installing Draftling replaces the flash contents, including documents
the stock firmware kept in the internal flash (Rev.6 firmware 2.x,
Rev.7, Rev.8): copy them to a computer or a card first.

## Rev.2 (Raspberry Pi)

[Micro Journal Rev.2](https://github.com/unkyulee/micro-journal/tree/main/rev.2)
is a Raspberry Pi Zero 2 W with a 7.84" 1280x400 bar display and a
mechanical keyboard, running a Linux text console. The same applies to
the other Linux-based Rev.2 builds (2.0 revamp, 2.1 cyberDeck, 2.1
mini).

Draftling does not replace a firmware here: it is the
[Draftling program for Linux](../linux/README.md), which runs full
screen on top of a minimal Linux system, with the device's own keyboard,
the Pi's SD card for the documents and the Pi's WiFi for Git sync.

1. Install **Raspberry Pi OS Lite** (Bookworm or later, no desktop) with
   Raspberry Pi Imager. The 64-bit image takes the `arm64` package, the
   32-bit image the `armhf` one (`dpkg --print-architecture` tells).
   Set the user, WiFi and SSH in Imager's settings if you like.
2. Make the screen work in the console the way the Rev.2 build guide
   describes (the display's `config.txt` settings).
3. Download the Draftling package from https://flasher.draftling.art/
   (board "Linux computer") and install it with Weston, a small kiosk
   display server:

   ```
   sudo apt install weston ./draftling_<version>_arm64.deb
   ```

   Raspberry Pi OS already uses NetworkManager, so F1 -> Connectivity
   -> WiFi in Draftling can scan and connect.
4. Set up Weston to show Draftling full screen at every boot, as
   described in
   [A minimal Draftling computer](../linux/README.md#a-minimal-draftling-computer)
   (steps 3 and 4: `~/.config/weston.ini` with `shell=kiosk`, the
   console autologin and the `exec weston` line in `~/.profile`).
   Raspberry Pi OS Lite already logs the user in on the console when
   "Console Autologin" is chosen in `sudo raspi-config` (System
   Options -> Boot / Auto Login).

   If the picture comes out sideways, add the screen's output to
   `weston.ini` with a quarter turn (the name is printed by
   `weston` in its log, e.g. `DSI-1`):

   ```
   [output]
   name=DSI-1
   transform=rotate-90
   ```

   If the text is too small on the 1280x400 screen, use F1 -> Settings
   -> Display -> 2x scale or a larger base font size
   (F1 -> Settings -> Editor).

Notes for the Rev.2:

- Draftling needs F1, Esc, Ctrl and Alt. On a small keyboard (such as
  the 30-key TU30) put them on a layer with the keyboard's own
  configurator (QMK / Vial).
- The documents live in `~/.local/share/draftling` on the Pi's SD
  card. With SSH on, they can also be copied with `scp`; Git sync
  works as on every other device.
- "Sleep now" (Ctrl+P) and the standby timeout turn the screen black;
  the next key turns it on again (the key is not typed). Switch the
  power off only after Draftling has saved: Ctrl+P first, or F1 ->
  "Quit Draftling".
- F1 -> "Quit Draftling" goes back to the console login, which starts
  Draftling again; Ctrl+Alt+F2 gives a second console for maintenance.

## Rev 5.0 / 5.1

[Micro Journal Rev.5](https://github.com/unkyulee/micro-journal/tree/main/rev.5):
an ESP32-S3 with a 2.8" 320x240 color screen for an external keyboard.
One firmware serves both revisions: the screen (ILI9341 on 5.0, ST7789
on 5.1) is detected at start (F1 -> System & Storage -> Hardware
information shows which).

- **Keyboard:** a USB keyboard, also behind a USB hub. Bluetooth is
  left out.
- **Documents:** on the MicroSD card.
- **Sleep:** Ctrl+P or the standby timeout. There is no wake button:
  press reset or switch the power off and on to start again.
- No touch, backlight control or battery level. No SD card via USB or
  Sync via browser: the USB port belongs to the keyboard.
- **Flashing:** the USB port is a keyboard port while Draftling runs,
  so put the board in download mode first (hold BOOT while pressing
  reset).

## Rev.6

[Micro Journal Rev.6](https://github.com/unkyulee/micro-journal/tree/main/rev.6/6.0):
an ESP32-S3 DevKitC (N16R8 or N8R2) with the
Rev 5 screen and a built-in 48-key mechanical keyboard, which Draftling
reads directly.

- **Board:** there are two images, "MicroJournal Rev.6 (N16R8)" and
  "MicroJournal Rev.6 (N8R2)", for the two DevKitC modules. The marking
  (N16R8 or N8R2) is on the module's metal shield. With the wrong image
  the device does not start: flash the other one.
- **Documents:** on the MicroSD card of the display module. The stock
  firmware 2.x keeps them in the internal flash instead: copy them to
  a card before installing Draftling.
- **Keyboard:** built in, so Draftling starts without asking for one.
  No Bluetooth.
- **Sleep:** Ctrl+P or the standby timeout; any key wakes the device
  (that key is not typed).
- **USB:** only the DevKitC's upper USB-C port (UART) works, for power,
  charging and flashing; two keyboard wires use the native USB pins.
  No SD card via USB or Sync via browser.
- No touch, backlight control or battery level.

### Rev.6 keys

The keys type what the Rev.6 keycaps show. Draftling needs a few keys
the Rev.6 does not have (Esc, F1, Ctrl, Alt, Tab); they are on the
top-left key and on the Lower layer:

- **F1 (the menu):** hold Lower -- the 6th key from the left in the
  bottom row -- and press the first key from the left in the top row
  (the Rev.6 menu key, Esc on its own).

| Key | Alone | With Shift | With Lower held |
| --- | --- | --- | --- |
| Top-left (Rev.6 menu key) | Esc | Esc | F1 (menu) |
| q w e r t y u i o p | letters | capitals | 1 2 3 4 5 6 7 8 9 0 |
| Backspace | Backspace | Delete | Delete |
| `\` | `\` | `\|` | `` ` `` |
| `-` | `-` | `_` | Ctrl, one-shot |
| `=` | `=` | `+` | Alt, one-shot |
| `[` | `[` | `{` | Tab |
| Left / Right | Left / Right | select | Home / End |
| Up / Down | Up / Down | select | Page Up / Page Down |

Lower + Shift + the top row types `! @ # $ % ^ & * ( )`, and Lower +
Shift + `\` types `~`.

Ctrl and Alt are one-shot: press Lower + `-`, let go, then press the
key of the shortcut. Ctrl+S is Lower + `-`, then `s`; Ctrl+P (sleep) is
Lower + `-`, then `p`; Ctrl+1 is Lower + `-`, then Lower + `q`.
Pressing Lower + `-` again before the next key cancels it, and holding
Lower + `-` while pressing the other key works too.

Differences from the Rev.6 firmware: Shift + Left / Right select text
(Home and End are Lower + Left / Right), and Lower + Up / Down are
Page Up / Page Down.

Your own key map: with a `keyboard.json` file (the Micro Journal
firmware's format) in the top folder of the SD card and F1 -> Settings ->
Editor -> "Use keyboard.json" on, the keys do what the file says
instead. See
[Your own key map: keyboard.json](#your-own-key-map-keyboardjson).

## Rev.7

[Micro Journal Rev.7](https://github.com/unkyulee/micro-journal/tree/main/rev.7/7.0)
("Kindred Gift"): a LilyGO T5 4.7" E-Paper (ESP32-S3) with a 960x540
e-paper screen and a built-in keyboard (a Raspberry Pi Pico running
QMK, plugged into the T5's USB-C port).

- **Keyboard:** works as on a computer. Fn + the number row gives
  F1 - F12 (F1 opens the menu, F10 the help).
- **Knobs:** turn for Page Up / Page Down. Their clicks (F5 and Pause
  in the stock keymap) do nothing in Draftling; they can be remapped
  with Vial.
- **Documents:** on a MicroSD card in the T5's slot, which can be
  reached in the assembled device. The stock firmware keeps them in
  the internal flash and needs no card.
- **Sleep:** Ctrl+P or the standby timeout, then switch the power off
  at the back; there is no wake button.
- No Bluetooth (saves battery). No SD card via USB or Sync via browser:
  the USB port belongs to the keyboard.
- **Flashing:** the T5's USB-C port is inside the display enclosure;
  see [Reaching the T5's USB port](#reaching-the-t5s-usb-port) below.
  This is needed only for the first installation; later updates can
  come from the SD card or over WiFi (see
  [Updating the Rev.7 firmware](#updating-the-rev7-firmware)).

### Reaching the T5's USB port

These steps follow
[a Reddit post by u/Far-Sentence-8889](https://www.reddit.com/r/writerDeck/comments/1y71fdo/long_post_to_install_draftling_on_micro_journal/),
who opened a Rev.7 to install Draftling. Thanks to u/Far-Sentence-8889
on Reddit for working this out and writing it up. The steps are not
from the Rev.7's designer: work carefully, at your own risk.

The USB-C port you see when you remove the lid under the display is
**not** the T5's: it belongs to the keyboard controller, at the other
end of the internal USB cable. The T5 sits in the display enclosure:

1. Remove six screws: the two Allen screws above the "microjournal"
   label, two screws on the keyboard (one between Enter and PgUp, one
   between the arrow keys and End), and two screws underneath the
   device.
2. Lift off the display enclosure and remove its four Allen screws.
3. The enclosure does not open yet: the hinge is held by rubber
   O-rings. Slip them out gently.
4. Open the enclosure. The USB-C cable plugged into the T5 is the
   keyboard's connection; unplug it, and connect the T5's USB-C port to
   the computer instead.
5. Note the three small buttons on the T5 board; two of them are reset
   (labelled RST) and boot. If the web flasher cannot connect, put the
   board in download mode: hold boot, press and release RST, then let
   go of boot.

After flashing, plug the keyboard cable back into the T5 and
reassemble in the reverse order: O-rings, the enclosure's four
screws, then the six outer screws.

### Updating the Rev.7 firmware

The T5's USB-C port sits deep inside the Rev.7, so Draftling can update
itself without a cable. The firmware has two slots: an update is
written into the one not in use, and the device switches to it only
once it has been checked. There are three ways:

1. **Over USB, with the web flasher.** Needed once: the first
   installation, and once more when coming from a Draftling version
   without the two slots (they arrived together with the SD card and
   WiFi updates; the flasher puts the new partition table in place, and
   settings and documents are kept). Connect the T5 as described under
   "Flashing" above.
2. **From the SD card.** Download the Rev.7 image,
   `draftling-microjournal_rev7.bin`, from the web flasher's `firmware/`
   folder, copy it to the top folder of the MicroSD card, and choose
   F1 -> System & Storage -> "Update firmware from SD card...". The
   header shows the version on the card next to the one running now;
   "Install and restart" installs it. The file is renamed to
   `draftling-microjournal_rev7.bin.done` afterwards.
3. **Over WiFi.** F1 -> System & Storage -> "Update firmware over
   WiFi..." connects to the WiFi network (the one in `wifi.cfg` or
   chosen in F1 -> Connectivity -> WiFi; the menu shows its name), asks
   https://flasher.draftling.art/ for the newest Rev.7 release in your
   language pack, and shows its version. "Install and restart"
   downloads it straight into the spare slot.

Either way every open document is saved first, a progress message is
shown, and the device restarts with the new version. The update
refuses to start below 20 % battery unless the device is charging, and
only an image made for the Rev.7 is accepted: the image of the plain
LilyGO T5 4.7" board, which would leave the keyboard without a USB
host, is refused.

If the new firmware does not start, the device goes back to the
previous one by itself, and the file browser says so after the next
start. A damaged file or a broken-off download leaves the current
firmware in place. More in [docs/firmware-update.md](firmware-update.md).

E-paper notes: the screen refreshes only the part that changed while
you type, and redraws completely from time to time to clear ghosting.
Ctrl+R redraws it at once.

## Rev.8

[Micro Journal Rev.8](https://github.com/unkyulee/micro-journal/tree/main/rev.8/8.0)
("Melodica"): an ESP32-S3-DevKitC-1 (N16R8) with a 4.2" 400x300
reflective LCD and a built-in 69-key ISO mechanical keyboard.

- **Screen:** a 4.2" reflective LCD, no backlight, readable in
  daylight. Rev.8 units carry one of two display modules, which the
  stock firmware calls "type 1" (the older one) and "type 2" (the
  Osptek YDP420H001-V3). Draftling cannot detect which, so one image
  drives both and starts with type 2. If the picture fills only a
  band in the middle of the screen, squeezed to half its height, or
  nothing readable shows, press Ctrl+Alt+D: Draftling saves the open
  documents, switches to the other display type and restarts. It keeps the
  choice for later starts; F1 -> System & Storage -> Hardware
  information shows the type in use. Both show every pixel (the stock
  firmware draws two neighbouring columns as one dot on type 1).

  Since the screen may show nothing readable, and your keycaps may
  differ, here is Ctrl+Alt+D by key position: hold the first key
  from the left in the bottom row (Ctrl) and the third key from the
  left in the bottom row (Alt), and press the fourth key from the left
  in the third row from the top (D; the row starts with Caps Lock,
  then A, S, D) while both are held.
- **Keyboard:** built in and read directly; no Bluetooth or USB
  keyboard needed (Bluetooth is left out). See the key map below.
- **Documents:** there is no MicroSD slot, so the documents live in the
  internal flash (8 MB of the 16 MB). F1 -> System & Storage ->
  "Format internal storage..." erases them. Back them up with Git sync
  or Sync via browser.
- **Sync via browser:** on the lower USB-C port (the DevKitC-1's "USB"
  port). There is no SD card via USB.
- **Flashing:** through the upper USB-C port ("UART").
- **Sleep:** Ctrl+P or the standby timeout; any key wakes the device
  (that key is not typed). The rocker switch at the back cuts the
  power.
- No battery level.

### Rev.8 keys

Your own key map: with a `keyboard.json` file (the Micro Journal
firmware's format) in the top folder of the internal storage (copy it
with the web file server or Sync via browser) and F1 -> Settings ->
Editor -> "Use keyboard.json" on, the keys do what the file says
instead of what is described below. See
[Your own key map: keyboard.json](#your-own-key-map-keyboardjson).

The keyboard works like a computer keyboard: every key types what its
keycap shows (with the US layout; other layouts follow the keyboard
layout chosen in Draftling), and Shift, Ctrl, Alt, AltGr, the Windows
key and Caps Lock do what they do on a computer. The rows, as on the
keycaps:

```
Esc   1  2  3  4  5  6  7  8  9  0  -  =  Bksp  Del
Tab    Q  W  E  R  T  Y  U  I  O  P  [  ]  Enter  PgUp
Caps    A  S  D  F  G  H  J  K  L  ;  '  \       PgDn
Shift  `  Z  X  C  V  B  N  M  ,  .  /  Shift  Up  End
Ctrl  Win  Alt  Space  AltGr  Fn  Home  Left  Down  Right
```

There is no function-key row; the function keys and a few others are
on the Fn layer:

| Key | Alone | With Fn held |
| --- | --- | --- |
| 1 2 3 4 5 6 7 8 9 0 | digits | F1 F2 F3 F4 F5 F6 F7 F8 F9 F10 |
| `-` / `=` | `-` / `=` | F11 / F12 |
| Up / Down | Up / Down | Page Up / Page Down |
| Left / Right | Left / Right | Home / End |
| Encoder push (if fitted) | F1 | F1 |

Every other key does the same with or without Fn.

The keys Draftling uses most:

| Keys | Action |
| --- | --- |
| Fn + 1 (or the encoder push) | F1: menu |
| Fn + 0 | F10: help, with every shortcut |
| Fn + 2 | F2: rename a file in the file browser |
| Esc | leave the editor for the file browser; close dialogs |
| Ctrl+S / Ctrl+O | save / open |
| N or Ctrl+N | new document (in the file browser) |
| Ctrl+P | sleep (asks first about unsaved changes) |
| Ctrl+L or Win+Space | next keyboard layout |
| Ctrl+G | Git sync |
| Ctrl+1 / Ctrl+2 / Ctrl+Tab | one pane / split screen / other pane |
| Shift + arrows, Home, End | select text |

Notes:

- The key between the left Shift and Z (keycap `` ` ~ ``) types `` ` ``
  and `~` on the US layout, as in the stock firmware. On a European
  layout it is that layout's key left of 1.
- The key left of Enter (`\ |`) is the ISO key next to Enter, so it
  types `#` / `'` on the German layout and so on.
- There is only one Ctrl key (bottom left) and one Shift on each side.
  AltGr is the right Alt: it types the third character of a key on
  layouts that have one (for example `@` on German AltGr + Q).
- Differences from the stock firmware: Fn + Left / Right are Home /
  End, Fn + Up / Down Page Up / Page Down, and the separate Home, End,
  PgUp and PgDn keys do the same without Fn.

## Your own key map: keyboard.json

On the Micro Journal Rev.6 and Rev.8, the built-in keyboard can take its
keys from a file, `keyboard.json`, as with the Micro Journal firmware. The
file has the same format as that firmware's editor key map, so a
`keyboard.json` made for it works in Draftling too.

### Turning it on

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

### The format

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

### Keys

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

### Shortcuts

Draftling's shortcuts need Ctrl (Ctrl+S save, Ctrl+O open, Ctrl+P sleep,
...) and Alt (Alt+I file information, ...). The Micro Journal key maps
have no Ctrl key, so give one a place, for example:

- Rev.8: make the bottom row's Ctrl key `"CTRL"` and the left Alt key
  `"LEFT_ALT"` in every layer, and keep `"ALT"` (the layer) on the others.
- Rev.6: put `"ONESHOT_CTRL"` and `"ONESHOT_ALT"` on two keys of the
  `lower` layer, as the built-in keys do (Lower + `-` and Lower + `=`).

Esc leaves the editor and closes dialogs; `"MENU"` opens the F1 menu.

### Example (Rev.6)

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
