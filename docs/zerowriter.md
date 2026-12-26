# Draftling on the Zerowriter

[Zerowriter](https://zerowriter.ink) makes open-hardware writerdecks:
distraction-free writing machines with an e-paper screen and a built-in
mechanical keyboard. Draftling runs on them and replaces the stock
firmware. This page explains what Draftling gives you on each model, how
to install it and how to go back.

| Model | What it is | Draftling | Keyboard | Documents |
| --- | --- | --- | --- | --- |
| [Zerowriter Ink](#zerowriter-ink) | Soldered Inkplate 5 Gen2 (ESP32) with a 5.2" 1280x720 e-paper screen | firmware `zerowriter_ink` | built-in | MicroSD card |

More Zerowriter models will be added here as they become available.
The Zerowriter Ink+ is a different machine (an ESP32-S3 with another
screen and 16 MB of flash): Draftling does not run on it yet, and the
`zerowriter_ink` firmware must not be flashed onto it.

## What changes compared with the stock firmware

Draftling is a Markdown editor: headings, emphasis and lists are shown
formatted as you type, and you can also write Fountain screenplays and
plain text. On top of that it has:

- projects (one folder per piece of work), split screen with two
  documents side by side, find and replace, word counts, a writing
  timer and a word goal (Ctrl+T);
- Git synchronization with any Git server over WiFi, with a commit
  history kept on the device ([docs/git-sync.md](git-sync.md));
- the web file server: copy files to and from a phone or computer in a
  web browser over WiFi ([docs/wifi-file-server.md](wifi-file-server.md));
- 25 keyboard layouts (the US one matches the keycaps; the others
  follow the national keyboards, by key position);
- an EPUB book viewer, for notes next to a book in the split screen.

F1 opens the menu and F10 the help page, which lists every shortcut.
The [README](../README.md) describes the editor in full.

Draftling keeps its documents as plain files on the MicroSD card, one
folder per project. Files the stock firmware left on the card are
offered for moving into a project the first time Draftling starts.

## Zerowriter Ink

The [Zerowriter Ink](https://github.com/zerowriter/zerowriter_ink) is a
Soldered Inkplate 5 Gen2 made for Zerowriter (board version 1.2.0) with
the Zerowriter keyboard attached.

- 5.2" 1280x720 e-paper screen (ED052TC4), driven by the ESP32 directly.
  No front-light.
- Built-in keyboard (see [Keys](#keys) below). It is a small computer of
  its own that sends each key to the main board over a serial line, so
  there is no Bluetooth or USB keyboard to pair: Bluetooth is left out
  of this firmware.
- MicroSD card slot. The card is switched off while the device sleeps.
- Battery level in the status bar. No charging indication.
- WiFi: Git sync, the web file server, Draftbox.
- ESP32-WROVER with 4 MB of flash and 8 MB of PSRAM (the ESP32 uses 4
  MB of it). Only the default language pack fits in 4 MB of flash: the
  Japanese, Korean, Vietnamese, Chinese and Indic packs are not
  available on this model.
- No SD card via USB or Sync via browser: the USB port goes through a
  USB-to-serial chip, not to the ESP32 itself.
- The WAKE button wakes the device from sleep. Ctrl+P (or F1 -> "Sleep
  now") puts it to sleep, and it also sleeps after the standby timeout
  (F1 -> Settings -> System); the open documents are saved first.

### Keys

The Zerowriter keyboard has no Esc, function keys or Delete. Draftling
uses the Meta key (the key between Alt and Space) as an Fn key for them:

| Keys | What they do |
| --- | --- |
| Meta + `` ` `` | Esc: leave the editor, close dialogs, go back in menus |
| Meta + 1 ... Meta + = | F1 ... F12 (F1 the menu, F2 rename, F10 help, ...) |
| Meta + Backspace | Delete |
| Meta + Left / Right | Home / End |
| Meta + Up / Down | Page Up / Page Down |
| Ctrl, Alt, Shift | as on a computer: Ctrl+S save, Ctrl+O open, Alt+I file information, Shift + arrows select, ... |
| Caps Lock | Caps Lock |

Every other key types what its keycap shows. The keyboard repeats a key
that is held down by itself.

### Your own key map: keymap.json

Draftling reads the same `keymap.json` as the Zerowriter firmware, so a
key map made with Zerowriter's
[keymap editor](https://github.com/zerowriter/zerowriter_ink/tree/main/utils)
works in Draftling too:

1. Put `keymap.json` in the top folder of the SD card, next to the
   project folders.
2. F1 -> Settings -> Editor -> "Use keymap.json": on. It takes effect
   at once, and the file is read again at every start.

If the file is missing or has a mistake, a message says what is wrong
and the keyboard keeps its built-in keys. While the setting is on, the
keyboard types only what the file says: the keyboard layouts (F1 ->
Settings -> Keyboard -> Active layouts) are not used. They come back
when the setting is turned off.

The file has eight lists, one per modifier, each with one entry per key
(61 keys, numbered as below):

```json
{
  "keymapNormal":    [ "`", "1", "2", ... ],
  "keymapShift":     [ "~", "!", "@", ... ],
  "keymapAlt":       [ ... ], "keymapShiftAlt":  [ ... ],
  "keymapMeta":      [ ... ], "keymapShiftMeta": [ ... ],
  "keymapCtrl":      [ ... ], "keymapShiftCtrl": [ ... ]
}
```

| Entries | Keys |
| --- | --- |
| 0 - 13 | `` ` ``, 1 - 0, `-`, `=`, Backspace |
| 14 - 27 | Tab, q - p, `[`, `]`, `\` |
| 28 - 40 | Caps Lock, a - l, `;`, `'`, Enter |
| 41 - 52 | Shift, z - m, `,`, `.`, `/`, Shift |
| 53 - 56 | Ctrl, Alt, Meta, Space |
| 57 - 60 | Left, Up, Down, Right |

An entry is one character (any character the fonts have, such as `"e"`,
`"\u00e9"` or `"\u2014"`), `"\b"` (Backspace), `"\t"` (Tab), `"\r"`
(Enter), `" "` (Space) or `"LEFT"`, `"RIGHT"`, `"UP"`, `"DOWN"`. An
empty entry (`""`) keeps what the key does without the file:

- in `keymapNormal`, the key's own meaning: the modifier keys, Caps
  Lock and the arrows keep working when their entries are empty, as in
  Zerowriter's own key maps;
- in `keymapShift` (and the other Shift lists), the key with Shift;
- in `keymapMeta`, the Meta keys of the table above (Esc, F1 - F12,
  Delete, Home, End, Page Up / Down);
- in `keymapAlt` and `keymapCtrl`, the key with Alt or Ctrl: Draftling's
  shortcuts (Ctrl+S save, Alt+I file information, ...).

So a character in `keymapAlt` makes Alt + that key type it, and every
other Alt shortcut stays. Putting characters in `keymapCtrl` takes
those Ctrl shortcuts away. Only `keymapNormal` is needed; a missing
list is the same as an empty one.

At most 59 different characters outside the US keyboard (accented
letters, dashes, other scripts) can be used in one file.

### Installing Draftling

The keyboard and the computer share the main board's serial line, and
while the keyboard is connected the computer cannot send the firmware.
So, as for the stock firmware's own command-line update:

1. Open the case and unplug the keyboard cable from the left side of
   the display board, carefully rocking the plug out.
2. Turn the device on and connect it to the computer with a USB cable.
3. Open the web flasher, https://flasher.draftling.art/, in Chrome or
   Edge, pick "Zerowriter Ink" and flash. (Or build it yourself:
   `idf.py --preset zerowriter_ink build flash` in `firmware/`, see
   [BUILDING.md](../BUILDING.md).)
4. Unplug the USB cable, plug the keyboard cable back in and close the
   case.

Flashing replaces the stock firmware and its saved settings (WiFi,
fonts, menu choices). The documents on the SD card stay.

The stock firmware's SD card updater (a `firmware.bin` in the card's
top folder) cannot install Draftling: the stock firmware's flash
layout has room for programs of 1.25 MB, and Draftling is larger.
Flash it once with the web flasher as above; after that Draftling
updates itself (next section).

### Updating Draftling

Once Draftling is on the device, the keyboard can stay connected for
every later update. F1 -> System & Storage has:

- "Update firmware over WiFi...": asks the web flasher for the newest
  Draftling release for this device, shows its version and, after
  "Install and restart", downloads it to the SD card;
- "Update firmware from SD card...": installs a
  `draftling-zerowriter_ink.bin` from the top folder of the card,
  downloaded from the web flasher's `firmware/` folder.

The 4 MB flash has room for one copy of Draftling only, so it cannot
write the new version while it runs. Instead it checks the image in
full, then restarts into a small updater (a separate program in its
own part of the flash, installed by Draftling itself). The updater
checks the image again, writes it and starts the new Draftling. The
screen keeps showing Draftling's last message while it works, about a
minute; then Draftling starts and says it was updated. Keep the SD
card in and the power on. If the power fails, the updater starts again
at the next power-on and finishes the job. If the image cannot be
installed, the old Draftling starts and says why.

The SD card needs about 3 MB free; the downloaded copy is deleted
afterwards, and a file you copied yourself is renamed
`draftling-zerowriter_ink.bin.done`. More in
[docs/firmware-update.md](firmware-update.md).

### Going back to the stock firmware

F1 -> System & Storage -> "Install the original Zerowriter firmware..."
puts Zerowriter's own firmware back, without a computer:

1. WiFi is connected first if it is off.
2. Draftling reads Zerowriter's download page,
   https://zerowriter.ink/pages/optional-updates-tools, and finds the
   newest firmware of the Zerowriter Ink there (a `zw-ink-<version>.zip`;
   not the Ink+ one). It shows the file name and asks for confirmation.
3. "Install and restart" downloads the archive to the SD card, takes
   `firmware.bin` out of it and checks that it is a firmware for this
   device. Then the device restarts into the updater, which writes
   Zerowriter's flash layout and firmware. After about a minute the
   Zerowriter firmware starts.

The documents stay on the SD card. Draftling's settings (WiFi
networks, Git tokens kept on the device, preferences) are erased with
it, and the Zerowriter firmware starts with its own defaults. Its own
SD card updater works again afterwards. To come back to Draftling,
flash it with the web flasher as in "Installing Draftling".

Without WiFi, or to install a particular release, the same can be done
with a computer: unplug the keyboard as above, then write Zerowriter's
full image, the `zw_latest.merged.bin` file of
[firmware_releases/command line](https://github.com/zerowriter/zerowriter_ink/tree/main/firmware_releases/command%20line),
from the start of the flash:

```
esptool.py --chip esp32 -p <port> write_flash 0x0 zw_latest.merged.bin
```

### Hardware notes

For developers; pins as in `firmware/main/boards/zerowriter_ink.h`.

- E-paper: 8-bit data bus on GPIO 4, 5, 18, 19, 23, 25, 26, 27; CL
  (pixel clock) GPIO0, LE GPIO2, CKV GPIO32, SPH GPIO33, driven by the
  epdiy library's I2S output (`components/display/epd_board_inkplate5v2.c`).
  The TPS65186 power IC (I2C 0x48) keeps the panel's VCOM in its own
  memory; Draftling does not change it.
- PCAL6416A IO expander (I2C 0x20): port 0 drives the panel's control
  lines and the TPS65186, port 1 switches the battery divider (P1_1) and
  the MicroSD card's supply (P1_2, on when LOW).
- I2C on SDA GPIO21, SCL GPIO22 (also a PCF85063A clock chip, unused).
- MicroSD on SPI: SCK GPIO14, MISO GPIO12, MOSI GPIO13, CS GPIO15.
- Battery through a 1:2 divider on GPIO35.
- WAKE button on GPIO36 (wake from deep sleep).
- Flash layout (`firmware/partitions_zerowriter_ink.csv`): NVS at
  0x9000, otadata at 0xF000, the SD card updater
  (`misc/sd_updater`) at 0x20000 (448 KB), Draftling at 0x90000
  (3.4 MB). The updater lies inside the Zerowriter layout's first app
  slot (0x10000, 1.25 MB), so installing the Zerowriter firmware into
  its second slot (0x150000) never overwrites the program doing it.
- Keyboard: the keyboard's controller sends one byte per key at 921600
  baud into GPIO3 (the ESP32's console receive line, through the
  keyboard connector), read by UART1; the console still prints on
  UART0. A byte of 0 - 60 is a key press (repeated while held), 240 /
  241 Shift down / up, 242 / 243 Ctrl, 244 / 245 Alt, 246 / 247 Meta.
  `components/matrix_kbd` turns them into key presses and releases.
