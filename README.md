# Draftling

This is a project aiming to build a writerdeck that can use a variety
of pre-made or DIY hardware. The minimalist GUI lets you edit Markdown
files in a distraction-free manner.

[Project homepage](https://draftling.art/)

A few [demo
videos](https://youtube.com/playlist?list=PLbRMZQ9npKJRDrk0BhtI4gXMBIHM0c_v_)
and [images](images/) demonstrate the firmware use.

Try it in your browser: the [online demo](https://demo.draftling.art/)
runs the real editor firmware, compiled to WebAssembly, on a simulated
color LCD or e-paper device, with every language pack (see
[online_demo/](online_demo/)).

On a computer, Draftling also runs as a native Linux program: in a
Wayland or X11 window, with the computer's keyboard, a local folder for the documents and the same Git
sync (see [linux/](linux/README.md)).

In a web browser, Draftling runs as a web application that fills the
window: the same editor with every language, documents kept in the
browser's own storage, Git sync with Draftbox over the browser's
connection, the system clipboard, full screen with F11, and F9 to
download or upload documents (see [web_client/](web_client/README.md)).

Seeed reTerminal Sticky running Draftling firmware:
![Sticky on a MagSafe stand](images/Seeed_reTerminal_Sticky_01.jpg)


## Supported hardware

[HARDWARE.md](HARDWARE.md) provides a detailed list of all supported
hardware types.

The [web flasher](https://flasher.draftling.art/) allows you to
load the firmware quickly without having to compile it.

* Ready-made consumer grade hardware
  * [Xteink X4 Pro and Xteink X4 Classic](https://www.xteink.com) (**unlocked devices only!**).
  * [Seeed reTerminal Sticky](https://www.seeedstudio.com/sticky/docs/en/device-guide/hardware-overview/), so far the best value for money amongst e-paper devices.
  * M5Stack [PaperMono](https://docs.m5stack.com/en/core/PaperMono) / [PaperMono-Lite](https://docs.m5stack.com/en/core/PaperMono-Lite)
  * [LilyGO T5 E-Paper S3 Pro / Pro Lite](https://github.com/Xinyuan-LilyGO/T5S3-4.7-e-paper-PRO) (including the H752 variant)
  * [Waveshare ESP32-S3-Touch-LCD-3.49](https://www.waveshare.com/wiki/ESP32-S3-Touch-LCD-3.49)
  * [Seeed Studio reTerminal E1001](https://wiki.seeedstudio.com/getting_started_with_reterminal_e1001/) (7.5" e-paper, metal body)
  * [M5Stack Tab5](https://docs.m5stack.com/en/core/Tab5)
  * [OnePage Reader](https://github.com/MoveCall/onepage-reader) (ESP32-C61, 4.26" e-paper, open hardware)
  * [M5Stack PaperS3](https://docs.m5stack.com/en/core/papers3) (discontinued)
  * [MicroJournal Rev.5, 6, 7 and 8](docs/microjournal.md)

* DIY boards
  * [ZECTRIX NOTE4 Developer Kit](HARDWARE.md#zectrix-note4) (monochrome 4.2" e-paper with pulse refresh, Bluetooth keyboard, documents in internal flash)
  * [Waveshare ESP32-S3-ePaper-3.97](https://docs.waveshare.com/ESP32-S3-ePaper-3.97) ([a 3D-printed enclosure available](3D_Prints/Waveshare_ESP32-S3-ePaper-3.97/))
  * [Waveshare ESP32-S3-RLCD-4.2](https://docs.waveshare.com/ESP32-S3-RLCD-4.2) ([a 3D-printed enclosure available](3D_Prints/Waveshare_ESP32-S3-RLCD-4.2/)))
  * [Elecrow CrowPanel ESP32-S3 5.79" E-Paper HMI Display](https://www.elecrow.com/crowpanel-esp32-5-79-e-paper-hmi-display-with-272-792-resolution-black-white-color-driven-by-spi-interface.html) ([GitHub](https://github.com/Elecrow-RD/CrowPanel-ESP32-5.79-E-paper-HMI-Display-with-272-792))
  * [Elecrow CrowPanel ESP32 HMI 5.0"](https://www.elecrow.com/wiki/esp32-display-502727-intelligent-touch-screen-wi-fi26ble-800480-hmi-display.html) (800x480 color LCD, capacitive touch)
  * [Guition JC4827W543C](https://www.atomic14.com/esp32/boards/guition-jc4827w543/) (4.3" 480x272 color LCD, capacitive touch)
  * [Guition JC3248W535](HARDWARE.md#guition-jc3248w535) (3.5" 480x320 color LCD, capacitive touch)
  * [VIEWE UEDX80480043E-WB-A / -WB-B](https://github.com/VIEWESMART/UEDX80480043ESP32-4.3inch-Touch-Display) (4.3" 800x480 color LCD, capacitive touch)
  * [7" and 4.3" Sunton boards](https://github.com/rzeldent/platformio-espressif32-sunton)
  * [2.8", 3.5" and 4" Freenove boards](https://github.com/Freenove/Freenove_ESP32_S3_Display) (3D-printed enclosures available for [2.8"](3D_Prints/Freenove_fnk0104b) and [4"](3D_Prints/Freenove_fnk0104s) boards), and the Hosyond ES3C40P, a copy of the 4" Freenove board (same firmware)
  * [Viewe UEDX24320028E-WB-A](https://github.com/VIEWESMART/UEDX24320028ESP32-2.8inch-Touch-Display) board with the [UEED035HV-RX40-L001](https://viewedisplay.com/product/3-5-inch-320x480-sunlight-readable-transflective-with-super-low-power-tft-lcd-module/) 3.5" transflective display
  * [Waveshare ESP32-S3-Touch-LCD-7](https://docs.waveshare.com/ESP32-S3-Touch-LCD-7)
  * [Waveshare ESP32-S3-Touch-LCD-7B](https://docs.waveshare.com/ESP32-S3-Touch-LCD-7B) (7" 1024x600 color LCD, capacitive touch, battery input)
  * [Waveshare ESP32-S3-LCD-3.16](https://www.waveshare.com/wiki/ESP32-S3-LCD-3.16)
  * [LilyGO T5 4.7" E-Paper](https://lilygo.cc/products/t5-4-7-inch-e-paper-v2-3), ESP32-S3 version
  * [NiceMCU-C5E-DEV_2.8IPS](https://github.com/NiceMCU-01/NiceMCU-C5-2.8IPS) (ESP32-C5, 2.8" color LCD)
  * [WKS ESP32-S31 CB](HARDWARE.md#wks-esp32-s31-cb) (ESP32-S31, 4.3", 5" or 7" color LCD with capacitive touch, USB keyboard port)
  * [Seeed Studio TRMNL 7.5" (OG) DIY Kit](https://www.seeedstudio.com/TRMNL-7-5-Inch-OG-DIY-Kit-p-6481.html) (7.5" e-paper, no MicroSD slot: documents in the internal flash)
  * [Draftek experiment #001](HARDWARE.md#draftek-experiment-001): a WEMOS LOLIN S3 Pro with a Waveshare 7.5" e-Paper HAT (V2)
  * [Draftek experiment #002](HARDWARE.md#draftek-experiment-002): a WEMOS LOLIN S3 Pro with a 5.83" e-paper module
  * [Draftek experiment #003](HARDWARE.md#draftek-experiment-003): a WEMOS LOLIN S3 Pro with a 5.1" 384x160 grey LCD
  * [Draftek experiment #004](HARDWARE.md#draftek-experiment-004): a WEMOS LOLIN S3 Pro with two 4.2" reflective LCDs, one document on each
  * [Draftek experiment #005](HARDWARE.md#draftek-experiment-005): a WEMOS LOLIN S3 Pro with a 5.76" 920x680 e-paper panel
  * [Draftek experiment #006](HARDWARE.md#draftek-experiment-006): a WEMOS LOLIN S3 Pro with a Sipeed SPI2HDMI module, for an HDMI monitor or TV


## Features

- **WYSIWYG Markdown editing** on monochrome or color LCD display or e-paper

- **Works with any Bluetooth Low Energy (BLE) keyboard**. M5Stack Tab5
  and MicroJournal Rev 5.0 / 5.1 and Rev.7 also support a wired USB
  keyboard, and any ESP32-S3 board can be built to take one on its
  native USB port (see [HARDWARE.md](HARDWARE.md#usb-keyboard-host)).

- **Many languages**: 25 European, Canadian and Brazilian keyboard layouts in the
  default firmware, and separate firmware images (language packs) for
  Japanese, Korean and Vietnamese (one image), Chinese and the Indic scripts
  (Devanagari, Bengali, Telugu and Tamil), with their input methods and fonts. See
  [Keyboard Layouts](#keyboard-layouts) below.

- **Fountain screenplays**: `.fountain` files open in a screenplay
  mode that formats scenes, characters, dialogue and transitions as you
  type. See [Writing screenplays](#writing-screenplays-fountain) below.

- **Plain text**: `.txt` files open with no formatting at all -- the
  text is shown and edited exactly as typed.

- **Projects**: the SD card holds one folder per project, each with
  its own documents and its own Git repository. See
  [Projects](#projects) below. The file browser shows up to 1024 text
  files of a project; it warns when there are more, and those stay on
  the card and in Git.

- **NEO libraries** (a feature pack: build the firmware yourself with
  `--feature-pack neo`, not in the web flasher's images, since setting
  up its synchronisation needs a good knowledge of Git): a project
  can be a library of Hugh Howey's
  [NEO](https://github.com/hughhowey/neo) writing app, synced with
  Git: its shelves, books, chapters and Darlings are shown as NEO shows
  them, and chapters are written in NEO's own format. See
  [docs/neo-projects.md](docs/neo-projects.md).

- **Web file server**: browse and manage the documents from a browser
  on a phone or computer on the same WiFi network (or on Draftling's
  own access point), including uploads and ZIP downloads, behind a
  password Draftling generates. See
  [docs/wifi-file-server.md](docs/wifi-file-server.md).

- **EPUB reader**: `.epub` books can be read from any folder of the
  card, the root included, with the fonts of the firmware. See
  [Reading books](#reading-books-epub) below.

- **File browser** to open, create, rename, move and copy `.md`,
  `.fountain` and `.txt` files in a project (entries sorted
  alphabetically)

- **Markdown rendering**: headings (H1-H4), bullet and numbered lists,
  blockquotes, code fences, horizontal rules, inline **bold**,
  *italic*, `code` and ~~strikethrough~~ are displayed styled, with
  the markup characters hidden. The line holding the cursor keeps its
  markup visible so it can be edited. On a keyboard layout without `#`
  (such as Ukrainian), type one to four numero signs (U+2116) and a
  space at the start of a line: they become the hashes of a heading.
  Ctrl+Z right after that brings the numero signs back.

- **Support for large files** PSRAM on the ESP32 MCU is efficiently
  utilized to allow multi-megabyte file editing.

- **Split screen editing**: You can split the screen in two equal
  halves, or 1/3 and 2/3 parts, and use a second file for side notes
  or comments. Draftling also supports editing the same file in both
  windows. The split follows the display's long side -- left/right in
  landscape, top/bottom in portrait.

- **Distraction-free typing**: the title bar and status bar disappear
  while you type, and the text area grows into their space without
  moving the text; they come back
  after 30 seconds without a key press, or as soon as there is a
  message to show. Turn it off, or choose
  15, 30, 60 or 120 seconds, in F1 -> Settings -> Editor.

- **Typewriter scroll**: F1 -> Settings -> Editor -> "Typewriter
  scroll" (off by default) keeps the row you are writing at 30%, 50% or
  70% of the screen height, or at the bottom, right above the status
  bar, and moves the text under it. The space above
  the first line of a document stays blank. On an e-paper screen every
  new row then redraws the whole text area.

- **Portrait or landscape**: F1 -> Settings -> Display -> "Orientation"
  turns the whole UI 90 degrees. Takes effect after a restart.

- **Synchronizing your files with a Git repository** using a real,
  built-in Git client that speaks the standard smart-HTTP protocol
  (`git-upload-pack` / `git-receive-pack`). A full commit history is
  kept locally in `.git/` on the SD card. Each sync commits your
  local edits, fetches the remote branch, fast-forwards or rebases
  your commits on top of it, performs a three-way merge (conflicts
  are committed as-is with `<<<<<<<` / `=======` / `>>>>>>>` markers),
  writes the result back to the SD card and pushes to the server. Each
  project is synced with its own repository. The WiFi networks (one or
  several, for example home and work) are
  configured in `wifi.cfg` on the SD card and the Git credentials in
  each project's `git.cfg` -- or, for WiFi, picked from an on-device
  scan (F1 -> Connectivity -> WiFi -> Choose network), which adds them to `wifi.cfg` for you. Public
  and private repositories on GitHub and other standard Git HTTP hosts
  are supported. See [docs/git-sync.md](docs/git-sync.md).

- **Firmware update from the SD card or over WiFi** on the
  MicroJournal Rev.7: copy the board's image to the card, or let the
  device download the newest release, from F1 -> System & Storage. See [docs/firmware-update.md](docs/firmware-update.md).

- **Auto-save**: F1 -> Settings -> Editor -> "Auto-save when typing
  pauses" (off by default) saves every open document that has a file
  name once no key has been pressed for 2 s, 10 s, 30 s or 1 minute,
  so a device switched off with its power switch keeps what was
  typed. A new, untitled document is saved once you give it a name
  (Ctrl+S). Before anything that restarts the device or hands the
  card to a computer (SD card via USB, Sync via browser, the web file
  server, a firmware update, restart to apply settings, factory reset,
  Ctrl+Alt+D), Draftling asks to save unsaved documents ("Save and
  ..." / "Cancel"); with auto-save on it saves them without asking.
  Untitled documents are then saved as `draft_NNN` in the last
  project.

- **File names from the text**: with F1 -> Settings -> Editor -> "New
  file name based on content" on (off by default), the first save of a
  new document proposes a name made of its first four words, such as
  `History_World_Six_Glasses.md`, instead of `draft_NNN.md`. English
  articles and prepositions and non-ASCII characters are left out; a
  text without any usable word still gets a `draft_NNN` name. You can
  edit the name before saving. Documents saved automatically (before
  sleep, for example) keep the `draft_NNN` names.

- **Per-file metadata saved**: when a `.md` file is closed (or
  before the device enters deep sleep), the editor records the current
  cursor position and scroll line in a hidden sidecar file named
  `.<basename>.meta` next to the document (for example `notes.md` ->
  `.notes.md.meta`), along with the position at the last save. The
  next time the file is opened, the cursor is restored to its previous
  position and the view scrolls so the cursor is visible. F1 ->
  Settings -> Editor -> "Cursor on opening" picks where it goes
  instead: where you left it (the default), where it was when you last
  saved the file, or the end of the document. The `.meta` files are hidden from the file browser (they
  start with a dot) and are ignored by Git sync (which only commits
  `*.md`, `*.fountain` and `*.txt` files).

- **Keyboard layout per file**: with F1 -> Settings -> Editor ->
  "Remember keyboard layout per file" on (off by default), each file
  opens with the keyboard layout you last used in it, and on a split
  screen the layout follows the focus from pane to pane. It is kept in
  the same `.meta` file. A file without a remembered layout, or whose
  layout is no longer among the active ones, keeps the current layout.

- **Color themes** On color LCD boards the editor offers a
  runtime-selectable color theme (F1 -> Settings -> Display -> Color theme):
  green on black (default), amber on dark red, amber on black,
  white on black, or black on beige. F1 -> Settings -> Display ->
  "Anti-aliased text" gives the letters smooth edges on these screens
  (on by default on high-resolution screens, off on low-resolution
  ones).

- **Sync via browser** F1 -> Sync -> "Sync via browser..." -> Start turns the
  serial console into a Kermit file server and asks you to open
  https://bridge.draftling.art/ on a computer connected to the
  device's USB port, which synchronizes the SD card with a Git
  repository without WiFi. Any other Kermit client (e.g. C-Kermit)
  can list, download, upload, rename and delete the files as well.
  The editor is closed while it runs. Until a computer is connected
  over USB the dialog asks for the cable, and it tells you when the
  connection is lost; the device stays awake only while a computer is
  connected. Finished (Enter or Esc) brings everything back. Available only on boards whose
  USB port is wired to the ESP32-S3's native USB (the same boards as
  "SD card via USB" below), not on boards with a USB-to-UART bridge
  such as the Seeed reTerminal E1001 / Sticky and the Elecrow CrowPanel.
  See [docs/sync-via-browser.md](docs/sync-via-browser.md).

- **SD card via USB** On boards whose USB port wires the ESP32-S3's
  native USB controller straight to the connector (Xteink X4 Pro /
  Classic, LilyGO T5 E-Paper S3 Pro / Pro Lite / H752, M5Stack
  PaperS3 and PaperMono, Waveshare ESP32-S3-ePaper-3.97, ESP32-S3-RLCD-4.2,
  ESP32-S3-Touch-LCD-7 / -7B, ESP32-S3-Touch-LCD-3.49 and ESP32-S3-LCD-3.16, all four
  Freenove FNK0104 boards, and the Viewe UEDX24320028E-WB-A), F1 -> System & Storage -> "SD card via USB" opens a picker
  for Off / Read-only / Read-write; the choice applies as soon as you
  leave that picker (Enter to confirm, or Esc to back out unchanged),
  exposing the SD card to a connected computer as a normal USB
  mass-storage drive without removing the card. While it is on,
  editing, creating files, and Git sync are all refused, and the device
  does not go to sleep; switching
  between Read-only and Read-write reconnects the
  USB drive so the computer picks up the new permission, and it
  switches itself back off if no computer has been connected for 5
  minutes. Turning it back off restarts the device -- these boards'
  USB port doubles as the flashing/console interface, and a restart
  is the reliable way to hand it back from this feature's USB mode,
  the same as pressing the physical reset button.


## Keyboard Shortcuts

| Shortcut | Action |
|----------|--------|
| F1 | Open the main menu: Settings, Keyboard layout (when more than one is active), Sync, Connectivity (Bluetooth, WiFi), System & Storage, Sleep now, Help. Enter opens a sub-menu, Esc goes back one level, F1 closes the menu. The letter drawn bold picks its item on the current level: S Settings, K keyboard layout, Y Sync, C Connectivity, T System & Storage, H Help; in Sync: S Synchronize, C Connect a Draftbox repository, B Sync via browser; in Connectivity: B Bluetooth, W WiFi; in Bluetooth: S Scan; in WiFi: C Connect / D Disconnect, N Choose network; in System & Storage: I Hardware information, U SD card via USB, F Format SD card |
| F10 | Help: the shortcuts of the current screen and, in the editor, the formatting syntax of the document (Markdown or Fountain). Up/Down, PgUp/PgDn (or Ctrl+Up/Down), Home/End scroll; Esc or Enter closes it |
| Arrow keys | Move cursor |
| Shift + any movement key | Extend the selection (Shift+Arrows, Shift+Home/End, Shift+PgUp/PgDn, Ctrl+Shift+Left/Right, ...) |
| Home / End | Start / end of the line on screen (a wrapped paragraph has several) |
| PgUp / PgDn | Scroll by page |
| Ctrl+Up/Down | Scroll by page (same as PgUp/PgDn) |
| Ctrl+S | Save file |
| Ctrl+O | Open file browser |
| Ctrl+L | Cycle through the active keyboard layouts (see [Keyboard Layouts](#keyboard-layouts)) |
| Win+Space | Cycle keyboard layout (same as Ctrl+L) |
| Ctrl+M | Menu (same as F1) |
| Ctrl+P | Enter deep sleep. With unsaved changes in any open document, a dialog offers Save and sleep / Sleep without saving / Cancel |
| Ctrl+G | Git sync of the current project (commit, fetch, rebase/merge, push); with unsaved changes it asks to save them first |
| Ctrl+W | Toggle WiFi (connect / disconnect) |
| Ctrl+F | Find |
| Ctrl+H | Find + Replace (Tab switches field, Enter = next match, Ctrl+Enter = replace + next) |
| Ctrl+C / Ctrl+X / Ctrl+V | Copy / Cut / Paste the current selection |
| Ctrl+Z | Undo, up to the last 10 actions (a run of typing up to a line break or a pause, a run of Backspace or Delete, a paste, a cut, a replacement). Not while append-only editing is on |
| Ctrl+Y / Ctrl+Shift+Z | Redo what Ctrl+Z took back |
| Ctrl+Q | Same as Escape, for keyboards without an Esc key (works on every screen) |
| Ctrl+T | Writing timer (15, 25 or 50 minutes) or word goal (type the number of words; 1000 the first time), shown as a line growing down the right edge of the screen; blinks when the time is up or the goal is reached. No idle sleep while it runs. "Show word count" puts the words written since the start in the top bar (which then stays visible while typing). Again while running: restart, switch or stop |
| Ctrl+A | Select all |
| Ctrl+R | Force full e-paper refresh (clears ghosting; e-paper boards only) |
| Ctrl+B | Cycle backlight / front-light brightness (boards with a controllable backlight) |
| Ctrl+Home/End | Start / end of the paragraph |
| Ctrl+PgUp/PgDn | Start / end of the document (with Shift: select to there) |
| Ctrl+Left/Right | Word movement |
| Ctrl+1 | Single-pane mode (full editor) |
| Ctrl+2 | Split into two equal panes (left/right in landscape, top/bottom in portrait) |
| Ctrl+3 | Split with the first pane at 2/3; press again to toggle the first pane to 1/3 |
| Ctrl+4 | Swap the documents of the two panes (when split); the layout stays |
| Ctrl+Tab | Move keyboard focus to the other pane (when split) |
| Alt+I | File information for the document: words, paragraphs, lines, characters, size in bytes and Git sync status (with the number of lines added and deleted since the last sync), followed by the project information. Counts include unsaved changes. Esc or Enter closes it |
| Escape | Switch to file browser. With unsaved changes, a dialog offers Save and exit / Exit without saving / Cancel (Up/Down + Enter to choose) |

`Ctrl+P` and `Ctrl+1` / `Ctrl+2` / `Ctrl+3` / `Ctrl+4` also work in the file
browser (the split layout applies the next time you open a file). On a
board with two displays `Ctrl+1` / `Ctrl+2` / `Ctrl+3` do nothing (see
"Two Displays").

In the file browser, in the list of projects:

| Shortcut | Action |
|----------|--------|
| Up / Down, Enter | Select and open a project |
| PgUp / PgDn, Home / End | A page up / down, the first / last one |
| N or Ctrl+N | New project (`MyDrafts` is proposed, or `MyDrafts2`, `MyDrafts3`, ... if taken) |
| F2 or Alt+R | Rename the selected project |
| Del or Alt+D | Delete the selected project, after a confirmation. Only allowed when every file in it is safely on the Git server (or the project has no files) |
| Alt+I | Project information: name, number of files, total size and Git sync status |
| Ctrl+G | Git sync of the selected project |

In the file browser, inside a project:

| Shortcut | Action |
|----------|--------|
| Up / Down, Enter | Select and open a file |
| PgUp / PgDn, Home / End | A page up / down, the first / last file |
| / | Search the file names: a prompt opens in the status bar, and the selection moves to the first file whose name contains what you type, ignoring case. Up / Down go to the other matches, Enter opens the file, Esc closes the prompt and keeps the selection |
| Esc or Backspace | Back to the list of projects |
| N or Ctrl+N | New file: pick Markdown (`.md`), Fountain screenplay (`.fountain`) or plain text (`.txt`) with Up/Down + Enter, or press M / F / T |
| F2 or Alt+R | Rename the selected file. The name must end in `.md`, `.fountain` or `.txt`; the saved cursor position (the `.meta` file) moves with it, and changing the extension changes the format |
| Del or Alt+D | Delete the selected file, after a confirmation. Only allowed when the file is safely on the Git server: its current content must already be committed and pushed (see [Git sync](docs/git-sync.md)), so a deleted file can always be recovered from the repository history. The next sync commits the deletion |
| Alt+M | Move the selected file to another project, existing or new |
| Alt+C | Copy the selected file to a project, existing or new, or to this project under another name |
| Alt+I | File information for the selected file and its project (same page as in the editor) |
| F1 / Ctrl+M | Menu |
| F10 | Help (file browser shortcuts) |

## Projects

Every document belongs to a project. A project is a folder in the
root of the SD card; its name may contain letters, digits, spaces,
`-` and `_`, and must not start with a space. The project folder holds
the project's documents, its `git.cfg` (if it is synced) and its Git
history (`.git`). The root folder holds only `wifi.cfg` and no
documents.

The file browser opens on the project you used last. **Esc** (or
Backspace) goes up to the list of projects, **Enter** opens one. Each
project remembers the file you last selected in it, and the selection
returns to that file when you come back to the project. The current
project's name is shown in the status bar of the file browser and the
editor.

- **A new or freshly formatted card** has no project: the device asks
  you to name the first one (`MyDrafts` is proposed).
- **Files that do not belong to any project** (documents in the root
  folder, from a card used before projects existed or copied there
  over USB) are found at boot. A dialog lists them and offers to move
  them to a project. Enter opens the list of projects to pick one,
  with "New project..." at the end; with no project on the card yet
  it goes straight to the name of a new one (`MyDrafts` is proposed,
  or `MyDrafts2`, ... if taken). The files move there together with
  `git.cfg` and the Git history, so the project keeps syncing with
  the same repository; a project that already has its own `git.cfg`
  keeps it (the root one stays where it was), and a moved file whose
  name is taken gets a `-2` (`-3`, ...) suffix. If you are not ready to move them,
  Esc powers the device off (deep sleep); it asks again the next time
  it starts. Esc in the name prompt goes back to the dialog.
  **I** (or "Choose files..." on a touchscreen) lists the files: Enter
  switches a file between "move" and "keep", so it stays in the root
  and the dialog no longer asks about it. The choice is saved on the
  card (`.projects.ignore`) and can be changed later in F1 -> System &
  Storage -> "Files outside projects...". `My Clippings.txt`, which
  e-book reader firmware sharing the card keeps in the root, is always
  left alone.
- **No SD card**: the device asks you to insert one and press Enter to
  restart. The dialog cannot be closed otherwise.

Alt+M moves a file and Alt+C copies one to another project (pick it
from the list, or choose "New project...", which proposes the same
name as N); Alt+C can also copy the
file into the same project under another name. When the name is
already taken in the target project, you are asked for another one.
You stay in the original project afterwards.

In firmware built with the `neo` feature pack (see
[BUILDING.md](BUILDING.md), "Feature packs"), a new project (N in the
list of projects) is a **Draftling project** or a **NEO library**:
after its name, the device asks which. A NEO project holds a library
of Hugh Howey's NEO app brought in with Git sync; see
[docs/neo-projects.md](docs/neo-projects.md).

Git sync (Ctrl+G or F1 -> Sync -> Synchronize), "Connect a Draftbox repository"
and "Sync via browser" work on the current project: the project of
the document being edited, or the project shown or selected in the
file browser. In split-screen mode the two panes can show files from
different projects (in the pane's file selector, Esc goes up to the
list of projects).


## Reading books (EPUB)

Books in the EPUB format can be read on the device. Copy the `.epub`
files to the card in any folder, with "SD card via USB", "Sync via
browser" or a card reader.

Draftling is not meant to replace dedicated e-reader firmware such
as Crosspoint, since it is built around a keyboard. You can, for
example, open an EPUB book in one pane of a split screen and write
your notes in the other. The book viewer uses the editor's monospace
fonts, so formatting and layout are somewhat limited.

- Books in the root folder are listed after the projects, and books
  in a project folder next to its documents: Enter opens one.
- **B** in the file browser, or F1 -> "Open a book...", opens the book
  browser, which shows every folder of the card -- also folders that
  are not projects, and folders inside folders -- with the books in
  them. Enter opens a folder or a book, Backspace goes up a folder,
  Esc goes back to the file browser (or the menu). It is not offered
  while the document in the editor has unsaved changes, since the
  book takes its place.

While reading, the top bar shows the book's title, the chapter (N of
M) and how far into it the page is; the bottom bar the chapter's name
and the keys. There is no cursor: the keys turn pages and scroll.
Headings, bold, italic, lists and quotes are shown formatted, without
their Markdown marks.

Pictures are shown where they are in the text, scaled down to fit the
page (never enlarged); on black-and-white screens they are dithered
into black and white dots. JPEG and PNG pictures are supported, except
progressive JPEGs (some covers and photos) and very large PNGs: those
show their description, `[image: ...]`, instead.

| Key | Action |
|-----|--------|
| PgDn / Space / Right / Ctrl+Down | Next page; on the last page of a chapter, the next chapter |
| PgUp / Shift+Space / Left / Ctrl+Up | Previous page; on the first page of a chapter, the last page of the previous one |
| Down / Up | Scroll one line of text; past the end of a chapter, the next chapter; past its start, the last page of the previous one |
| Home / End | Start / last page of the chapter |
| N / Ctrl+PgDn | Next chapter |
| P / Ctrl+PgUp | Previous chapter |
| C | Contents: the chapters, named as in the book's table of contents (Up / Down, PgUp / PgDn by ten, Enter go there, Esc back) |
| Ctrl+F | Find in the chapter (Enter: next match) |
| Alt+I | Book information: title, folder, size, chapters |
| Ctrl+O | Open another file or book |
| Esc | Close the book |

On a touchscreen a swipe scrolls within the chapter; in the contents
and the book browser a tap selects a row and a second tap opens it.
F10 lists all of this.

The book is read only: typing, pasting and saving do nothing. Closing
it, switching chapters and going to sleep keep the reading position (the
top line of the page)
(in a hidden `.<name>.epub.meta` file next to the book), and the book
opens there next time.

Each chapter is shown with the formatting of the Markdown documents:
headings, bold and italic, lists, quotes, separators and code. The
book's own fonts, styles and layout are not used, and images are
shown as `[image]` (with their description, if the book gives one).
Dashes, curly quotes, the ellipsis and similar punctuation the
firmware's fonts cannot show are replaced by plain ASCII (`--`, `"`,
`...`); text in a script the firmware's language pack does not include
is not shown; see [Keyboard Layouts](#keyboard-layouts). A chapter
larger than the memory set aside for documents is cut short. Books
protected with DRM cannot be opened. Books are never synchronized
with Git. In the file browser, F2 renames a book, Del deletes it after
a confirmation (no Git check: a book is not in Git), and inside a
project Alt+M / Alt+C move and copy it to another project.

## Writing screenplays (Fountain)

Besides Markdown, Draftling edits screenplays in the plain-text
[Fountain](https://fountain.io/syntax/) format. A file whose name ends
in `.fountain` opens in Fountain mode; `N` or `Ctrl+N` in the file
browser followed by "Fountain screenplay" starts a new, untitled
screenplay, and `Ctrl+S` then offers a `draft_NNN.fountain` name.
Saving under a `.md` or `.txt` name switches the document to Markdown
or plain text. In split mode each pane keeps its own
format, so a screenplay can sit next to Markdown notes.

As in the Slugline editor, the screenplay is formatted as you type,
following the Fountain rules:

- **Scene headings** -- a line starting with `INT.`, `EXT.`, `EST.`,
  `INT./EXT.` or `I/E` after a blank line -- are bold. Force one with a
  leading `.`.
- **Character** names -- an all-uppercase line after a blank line,
  optionally with an extension such as `(V.O.)` -- are indented, and
  the lines below them are laid out as **dialogue** and
  **parentheticals** until the next blank line. Force a mixed-case name
  with `@`; a trailing `^` marks dual dialogue.
- **Transitions** (an uppercase line ending in `TO:`, or forced with
  `>`) are flush right; `>centered text<` is centered.
- `*italic*`, `**bold**`, `***bold italic***` and `_underline_` are
  drawn styled; `~lyrics` and `= synopses` are italic; `#` sections
  look like headings; `===` is a page break; `[[notes]]` are boxed and
  `/* boneyard */` text is struck through.
- A title page (`Title:`, `Credit:`, `Author:`, ... at the top of the
  file) shows its keys in bold.

Markers such as the forcing characters are hidden except on the line
holding the cursor. Three editing helpers are available:

- **Enter** at the end of a scene heading or transition also inserts
  the blank line that must follow it (Shift+Enter inserts a single
  newline).
- **Tab** completes names used in the script: on an empty line it
  offers character names, starting with the one who spoke before the
  last speaker; on a partly typed line (e.g. `br` or `int`) it offers
  matching character names, scene headings and transitions. Press Tab
  again for the next suggestion.
- **Name suggestions**: while you type a character cue (capitals after
  a blank line, or a name forced with `@`), the known character names
  that start with the typed letters drop down under the cursor. Up/Down
  pick a name, Enter or Tab inserts it, Esc closes the list; any other
  key just keeps typing. Turn it off with F1 -> Settings -> Editor ->
  "Suggest character names".
- **Capitalized scene headings**: with F1 -> Settings -> Editor ->
  "Capitalize scene headings" on (off by default), letters typed into
  a scene heading come out as if Caps Lock were on -- everything after
  `int. ` / `ext. ` (and the other scene prefixes) or after a forcing
  `.` at the start of the line. Shift then types lower case, as with
  Caps Lock.



## Sleep

The device enters deep sleep automatically after the inactivity timeout
(F1 -> Settings -> System -> "Standby timeout"), and you can put it to sleep on
demand with **Ctrl+P** or the **F1 -> "Sleep now"** menu entry. Wake
with the boot / power button, or a touchscreen tap on boards that
support it.

Depending on the hardware, the device wakes up from deep sleep on a
boot or power button, or on a touchscreen tap where the hardware allows
it; on a few boards only the RESET button wakes it (see
[HARDWARE.md](HARDWARE.md)).

An automatic (timeout) sleep always saves any unsaved changes first; a
new document that was never saved gets a name of the form
`draft_001.md` in the project you worked in last. A sleep you trigger
yourself asks what to do when an open document has unsaved changes, in
either pane of a split screen -- **Save and sleep**, **Sleep without
saving** (the edits are dropped, in both panes), or **Cancel**. A new
document asks for its name first; then trigger the sleep again.

After waking, Draftling starts in the file browser, in the project
you worked in last. When a book was being read at the time it went to
sleep, the book opens again instead, on the page it was left at.


## Pairing a New Keyboard

If you want to pair a different keyboard (or re-pair after a factory reset
of the keyboard), you need to erase the stored BLE bond first.  There are
three ways to trigger **Forget All Keyboards**:

- **Wakeup / boot button -- 2-second hold**: on every board that has a
  wakeup or boot button (GPIO18 on the Waveshare RLCD-4.2, GPIO0 on most
  others), hold the button for at least 2 seconds.  The device immediately
  drops the current connection, clears all stored pairings, and starts
  scanning for a new keyboard.
- **Side key on LilyGO T5 E-Paper S3 Pro H752 -- 2-second hold**: the side
  key on GPIO48 normally injects F1 (menu) on a short press.  Holding it
  for 2 seconds triggers Forget All instead.
- **"Forget KB" button on the BLE-prompt screen** (boards with a
  touchscreen): when the device is waiting for a keyboard to connect, the
  BLE-prompt screen shows a small **Forget KB** button to the left of the
  **Off** button.  Tapping it has the same effect as the 2-second hold.

After triggering any of these actions the device starts scanning
immediately; connect your new keyboard and it will pair automatically.


## Split-screen Editing

The editor can show two documents at once. **Ctrl+2** divides the
screen into two equal panes; **Ctrl+3** makes the first pane bigger
(2/3) and a second **Ctrl+3** flips it to 1/3. **Ctrl+4** swaps the
two panes' documents, each keeping its place in the text; the sizes
stay as they are, and the focus moves with the document. **Ctrl+1**
returns to a single pane.

The split always divides the display's **long side**: in landscape you
get left / right panes, in portrait (F1 -> Settings -> Display ->
"Orientation") you get top / bottom panes. "First pane" is the left one
in landscape, the top one in portrait.

Each pane opens a file for itself: while split, **Ctrl+O** opens the
file browser for the focused pane, so the picked file loads into that
pane while the other pane keeps its document. **Esc** closes the
focused pane's file; a file open in both panes stays open in the other
one. The two files can come
from different projects: Esc in the pane's file selector goes up to
the list of projects (and does nothing there); Ctrl+Tab leaves the
selector without opening a file. **Ctrl+Tab** moves
keyboard focus between the two panes; the focused pane shows the active
cursor and receives all editing keys.

Opening the same file in both panes shares a single in-memory copy of
the document (the panes are two views of the same buffer), so you can
edit or read two parts of one file at once and edits in one pane are
reflected in the other. The current split layout is remembered across
reboot and deep sleep.

### Two Displays

A board with two displays ([Draftek experiment
#004](HARDWARE.md#draftek-experiment-004)) is always split: each
display shows a document of its own, over its full size, with its own
title and status bar. **Ctrl+Tab** moves the keyboard to the other
display and **Ctrl+4** swaps the two documents; Ctrl+1, Ctrl+2 and
Ctrl+3 do nothing. The file browser opens on the display being typed
on. The menu, settings and help open on the first display, while the
second one keeps showing its document.

Where the displays can report back (as on that board), the device checks
them at startup. When only one responds, it uses that one
alone, whichever it is, and works like a board with a single display
(Ctrl+1, Ctrl+2 and Ctrl+3 split it). F1 -> System & Storage ->
"Hardware information" shows the state of both.


## Touch Operations

On boards with a touchscreen, touch input works alongside the
Bluetooth keyboard -- you can use either, or both. All gestures are
summarized below.


### In the editor

| Gesture | Action |
|---------|--------|
| Single tap | Move the cursor to the tapped position |
| Double tap | Select the word at the tapped position |
| Drag up / down | Scroll the document line by line, following the finger (one line per line-height of travel) |
| Swipe up / down (fast flick) | Scroll by roughly one screen |

A drag that moves more than a few pixels never moves the caret -- the
tap-to-cursor action only fires for short, stationary taps.

On the e-paper PaperS3 the gestures are the same, but the slower
refresh rate (~80-150 ms per partial update, several seconds for a
full refresh) means the visible response to a drag is less smooth
than on the color-LCD JC3248W535.

### In menus and the file browser

| Gesture | Action |
|---------|--------|
| Tap a row | Highlight that row (same as moving with arrow keys) |
| Tap the highlighted row again | Activate it (same as pressing Enter) |

This two-step "highlight then activate" flow mirrors the keyboard
"arrows + Enter" interaction and avoids accidental activations on
imprecise taps.



## Keyboard Layouts

Draftling comes in several **language packs**: separate firmware
images, each with US-English plus the keyboard layouts, input methods
and fonts of its languages. The [web flasher](https://flasher.draftling.art/)
offers the packs available for each board; to build one yourself, see
[BUILDING.md](BUILDING.md#language-packs).

| Language pack | Keyboard layouts | Typing guide |
|---------------|------------------|--------------|
| Default | US-English, Colemak, Dvorak and the other layouts listed below | [default](docs/typing/default.md) |
| Japanese, Korean, Vietnamese | US, Japanese (romaji to kana and kanji), Korean (2-set Hangul), Vietnamese (Telex input) | [Japanese](docs/typing/japanese.md), [Korean](docs/typing/korean.md), [Vietnamese](docs/typing/vietnamese.md) |
| Chinese | US, Simplified Chinese (pinyin) | [Chinese](docs/typing/chinese.md) |
| Indic | US; Devanagari: Hindi and Marathi InScript, Nepali Traditional and Romanized; Bengali: InScript, Probhat, National (Jatiya); Telugu: InScript, Sarala, RTS (phonetic), Pothana, Apple; Tamil: Tamil 99, Tamil Typewriter, Tamil InScript, Taravinyas | [Indic](docs/typing/indic.md) |

All the layouts of a pack are built into its firmware, but at first
only US-English and the pack's main layouts are active (US-English
alone in the default pack). Turn the others on in F1 -> Settings ->
Keyboard -> Active layouts; **Ctrl+L** (or **Win+Space**) cycles
through the active ones, and so does the keyboard layout entry of the
**F1 menu**. The current layout is shown in the title bar when more
than one is active. Draftling can also remember the layout of each file:
F1 -> Settings -> Editor -> "Remember keyboard layout per file".

The **default language pack** has these 31 layouts:

| Code | Layout |
|------|--------|
| US | US-English (QWERTY) |
| HR/SI | Croatian / Slovenian (QWERTZ) |
| CRH | Crimean Tatar, Latin ([Ave Team](https://keyboard.aveteam.org/en/crh-more)) |
| CRH-B | Crimean Tatar, Latin, variant B (i and dotless i keys swapped) |
| CZ | Czech (QWERTZ) |
| DK | Danish (QWERTY) |
| CLM | English (Colemak) |
| DV | English (Dvorak) |
| GB | United Kingdom (QWERTY) |
| FR | French (AZERTY with accents) |
| FR-AF | French (AZERTY, AFNOR standard of 2019) |
| FR-LX | French (AZERTY, as on Linux) |
| BEPO | French (BEPO) |
| BE | French (Belgium) |
| FR-CA | Canadian French, traditional (QWERTY) |
| FR-CH | Swiss French (QWERTZ) |
| DE | German (QWERTZ with umlauts) |
| DE-CH | Swiss German (QWERTZ) |
| HE | Hebrew (Israeli standard) |
| HU | Hungarian (QWERTZ) |
| IT | Italian (QWERTY with accents) |
| NO | Norwegian (QWERTY) |
| PL | Polish, programmers (QWERTY, Polish letters on AltGr) |
| PT | Portuguese, Portugal (QWERTY) |
| BR | Portuguese, Brazil (ABNT2) |
| RO | Romanian, standard (QWERTY) |
| SK | Slovak (QWERTZ) |
| ES | Spanish, Spain (QWERTY) |
| SE/FI | Swedish / Finnish (QWERTY) |
| TR | Turkish Q (QWERTY) |
| UA | Ukrainian (Cyrillic) |

The accent keys of the European layouts are dead keys, as on a
computer: press the accent, then the letter (acute + e gives e-acute).
The accent followed by Space types the accent alone. The key left of Z
on European keyboards (`<` `>`) works on all of these layouts.

With an input method (Vietnamese, Korean, Japanese, Chinese, and the
Tamil layouts other than InScript), the text being typed is composed
right in the document, and candidates to pick from are listed in the
status bar. The full details of every pack are in
[docs/language-packs.md](docs/language-packs.md).


## Formatting the SD card

F1 -> System & Storage -> "Format SD card..." erases everything on the card (all
projects with their documents, `git.cfg` files and Git histories, and
`wifi.cfg`) and creates a fresh
FAT file system on it. If a WiFi network is configured, you are first
asked whether to keep the WiFi settings: if you keep them, a new
`wifi.cfg` with the same networks and passwords is written to the
formatted card; if you erase them, the device also forgets the network
it remembers in its own memory. You then confirm twice (Cancel is
preselected both times). Unsaved changes are lost. The device restarts
when formatting is done and asks for the name of a new project.

## Configuration Files

`wifi.cfg` goes in the SD card root; `git.cfg` goes in a project
folder (one per project).

### WiFi (`wifi.cfg`)

The file lists one or more WiFi networks, up to 8: for each, an
`ssid=` line with the network's name and a `password=` line with its
password (`""` for an open network). Both are written in double
quotes; a double quote inside them is written `\"` and a backslash
`\\`. A network whose name or password is not in quotes is ignored.
Lines starting with `#` are comments.

```
ssid="Home"
password="MyPassword"

ssid="Joe's \"Office\""
password="Another\\Password"
```

(the second network is named `Joe's "Office"`, its password is
`Another\Password`.)

`Ctrl+W` (or F1 -> Connectivity -> WiFi -> "Connect to ...") joins one
of them: with a single network it connects straight away, as before;
with several it first scans for the networks in range and tries them
in the order of the file, so put the one you use most first. If none
is in range, the status bar says so.

The earlier format -- two lines, the network name and the password,
without `ssid=` / `password=` -- is still read as one network:

```
MySSID
MyPassword
```

You do not have to edit this file by hand: F1 -> Connectivity -> WiFi ->
"Choose network..." scans for visible networks, lets you pick one and (if
it is not open) type its password, then adds it to `wifi.cfg` on a
successful connection (or updates its password there); the file is then
rewritten in the format above. A network already in `wifi.cfg` is
marked `[saved]` in that list and connects without asking for the
password. Editing the file directly still works too -- `Ctrl+W` reads it
fresh on every call, so a hand-edited file always takes effect on the
next connect. Spaces inside the quotes are part of the name or
password.

Firmware before this format read only the first two lines: if you go
back to an older version, put the file back into the two-line form.

### Git Sync (`git.cfg`)

Each project has its own `git.cfg`, in the project folder
(`/<project>/git.cfg` on the card), and syncs with its own repository;
a project without one is not synced. The file consists of several
`key=value` lines. `repo_url` and `token`
are required; everything else is optional. The `token` is used as the
HTTP Basic password -- on GitHub this is a Personal Access Token (a
classic token needs `repo` scope; a fine-grained token needs
read/write "Contents" permission). **Keep this file private.**

```
repo_url=https://github.com/user/repo
branch=main
token=ghp_xxxxxxxxxxxx
path=notes/
username=x-access-token
author_name=Jane Doe
author_email=jane@example.com
```

| Key | Required | Meaning |
|-----|----------|---------|
| `repo_url` | yes | Repository URL. A trailing `.git` is optional. |
| `token` | yes | HTTP Basic password / access token. |
| `branch` | no | Branch to sync (default `main`). |
| `path` | no | Sync into this sub-directory of the repo instead of its root. |
| `username` | no | HTTP Basic user (default `x-access-token`, which works for GitHub). |
| `author_name` / `author_email` | no | Identity stamped on commits Draftling creates. |

#### Connecting a Draftbox repository

With a [Draftbox](https://github.com/clackups/draftbox) server (such as
`draftbox.art`) you do not have to write `git.cfg` yourself. On the
Draftbox website, create an access token for your repository with a
one-time password. Then, in the project to connect, choose F1 -> Sync ->
"Connect a Draftbox repository..." (if WiFi is not connected yet, the device first
connects to the network from `wifi.cfg`, as `Ctrl+W` does): choose
`draftbox.art` or "connect to a different server..." with Up/Down and
press Enter (for a different server, type its name and press Enter), then type the 8-digit
password and press Enter again. The
device exchanges the password for the token over HTTPS and writes the
repository URL, token, user name and branch it receives into the
project's `git.cfg` (`repo_url`, `token`, `username`, `branch`). Any previous `path` line
is removed, so the whole repository is synced; other lines (e.g.
`author_name`) are kept. Each password works only once. The token
must be bound to one repository: a global token is refused with
"global token, use a repository-specific one". On any error `git.cfg`
is not modified. The progress and the result -- success or the
reason for a failure -- are shown in a pop-up; close it with Enter or
Esc.

The full protocol, history layout and conflict behaviour are described
in [docs/git-sync.md](docs/git-sync.md).

## Building the firmware

The project supports a number of ESP32 devices. Some of them are
ready-made and equipped with a battery, while others need a custom
enclosure.

See [HARDWARE.md](HARDWARE.md) for the full list of supported
hardware. See [BUILDING.md](BUILDING.md) for firmware compilation
instructions.

The Linux program is built with `make` in `linux/`, which can also
produce a Debian package and Flatpak bundles; see
[linux/README.md](linux/README.md). The web client is built with
`make` in `web_client/` (Emscripten); see
[web_client/README.md](web_client/README.md).


## Use of LLM

Most of the code has been generated by Claude AI under my thorough
supervision. As this is a non-commercial and open source project, the
author would never find enough time to program it by hand.

If anyone finds any copyright infringement in the source code, the
original authors are welcome to contact me and negotiate a satisfying
solution.


## Acknowledgements

Draftling is built on the work of many others:

- [ESP-IDF](https://github.com/espressif/esp-idf) (Apache 2.0) and
  [LVGL](https://github.com/lvgl/lvgl) (MIT); the e-paper boards with
  a parallel panel use [epdiy](https://github.com/vroland/epdiy)
  (LGPL 3.0).
- Fonts: [Greybeard](https://github.com/flowchartsman/greybeard) (MIT)
  and [Hack](https://github.com/source-foundry/Hack) (MIT / Bitstream
  Vera License) for the Latin and European scripts;
  [Noto Sans Mono](https://github.com/notofonts/latin-greek-cyrillic),
  [Noto Sans Devanagari](https://github.com/notofonts/devanagari),
  [Noto Sans Bengali](https://github.com/notofonts/bengali),
  [Noto Sans Telugu](https://github.com/notofonts/telugu) and
  [Noto Sans Tamil](https://github.com/notofonts/tamil),
  [Fusion Pixel Font](https://github.com/TakWolf/fusion-pixel-font) and
  [GNU Unifont](https://unifoundry.com/unifont/) (SIL Open Font License
  1.1) for Vietnamese, the Indic scripts and CJK.
- [HarfBuzz](https://github.com/harfbuzz/harfbuzz) (Old MIT license)
  shapes Devanagari, Bengali and Telugu on the device.
- The Japanese and Chinese input methods use dictionaries derived from
  [Mozc](https://github.com/google/mozc) (BSD 3-clause / IPAdic) and
  the Android Open Source Project's PinyinIME (Apache 2.0).
- Keyboard layouts and input methods follow the
  [m17n](https://www.nongnu.org/m17n/) database and XKB layouts, the
  Keyman Tamil keyboards and Bandhan Pramanik's
  [Taravinyas](https://github.com/BandhanPramanik/tamil-input-engine-checkbox)
  input engine (reimplemented, no code reused).
- The Xteink X4 and reTerminal Sticky support builds on the
  reverse-engineering of the [FreeInk SDK](https://github.com/Free-Ink/freeink-sdk)
  (MIT).
- Thanks to u/Far-Sentence-8889 on Reddit, whose
  [post](https://www.reddit.com/r/writerDeck/comments/1y71fdo/long_post_to_install_draftling_on_micro_journal/)
  showed how to open the MicroJournal Rev.7 and reach its USB port
  ([docs/microjournal.md](docs/microjournal.md#reaching-the-t5s-usb-port)).

The license files of the fonts and dictionaries are next to them in
`firmware/components/fonts/` and `firmware/components/ime/dict/`.


## License

This project is licensed under the MIT License. See [LICENSE](LICENSE) for
details.

Copyright (c) 2026 clackups@gmail.com

Fediverse: [@clackups@social.noleron.com](https://social.noleron.com/@clackups)
