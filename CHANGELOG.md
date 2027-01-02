# Changelog

All notable user-facing changes to Draftling are recorded here, starting
from the first published release (`v1.0.1`). Older history is available
in the git log.

## [Unreleased]

## [1.0.38] - 2027-01-02

### Added

- **Draftek experiment #001.** A WEMOS LOLIN S3 Pro wired to a
  Waveshare 7.5" e-Paper HAT (V2) (`draftek_exp001`): the 7.5"
  800x480 e-paper with the fast refresh of the other 7.5" boards,
  MicroSD, battery level, SD card via USB and Sync via browser. See
  HARDWARE.md for the wiring.

- **Draftek experiment #002.** A WEMOS LOLIN S3 Pro wired to a 5.83"
  648x480 e-paper module (`draftek_exp002`), with the fast refresh of
  the 7.5" boards, MicroSD, battery level, SD card via USB and Sync via
  browser. See HARDWARE.md for the wiring.

- **Draftek experiment #003.** A WEMOS LOLIN S3 Pro wired to a 5.1"
  384x160 LCD with four grey levels and a backlight
  (`draftek_exp003`), with MicroSD, battery level, SD card via USB and
  Sync via browser. See HARDWARE.md for the wiring.

- **Two displays, two documents.** A board can have two displays of the
  same kind: each always shows a document of its own, with its own
  title and status bar. Ctrl+Tab goes to the other display, Ctrl+4
  swaps the two documents. Menus and help open on the first display
  while the second one keeps its document in view. If only one display
  responds when the device starts, that one is used alone, like on any
  other board; the Hardware information page shows which are there.

- **Draftek experiment #004.** The first board with two displays: a
  WEMOS LOLIN S3 Pro wired to two 4.2" 400x300 reflective LCDs
  (`draftek_exp004`), with MicroSD, battery level, SD card via USB and
  Sync via browser. Both versions of the display module work;
  Ctrl+Alt+D switches between them. See HARDWARE.md for the wiring.

- **Draftek experiment #005.** A WEMOS LOLIN S3 Pro wired to a 5.76"
  920x680 e-paper panel (`draftek_exp005`), with a fast refresh for
  typing, MicroSD, battery level, SD card via USB and Sync via browser.
  It sleeps for moments between key presses to save power. See
  HARDWARE.md for the wiring.

- **Draftek experiment #006: write on an HDMI monitor.** A WEMOS LOLIN
  S3 Pro wired to a Sipeed SPI2HDMI module (`draftek_exp006`), which
  shows Draftling on a monitor or TV, with MicroSD, SD card via USB and
  Sync via browser. F1 -> Settings -> Display -> "Resolution" offers
  640x480 and 1280x720. See HARDWARE.md for the wiring.

- **Typewriter scroll at the bottom.** F1 -> Settings -> Editor ->
  "Typewriter scroll" has a new choice, "bottom": the row you are
  writing stays the lowest one, right above the status bar, and the
  text moves up as you write.

- **Search in the file browser.** Inside a project, press `/` and type
  a part of a file name: the selection moves to the first file that
  contains it, in upper or lower case. Up / Down go to the other
  matches, Enter opens the file, Esc closes the search.

- **File names from the text.** With F1 -> Settings -> Editor -> "New
  file name based on content" on, saving a new document proposes a name
  made of its first four words, without English articles, prepositions
  and non-ASCII characters, instead of `draft_001`. Off by default.

- **PgUp / PgDn and Home / End in the file browser** move the selection
  by a page and to the first or last row, in the files of a project and
  in the list of projects.

### Changed

- **Git sync shows how far it is.** The status line counts the files
  while a sync commits the local changes, prepares the upload, unpacks a
  download and writes the files to the card, so a long first sync no
  longer looks stuck.

- **A project can have up to 1024 text files.** In a project with more,
  the file browser shows the first 1024 by name and a message says so;
  the others stay on the card and are still synchronized with Git. New
  files, copies and moves into a full project are refused. Those who
  build the firmware can change the number
  (`CONFIG_DRAFTLING_PROJECT_MAX_FILES`).

- **Longer battery life with a Bluetooth keyboard.** The Bluetooth
  radio now switches off between the keyboard's packets, and the device
  asks keyboards for slightly longer pauses between them (15 ms), so
  that there is time to switch it off. On a board with a 3.5" color
  LCD at 5% backlight this took the consumption between key presses
  from 85 mA to 65 mA. Battery boards with an e-paper screen or a
  reflective LCD also sleep for moments between key presses: on one
  with an e-paper screen the consumption went from 65 mA to 32 mA. If a
  computer does not find such a device after you plug in the USB cable,
  press any of its buttons briefly. HARDWARE.md lists the boards ("Power
  saving between key presses").

### Fixed

- **No more standstill while typing fast in a long paragraph.** The
  screen could stop following until typing paused, for several seconds
  in a paragraph of 1500 characters or more. It now keeps up with what
  you type, and more keys are kept waiting before any are lost.

- **Split screen: the file selector no longer covers the status bar.**
  It did when it was opened right after typing, while the status bars
  were hidden.

- **Projects with many files open quickly.** With thousands of files in
  a project, the device stood still for a long time when it opened the
  project, and it could run out of memory.

- **Deleting a large project no longer looks like a freeze.** The device
  first compares every file with the copy on the Git server, then
  deletes them one by one, and did not react meanwhile. Both are faster
  now and show how far they are; Esc stops the comparison. The same
  goes for the project information (Alt+I).

- **Opening, saving and closing files is fast in a large project.** In a
  folder of 3900 files, saving took over 10 seconds and closing about
  as long, even without changes; now both take less than half a second.
  A save is still safe against a power loss: the whole new text is on
  the card before the old file is touched.

- **No sleep while the SD card is shared over USB.** With "SD card via
  USB" on, the device went to sleep after the standby timeout, even in
  the middle of a copy, and the card vanished from the computer. It now
  stays awake until you turn the sharing off.

- **No sleep in the middle of a Git sync.** A sync that took longer than
  the standby timeout was cut off when the device went to sleep. The
  device now waits for it to finish.

- **No endless Bluetooth negotiation with some keyboards.** With a
  keyboard that wants a shorter connection timeout than the device
  asked for, the two went on negotiating about once a second for as long
  as it was connected, which used the battery.

- **Search for keyboards ends when one connects.** A search still
  running at that moment went on to its end and used the battery.

### Fixed

- **No more standstill while typing fast in a long paragraph.** The
  screen could stop following until typing paused, for several seconds
  in a paragraph of 1500 characters or more. It now keeps up with what
  you type, and more keys are kept waiting before any are lost.

## [1.0.37] - 2026-12-30

### Added

- **ZECTRIX NOTE4 Developer Kit (monochrome).** Write on the 4.2"
  e-paper screen with a Bluetooth keyboard and save documents in
  internal flash. With the fast refresh, the default, new letters
  appear while earlier ones finish darkening; Ctrl+R clears ghosting.

- **Factory reset image for ESP32-S3 boards.** `misc/s3_factory_reset`
  builds a small firmware that erases every Draftling setting (WiFi
  and Bluetooth pairings included) without touching documents, for
  when a setting keeps Draftling from starting. Flash Draftling again
  afterwards. See its README.md.

- **Hosyond ES3C40P.** This copy of the Freenove FNK0104S 4" board has
  another display panel and now works with the FNK0104S firmware. Its
  picture used to come up shifted to the right; the firmware now sets
  up the display in a way that suits both boards.

- **English (Colemak) keyboard layout.** Open Settings -> Keyboard ->
  Active layouts to enable Colemak (CLM). Ctrl and Alt shortcuts follow
  the Colemak letters, and the Caps Lock key is Backspace, as standard
  on Colemak.

- **Markdown headings on keyboards without a hash sign.** Some layouts,
  such as Ukrainian, have a numero sign (U+2116) but no `#`. One to
  four numero signs at the start of a line now turn into hashes when
  you type a space after them, and the line becomes a heading. Press
  Ctrl+Z right away to keep the numero signs.

- **Typewriter scroll.** F1 -> Settings -> Editor -> "Typewriter
  scroll" keeps the row you are writing at a fixed height of the
  screen, 30%, 50% or 70% from the top, and moves the text instead.
  At the start of a document, also an empty one, the space above stays
  blank. Drag the text on a touch screen to look elsewhere; the next
  key brings the cursor's row back. Off by default.

- **Keyboard layout remembered for each file.** Turn on F1 ->
  Settings -> Editor -> "Remember keyboard layout per file", and every
  file opens with the layout you last used in it. On a split screen the
  layout switches when you move between the panes. Off by default.

### Changed

- **Faster, smoother typing on the LilyGO T5 4.7" (ESP32-S3) and the
  MicroJournal Rev.7.** Letters start to appear at once and keep
  darkening while you type on; before, the screen finished one update
  before it started the next. Only the pixels that change are driven.
  This fast refresh is the default; F1 -> Settings -> Display ->
  "Refresh: standard" brings the previous method back (restart to
  apply). Ctrl+R redraws the whole screen.

- **Lower power use on ESP32-S3 boards.** The processor now slows down
  to 80 MHz whenever it has nothing to do and returns to full speed for
  typing, screen updates and syncing. Some boards already did this. The
  Waveshare RLCD-4.2 and the MicroJournal Rev.8, which always ran at
  80 MHz, now speed up when there is work.

- **Anti-aliased text is off by default on low-resolution color
  screens.** On boards with a small, low-resolution color LCD (such as
  the Freenove boards, the MicroJournal Rev 5 / Rev.6 or the Guition
  JC4827W543C) the smoothed letters looked blurred, so the setting now
  starts off there. High-resolution screens keep it on. A choice you
  already made in F1 -> Settings -> Display -> "Anti-aliased text" is
  kept.

### Fixed

- **Bluetooth keyboards that connect but type nothing.** Draftling now
  subscribes to a keyboard's keys the way the Bluetooth standard asks
  for; some keyboards may have ignored the old request without any
  error. And a keyboard that no longer remembers its pairing (after a
  reset, for example) is paired again instead of being shown as
  connected without typing.

- **ISO keyboards: the two extra keys work on every layout.** On US,
  Ukrainian and other layouts without a character of their own for it,
  the key left of Z did nothing; it now types `\` and, with Shift, `|`.
  The key left of Enter types the layout's backslash-key character
  (Ukrainian: ghe with upturn) also on keyboards that send it with the
  separate ISO key code.

- **Quit and sleep ask about both panes.** With a split screen, "Quit
  Draftling", Ctrl+P, "Sleep now" and the Power button only asked about
  unsaved changes in the pane you were typing in and saved the other
  one silently. They now ask whenever any open document has unsaved
  changes, and "without saving" applies to all of them. If a document
  cannot be saved, Draftling stays open.

- **Esc closes a file in a split screen.** The file came back when the
  file selector was left with Ctrl+Tab, also after "Exit without
  saving". A file open in both panes is now closed in the focused one
  only, without a question, and stays open in the other.

- **No more crash when the device goes to sleep by itself.** Going to
  sleep after the standby timeout, without a keyboard or by holding a
  sleep button could restart the device instead, before the open
  documents were saved.

- **Bluetooth typing on the ZSA Wireless Voyager.** Draftling finds
  the keyboard input even when a device offers more than ten Bluetooth
  services. It reuses the saved pairing when reconnecting.

- **Wrong letters from the Logitech Pebble Keys 2 K380s.** After
  connecting, this Bluetooth keyboard could type wrong characters or
  nothing at all (Q gave "a", Enter gave "b"). Draftling now waits for
  the first key press before it works out how a keyboard sends its
  keys.

- **Linux: no more crash when a maximized or fullscreen window is
  resized under Wayland.** Draftling kept drawing at the old size for a
  moment after the window changed size, which some compositors (such as
  Weston in kiosk mode) answer by closing the connection. The program
  now always draws at the window's new size.

## [1.0.36] - 2026-12-13

### Added

- **NEO projects** (a feature pack, not in the web flasher's images,
  since setting up its synchronisation needs a good knowledge of Git:
  build the firmware with `idf.py --feature-pack neo`, or the Linux
  program and the web client with `make FEATURES=neo`; see
  `BUILDING.md`, "Feature packs"): a new project can be a library of
  Hugh Howey's NEO writing app instead of a Draftling project (the
  type is asked after the name). Add the library's `git.cfg` and sync with Ctrl+G; the
  browser then shows NEO's shelves and books, a book's chapters and
  parts by NEO's names ("Chapter 3 - The Storm", "Part II",
  "Prologue"), and its Darlings. Chapters open in the editor with
  NEO's styling (italic, bold, underline, strikethrough, section
  breaks, footnotes) and are saved back as NEO's HTML. N makes a new
  book, chapter or part, K changes a chapter's kind, F2 sets its title,
  S starts a new section; Ctrl+Shift+D in a chapter moves the selection
  to the Darlings, and Enter on a darling puts it back where it was
  cut. In a chapter the keys work as in NEO: Enter twice makes a
  section break, a third Enter starts a new chapter from there,
  Shift+Enter a flush paragraph, Backspace removes a section break
  whole, `--`, `...` and quotes become dashes, ellipses and the
  quotation marks of the book's language, sentences start with a
  capital, Ctrl+B / Ctrl+I / Ctrl+U / Ctrl+Shift+S make the selection
  (or the word at the cursor) bold, italic, underlined or struck
  through (in a chapter Ctrl+B is not the backlight key; F1 -> Settings
  -> Display still sets it), Ctrl+Shift+N adds a footnote and
  Ctrl+Alt+Up / Down (or
  Ctrl+PgUp / PgDn) go to the previous / next chapter. A NEO project syncs every file of the library except `git.cfg`;
  when both sides changed a file, the server's version is kept and the
  device's saved next to it as `*.draftling-conflict.*`. See
  `docs/neo-projects.md`. Follows NEO's file formats as of commit
  `bd76b79f59f52078150bd72580930df3aa75b3be` (2026-12-08) of
  github.com/hughhowey/neo.
- **Auto-save**: F1 -> Settings -> Editor -> "Auto-save when typing
  pauses" saves every open document that has a file name after 2 s,
  10 s, 30 s or 1 minute without a key press, quietly, without a status
  message. Off by default. With it on, a device switched off with its
  power switch (as the Micro Journal Rev.8) keeps what was typed.
  Untitled documents are not saved until you name them (Ctrl+S).
- **Several WiFi networks**: `wifi.cfg` can list up to 8 networks
  (for example home and work), as `ssid="..."` / `password="..."`
  lines (in double quotes, `\"` for a quote and `\\` for a backslash
  inside them). Ctrl+W
  connects to whichever of them is in range, trying them in the order
  of the file. A network chosen in F1 -> Connectivity -> WiFi ->
  "Choose network..." is added to the list instead of replacing it,
  and networks already in the file are marked `[saved]` there and
  connect without asking for the password again. "Format SD card"
  keeps all of them when you keep the WiFi settings. The two-line
  `wifi.cfg` of earlier versions is still read; the device rewrites it
  in the new format the next time it saves a network. An older
  firmware does not read the new format.
- **Your own key map on the Micro Journal Rev.6 and Rev.8**: with F1 ->
  Settings -> Editor -> "Use keyboard.json" on, the built-in keyboard
  takes its keys from a `keyboard.json` file in the top folder of the
  SD card (Rev.6) or the internal storage (Rev.8), in the format of the
  Micro Journal firmware's key map, so an existing file works as it is.
  Draftling adds names for Ctrl, Alt and one-shot modifiers, and
  accepts any character. If the file is missing or has a mistake, you
  are told what is wrong and the keyboard keeps its built-in keys with
  the US-English layout. See docs/microjournal.md.

- **Fast refresh on more e-paper boards**: the Xteink X4 Pro and X4
  Classic (units with an SSD1677 or a UC8179 panel controller), the
  OnePage Reader,
  the Waveshare ESP32-S3-ePaper-3.97, the M5Stack PaperMono and the
  Seeed reTerminal Sticky (SSD1677 units; it replaces the Sticky's
  earlier fast method, which left more artifacts), the Seeed reTerminal
  E1001 and the Seeed TRMNL 7.5" (OG) DIY Kit now
  use a fast refresh by default, after the quick update of the XType
  firmware: only the
  changed part of the screen is redrawn with a short waveform, so typed
  text appears sooner and the screen does not blink. When typing
  pauses, one pass darkens the new text; large changes use the panel's
  own partial update, and every 250 updates the next one redraws the
  whole screen. Ctrl+R redraws it at any time. If you prefer the
  previous behaviour, F1 -> Settings -> Display -> "Refresh: standard"
  (restart to apply) brings it back.
- **Capitalize Fountain scene headings**: a new setting, F1 ->
  Settings -> Editor -> "Capitalize scene headings" (off by default),
  types the letters of a Fountain scene heading as if Caps Lock were
  on: write `int. ` or a forcing `.` and the rest of the heading comes
  out in capitals without holding Shift. The `int`, `ext`, `est`,
  `int./ext` or `i/e` at its start is put in capitals as soon as the
  `.` or space after it makes the line a scene heading.
- **WKS ESP32-S31 CB**: new board, an ESP32-S31 board sold with a
  4.3" 480x272, 4.3" 800x480, 5" 800x480 or 7" 1024x600 touch display
  (`wks_s31_cb`). One image works with all four: it starts with the
  smallest, and Ctrl+Alt+D steps to the next display until the
  picture fills the screen; after the restart the new display type is
  shown for five seconds. A USB keyboard in its USB-A port or a
  Bluetooth keyboard can be used. Sleep turns the display off, and a
  key press or a tap turns it on again; the board is not made for
  battery power. See HARDWARE.md.
- **Waveshare ESP32-S3-Touch-LCD-7B**: new board, the 7" 1024x600
  version of the Touch-LCD-7 with a battery input
  (`waveshare_touch_lcd_7b`): GT911 touch, dimmable backlight, battery
  level, SD card via USB and Sync via browser. It has no wake button:
  press RESET after sleep. See HARDWARE.md.

### Changed

- **Faster, cleaner typing on the Seeed reTerminal Sticky, the
  Waveshare ESP32-S3-ePaper-3.97 and the Xteink X4 Pro / X4 Classic**:
  the fast refresh method (F1 -> Settings -> Display -> "Refresh", the
  default) is now the pulse refresh of SolarOS, as on the Elecrow
  CrowPanel 5.79": only the pixels that change are driven, in a few
  short pulses, and keys typed while earlier ones are still being drawn
  join the next pulse. On the X4 boards this applies to units with an
  SSD1677 panel controller (UC8179 units keep their fast method). Sticky
  units with an SSD2677 panel controller, which had only one method,
  now have the fast one too.

- **Faster typing in long paragraphs**: typing, Backspace or Delete in
  a paragraph that wraps over many rows now redraws only the rows that
  actually change -- from the edited row down to the row where the
  line breaks fall where they were before -- instead of everything
  from the edited row to the end of the paragraph. This speeds up
  typing on every board, and on e-paper boards the refreshed area
  stays small.
- **Faster screen updates on the Elecrow CrowPanel 5.79"**: the panel
  now uses a fast refresh by default, the pulse mode of SolarOS with
  the Fastwave waveform: only the pixels that change are driven, in a
  few short pulses, so typed text appears quickly and the screen no
  longer blinks on every key. After many updates the next large change
  redraws the whole screen; Ctrl+R does it at any time. If you prefer
  the previous behaviour, F1 -> Settings -> Display -> "Refresh:
  standard" (restart to apply) brings it back.

- **Save prompt before a restart or a card hand-off**: SD card via
  USB, Sync via browser, the web file server, a firmware update,
  restart to apply settings, factory reset and switching the display
  type now ask to save unsaved documents first (Save / Cancel) instead
  of saving them without a word or refusing because of a new, unnamed
  document; an unnamed one is saved as a draft. With auto-save on
  they are saved without asking.

- **WiFi switched off after a sync that turned it on**: when Ctrl+G
  (or F1 -> Sync -> Synchronize) has to connect WiFi first, the
  connection is closed again once the sync has finished, which saves
  battery. A connection you made yourself stays on, and so does one
  used meanwhile for something else (Ctrl+W, the WiFi menu, Draftbox,
  a firmware update or the web file server).

- **Seeed reTerminal Sticky: choice of refresh method**: on units with
  an SSD1677 panel controller, F1 -> Settings -> Display -> "Refresh"
  (restart to apply) switches between the standard method, the
  default, and a fast one that updates only the changed part of the
  screen and redraws the whole screen after 120 updates once typing
  pauses. The fast method reacts sooner but leaves more visible
  artifacts; Ctrl+R redraws the screen with it.

- **Finer brightness steps**: the backlight / front-light setting
  (F1 -> Settings -> Display, Ctrl+B) now also offers 5 % and 15 %,
  for writing in a dark room. The Waveshare ESP32-S3-LCD-3.16, whose
  screen is too dark below 25 %, keeps its steps.
- **MicroJournal Rev.8: one image for both display modules**: the
  `microjournal_rev8` image drives the current "type 2" display module
  and the older "type 1" one. It starts with type 2; if the screen
  shows only a band in the middle or nothing readable, press
  Ctrl+Alt+D to switch to the other module. The device saves your
  documents and restarts, shows the new display type for five seconds
  and remembers the choice for later starts. The separate `microjournal_rev8_type2` and `microjournal_rev8_type1`
  images are replaced by this one.

### Fixed

- **Enter at the bottom of the screen no longer leaves a blank page**:
  when the cursor moves below the last row, the text now scrolls so that
  the top 30% or so of the screen still shows the text before the
  cursor. Before, in text with long wrapped paragraphs, the screen could jump
  all the way to the new line, with the cursor at the top of an empty page.

- **Draftbox: long branch or user names refused instead of dropped**:
  when a Draftbox server sent a branch or user name too long for the
  device to store, connecting went ahead without it, so later syncs
  could use the `main` branch or no user name. Connecting now fails
  with "invalid server response" and leaves `git.cfg` unchanged.
- **Ctrl+Alt+D reports when the display type cannot be saved**: if the
  settings storage cannot be written, a message says so instead of
  restarting into the same display.
- **Clearer error for an oversized firmware list**: "Update firmware
  over WiFi" now says the firmware list is too large instead of
  reporting that its download broke off, and an image path too long
  for the device is refused instead of being cut short.

## [1.0.35] - 2026-12-06

### Added

- **More boards and every language in the web flasher**: the web
  flasher (https://flasher.draftling.art/) now offers ready-made
  images for the LilyGO T5 E-Paper S3 Pro / Pro Lite (also the H752
  variant), the Waveshare ESP32-S3-Touch-LCD-3.49, the M5Stack PaperS3
  and the OnePage Reader too, and every board there comes with every
  language pack: default, Japanese / Korean / Vietnamese, Chinese and
  Indic. Pick the language pack under the firmware version.
- **Anti-aliased text on color screens**: on boards with a color LCD
  (and in the Linux and web versions) the letters now have smooth grey
  edges on diagonals and curves instead of hard stair steps, while
  straight strokes and square corners stay crisp. It works for every
  script. Turn it off in F1 -> Settings -> Display -> "Anti-aliased
  text" to get the old pixel-sharp look back; the change shows at once.
- **26 px base font size**: F1 -> Settings -> Editor -> "Base font
  size" has a new, largest step, 26 px, on every board, for reading
  and writing from further away. Its headings are larger still. On
  standard-resolution screens it uses the Hack font of the
  high-resolution boards, since the editor's pixel font ends at 22 px.
- **MicroJournal Rev.6**: new presets for the Micro Journal Rev.6
  writerdeck with its built-in 48-key mechanical keyboard, which
  Draftling reads directly. The keys stay where the
  Rev.6 keycaps show them; Esc, F1, Ctrl, Alt and Tab are on the
  top-left key and the Lower layer (see HARDWARE.md, "Rev.6 keys").
  Documents are kept on the MicroSD card of the display, and any key
  wakes the device from sleep. No Bluetooth. There is one image per
  DevKitC module: `microjournal_rev6` (N16R8) and
  `microjournal_rev6_n8r2` (N8R2).

- **MicroJournal Rev.8**: the reflective-LCD writerdeck with a built-in
  keyboard. The keyboard is read directly,
  with Fn + the number row for F1 - F12; any key wakes the device from
  sleep. There is no MicroSD slot, so the documents are kept in the
  internal flash (8 MB). Sync via browser works on the lower USB-C
  port. Both display modules are supported, with one image each: the
  current one ("type 2", `microjournal_rev8_type2`) and the older one
  ("type 1", `microjournal_rev8_type1`). See
  HARDWARE.md.

### Changed

- **Fewer base font sizes in the Japanese / Korean / Vietnamese,
  Chinese and Indic images**: F1 -> Settings -> Editor -> "Base font
  size" starts at a larger size there. On high-resolution screens the jkv and Chinese
  images offer 16, 20 and 26 px, the Indic image 11, 16, 20 and 26 px;
  on the other screens the jkv and Indic images start at 14 px and the
  Chinese image at 16 px. A size that is no longer offered changes to
  the smallest one offered. The other images keep every size.

### Fixed

- **Faster typing on the 4.2" reflective LCD boards** (Waveshare
  ESP32-S3-RLCD-4.2, MicroJournal Rev.8): the screen no longer
  redraws all of itself on every key, the keyboard is read every
  20 ms instead of at most every 50 ms, and nothing is sent to the
  panel when the picture did not change, so typed text appears
  sooner. Typing in a long paragraph redraws only the rows from the
  cursor on, not the whole paragraph. It also leaves about 780 KB
  more memory free.

- **Typing in long paragraphs lagged**: every key in a paragraph that
  wraps over many rows took longer the longer the paragraph was --
  on the 4.2" reflective LCD about 70-100 ms per key in a paragraph
  of a dozen rows, so a fast typist got ahead of the screen. The editor
  now measures such a paragraph several times faster (about 35 ms per
  key there). This affects every device and the desktop and web
  versions.

- **Status bars in the book reader**: the status bars now hide while
  you turn the pages of a book, as they do while you type, and come
  back after the idle time set in F1 -> Settings -> Editor. Until now
  bars hidden before the book was opened came back after that time and
  then stayed for the rest of the reading.
- **Smooth large headings on standard-resolution screens**: with the
  16, 18 or 22 px base font size, the large headings were distorted or
  blocky, because the editor's pixel font has no sizes that large and
  they were made by stretching smaller ones. They now use the Hack font
  of the high-resolution boards, drawn natively at those sizes, with
  clean diagonals and curves.

## [1.0.34] - 2026-12-04

### Changed

- **Japanese, Korean and Vietnamese in one language pack**: the
  separate Vietnamese, Korean and Japanese firmware images are replaced
  by one, "jkv", with all three input methods and the Japanese and
  Korean characters. VI, KO and JA are all active at first; Ctrl+L
  cycles through them, and F1 -> Settings -> Keyboard -> Active layouts
  turns off the ones you do not need. After installing it, choose your
  active layouts again. Boards with 4 MB of flash (Elecrow CrowPanel
  5.0", Guition JC4827W543C) now take only the default pack, the only
  one that fits them. See
  [docs/language-packs.md](docs/language-packs.md).

### Added

- **Jump to the start or end of the document**: Ctrl+PgUp moves the
  cursor to the beginning of the document and Ctrl+PgDn to its end
  (add Shift to select). In a book they still change chapter.
- **Web file server**: F1 -> Connectivity -> Web file server serves the
  documents to a browser on a phone or computer (not on the OnePage
  Reader, which has too little memory for it): browse, read and edit
  text files, upload, download (several files as one ZIP), rename, move,
  duplicate and delete. It runs on the configured WiFi network (the
  menu names it) or on an access point of its own, "Draftling". The
  page always asks for a password, which Draftling makes up and shows
  in the same menu and on its screen while the server runs; "Generate a
  new password" replaces it, and "Set your own password..." takes one
  you type, which Draftling then never shows again. The QR code on the screen opens the page
  already logged in; with the access point, a first QR code joins the
  phone to its WiFi network, and phones offer to "sign in" to that
  network, which opens the page (the second code, shown after a short
  blank pause with the code on the other side, is only needed if you
  closed that sign-in page); once logged in, the sign-in prompt
  does not come back on that phone. The "draftling.local" option
  under "Start on WiFi" lets you open the page by name on your WiFi
  network as well (on the access point it always works). The page remembers its light or dark mode.
  Only devices on the local network can connect. Based on the work of
  languidlost. See
  [docs/wifi-file-server.md](docs/wifi-file-server.md).

- **Belgian AZERTY layout**: the default firmware now includes BE,
  the Belgian keyboard layout as on Windows. Turn it on in F1 ->
  Settings -> Keyboard -> Active layouts. See docs/typing/default.md.

- **Firmware update from the SD card or over WiFi**: on the
  MicroJournal Rev.7, F1 -> System & Storage -> "Update firmware from
  SD card..." installs a firmware image copied to the top folder of the
  card, and "Update firmware over WiFi..." downloads the newest release
  for the device from the web flasher, with no USB cable. Only an image made for the same board is accepted, and if the
  new firmware does not start, the device goes back to the previous
  one by itself. The MicroJournal Rev.7 needs one more flash over USB
  first (its partition table changes to make room for a second
  firmware slot; settings and documents are kept). See
  docs/firmware-update.md.

- **Cursor position on opening a document**: a new setting, F1 ->
  Settings -> Editor -> "Cursor on opening", chooses where the cursor
  is when you open a document: where you left it (as before), where it
  was when you last saved the file, or at the end of the document.
  Reloading the open document after a Git sync now keeps the cursor
  where it is.

- **Ctrl+Backspace and Ctrl+Delete delete a word**: in the editor,
  Ctrl+Backspace deletes the word to the left of the cursor, together
  with the spaces between it and the cursor, and Ctrl+Delete the word
  to the right with the spaces before it (at the start or end of a line
  they join the line with its neighbour). With a selection they delete
  the selection. Undo brings the word back.

- **Undo and redo**: Ctrl+Z takes back the last change in the editor,
  up to the last 10, and Ctrl+Y (or Ctrl+Shift+Z) puts it back. A
  change is a run of typing (up to a line break, a cursor move or a
  two-second pause), a run of Backspace or Delete, a paste, a cut or
  a replacement. Undo puts the cursor and the selection back where
  they were, and undoing back to the saved text clears the "modified"
  mark. Opening another file, a restart or sleep clears the history,
  and so does a change too large to keep (hundreds of kilobytes).

- **French AZERTY as on Linux**: the default firmware now includes
  FR-LX, the French layout of Ubuntu and other Linux systems ("French
  (alt.)"), next to the classic (Windows) AZERTY. Turn it on in F1 ->
  Settings -> Keyboard -> Active layouts. It types what Linux types:
  AltGr + O is oe, AltGr + 9 is `^`, AltGr gives ae, the circumflex and
  diaeresis letters, `<< >>`, the curly quotes, dashes, no-break spaces
  and dead keys, and Caps Lock types the capital accented letters. See
  docs/typing/default.md.

- **Rounded screen corners on every device**: F1 -> Settings ->
  Display -> "Rounded screen corners", until now only in the web
  client, is on every board and in the Linux program. For a screen
  whose corners are rounded or hidden behind a rounded bezel, pick the
  corner radius in pixels (4 to 64, off by default): the title and
  status bars grow over the corners and their text moves in from
  them, so no letter is cut off, while the text area keeps the full
  width. On color screens it takes effect at once; on e-paper and the
  reflective LCD after a restart.

- **EPUB books in the web client's Files panel**: the Files panel (F9)
  now lists the EPUB books of each project, downloads them on their
  own or in the ZIP files, and uploads .epub files into a project. A
  book that is open in Draftling has to be closed before it can be
  replaced.

- **Swap the panes**: in split screen, Ctrl+4 swaps the documents of
  the two panes. Each keeps its place in the text, the pane sizes stay
  as they are, and the keyboard focus moves with the document.

- **EPUB reader**: books in the EPUB format can be read from any folder
  of the card. Books in the root folder are listed after the projects
  and books in a project next to its documents; B in the file browser
  or F1 -> "Open a book..." browses every folder. Chapters are shown
  with headings, bold, italic, lists and quotes in the firmware's
  fonts, without their Markdown marks and without a cursor; PgDn /
  Space turn the pages and continue into the next chapter, N / P
  change chapter, C lists the contents. The top bar shows the book's
  title, the chapter and the progress through it, the bottom bar the
  chapter's name. The reading position is kept, and a book being read
  when the device went to sleep opens again on waking. Pictures (JPEG
  and PNG) are shown in the text, scaled to fit the screen, and in
  black and white with dithering on monochrome screens. See README.md.
- **Keep some files outside projects**: in the "Files outside
  projects" dialog, I (or "Choose files..." on a touchscreen) lists the
  documents in the root folder; Enter marks one to stay there, and the
  dialog stops asking about it. The choice is saved on the card and can
  be changed in F1 -> System & Storage -> "Files outside projects...".
  `My Clippings.txt`, which e-book reader firmware (Crosspoint,
  Crossink) keeps in the root of a shared card, is always left where it
  is. Based on a contribution by languidlost (PR #115).

- **Documents in the internal flash, for boards without a MicroSD
  slot**: Draftling can now keep the documents, projects and Git
  history in a part of the device's own flash memory instead of on a
  MicroSD card (1 MB on 4 MB-flash boards, 3 MB on 8 MB, 8 MB on
  16 MB). It is set up when the firmware is built; the storage is
  prepared on first start, and F1 -> System & Storage -> "Format
  internal storage..." erases it. A document may take up to an eighth
  of that space (about 120 KB, 380 KB or 1 MB), since saving and Git
  sync need room for copies and the history next to it; the limit is
  shown as "Max file size" on the hardware information page. The first
  board using it is the
  Seeed Studio TRMNL 7.5" (OG) DIY Kit (`seeed_trmnl_75_og_diy`).
- **French AZERTY AFNOR layout**: the default firmware now includes
  the French standard AZERTY of 2019 (FR-AF, https://norme-azerty.fr/)
  next to the classic AZERTY. Turn it on in F1 -> Settings ->
  Keyboard -> Active layouts. It has every character of the standard:
  the capital accented letters with Caps Lock, French quotes and
  no-break spaces, the dead keys, and AltGr + H for the "European"
  letters (schwa, thorn, eth, eng, ...). See docs/typing/default.md.
- **Dvorak and BEPO keyboard layouts**: the default firmware now
  includes the US Dvorak layout (DV) and the French BEPO layout
  (BEPO). Turn them on in F1 -> Settings -> Keyboard -> Active
  layouts. BEPO has all of its AltGr characters and dead keys,
  including dead Greek, macron, stroke, currency, horn, hook and dot
  below, and the default firmware's fonts now also show those
  characters (Greek, the mathematical signs, primes, daggers, the
  opening curly quotes, schwa, Vietnamese letters, ...). See
  docs/typing/default.md for what BEPO's AltGr keys type.
- **LilyGO T5 4.7" E-Paper (ESP32-S3) and MicroJournal Rev.7**: new
  presets `lilygo_t5_47_s3` for the LilyGO T5 4.7" e-paper board
  (ESP32-S3 version, documents on its MicroSD card) and
  `microjournal_rev7` for the Micro Journal Rev.7 writerdeck built
  around it, whose built-in keyboard plugs into the board's USB-C
  port.
- **USB keyboard on any ESP32-S3 board**: a new build option, "Use the
  native USB port as a USB host for a keyboard", lets an ESP32-S3
  board take a USB keyboard on its native USB port instead of offering
  "SD card via USB" there. Keyboards behind a USB hub work too, also
  on the MicroJournal Rev 5. The keyboard needs 5 V from outside, for
  example from a USB OTG splitter with a power input. Such a firmware
  leaves Bluetooth out to save battery. See HARDWARE.md, "USB keyboard
  host".
- **Linux: copy and paste with other programs**: in Draftling for
  Linux, Ctrl+C and Ctrl+X in the editor now also put the selected
  text on the desktop clipboard, and Ctrl+V pastes text copied in any
  other program, on Wayland and X11 desktops alike, including in the
  Flatpak. Windows line ends in pasted text become plain line ends.
- **Draftling in a web browser**: a new web client runs the full
  editor as a web application that fills the browser window, with
  every language, layout and input method built in. Documents and
  settings stay in the browser's own storage, which Draftling asks the
  browser to keep for good (it does not start until the browser
  agrees, so the documents cannot be cleared to make room). Git sync
  and Draftbox work over the browser's connection, with Draftbox
  repositories or any Git server that allows web clients. Ctrl+C,
  Ctrl+X and Ctrl+V use the system clipboard; on a Mac, Command works
  as Ctrl. F11 switches to full screen, where Chrome and Edge also
  pass Esc and their own shortcuts to Draftling. F9 opens a Files
  panel to download a document, a project or everything as a ZIP
  file, and to upload .md, .fountain and .txt files into a project.
  Draftling saves the open documents when the tab is hidden, and asks
  before the page is closed with unsaved changes. The help page (F10)
  lists these browser keys in a "Web browser" section. On phones and
  tablets, a tap on the screen brings up the on-screen keyboard (and
  lets a Bluetooth keyboard type on Android), and a key bar below the
  screen adds Esc, Tab, Ctrl, the arrows and the menu; it hides while a
  physical keyboard is in use. The on-screen keyboard stays up while no
  physical keyboard is in use, and comes back when dismissed. Its word
  suggestions and autocorrection are off. The bar's buttons all fit the
  screen, in two rows on a narrow phone. Back (and Escape on a
  physical keyboard, which Android turns into Back) works as Esc in
  Draftling instead of closing the app; F1 -> "Quit Draftling" saves
  and closes it.
  For phones with rounded screen corners, F1 -> Settings -> Display ->
  "Rounded screen corners" sets the corner radius (16 to 64, in the
  browser's pixels; off by default): in full screen the title and
  status bars then grow over the corners and their text moves in from
  them, so no letter is cut off, while the text area keeps the full
  width of the screen. The key bar's end buttons move in as well.
  F1 -> Settings -> Display -> "Orientation" (as the screen, landscape
  or portrait) and "Rotate 180" turn the whole page at once, so a
  phone whose screen stays in portrait can be used in landscape, on a
  stand with a keyboard, say. On a Mac, iPhone or iPad the hints and
  the help page name the keys as Cmd+ and Opt+ (Command and Option);
  the few shortcuts macOS or the browser keep for Command, such as
  Ctrl+Q and Ctrl+W, still say Ctrl, since Control works there.
  F1 -> Settings -> Display -> "Brightness" (also Ctrl+B) dims the
  whole page, for writing in the dark; a web page cannot change the
  screen's own brightness.

### Changed

- **Git sync asks before saving**: Ctrl+G (or F1 -> Sync ->
  Synchronize) saved every open document without asking. When a
  document of the project being synced has unsaved changes (in either
  pane), a dialog now offers "Save and sync" or "Cancel (do not sync)".
- **Up / Down read through the whole book**: in the book reader, Down
  at the end of a chapter now goes on to the start of the next one,
  and Up at the start of a chapter back to the last page of the
  previous one, as the page keys do. Before, they stopped at the
  chapter's edge.

- **Home / End on the line you see; Ctrl+Home / Ctrl+End on the
  paragraph**: in a paragraph that wraps over several lines, Home and
  End now go to the start or end of the line on screen, and Ctrl+Home
  and Ctrl+End to the start or end of the whole paragraph (before, Home
  and End did that, and Ctrl+Home / Ctrl+End jumped to the start or end
  of the document). With Shift they select, as before. To reach the
  top or bottom of the document, use PgUp / PgDn (or Ctrl+Up /
  Ctrl+Down) repeatedly.

- **Active layouts sorted by language**: F1 -> Settings -> Keyboard ->
  Active layouts lists US-English first and then every other layout
  in alphabetical order of its name, so the layouts of one language
  are next to each other (French AZERTY, AZERTY AFNOR, BEPO, Canada,
  Switzerland). The Swiss and Canadian layouts are now named "French
  (Switzerland)", "German (Switzerland)" and "French (Canada)" there.
  The layout codes in the title bar are unchanged.
### Fixed

- **Typing during a Git sync was lost**: when a sync finished, the open
  document was reloaded from the SD card, and anything typed while the
  sync ran was replaced. A document edited during the sync now keeps
  its text, and the sync summary says it was not reloaded. Documents
  open in the other pane of a split are now reloaded after a sync too.
- **New, never-saved documents were lost on sleep**: going to sleep
  after the standby timeout, with the power or sleep button, or by
  closing the Linux window threw away a new document that had not been
  saved yet (and one open in the other pane of a split even with
  Ctrl+P). It is now saved as `draft_NNN.md` (or `.fountain` / `.txt`)
  in the project you worked in last.
- **Sleep without saving dropped the other pane's changes**: in a split,
  choosing "Sleep without saving" (or "Quit without saving") also threw
  away the unsaved changes of the other pane, which the question was
  not about. Only the document the dialog asks about is dropped now;
  the other one is saved.
- **Restarting lost unsaved changes**: "Restart now to apply changes"
  in the display settings, a factory reset and switching "SD card via
  USB" off restart the device without saving the open documents. They
  are now saved first (new documents as drafts, as above).
- **Ctrl+N in the editor discarded unsaved changes**: pressing Ctrl+N
  while editing replaced the document with a new, empty one without
  asking, and its unsaved changes were lost. Ctrl+N now does nothing in
  the editor; start a new file from the file browser (Esc, then N or
  Ctrl+N), where Esc first asks whether to save the changes.
- **Seeed Studio TRMNL 7.5" (OG) DIY Kit: blank screen**: the firmware
  for this kit was the reTerminal E1001 firmware, but the kit's driver
  board connects the screen to different pins, so nothing was ever
  shown. It now has firmware of its own. The buttons D1 and D2 scroll
  a screen up and down, D4 wakes the device, and the battery level is
  shown.

- **Word movement as on a desktop**: Ctrl+Left / Ctrl+Right (and
  Ctrl+Shift for selecting, Ctrl+Backspace, Ctrl+Delete) now stop
  where desktop text fields do: Ctrl+Right goes to the end of the next
  word instead of the start of the one after it, and punctuation is a
  stop of its own, so in "Hello! World!" Ctrl+Right goes from the start
  to "Hello", then past the "!", and Ctrl+Left from the end stops
  before the last "!". Letters, digits and "_" make up words.
- **Chinese and Japanese candidates no longer vanish**: on smaller
  screens the candidate list in the status bar could disappear while
  typing pinyin or kana -- for example after the eighth letter of
  "changshi" -- so the word could not be chosen. The list now always
  fits the status bar: it is split into more pages where needed, and a
  long run of letters is shown by its end.
- **Garbled screen at some window sizes**: in the web client and the
  Linux program, a window of certain widths (often in portrait: a
  phone held upright, or Orientation set to portrait) showed a sheared,
  repeated picture: the status bar several times side by side and the
  text squeezed into one part of the screen. The screen is now drawn
  correctly at every size. The same could happen on a device with
  some combinations of screen margins and 2x scale.
- **Keyboard layout kept across restarts**: after sleep or a restart
  Draftling always started with the US layout, even when another one
  was in use. It now comes back with the layout that was selected
  last (Ctrl+L, Win+Space or F1 -> Keyboard).
- **File and project names in Latin letters**: while a non-Latin
  layout was selected (Ukrainian, Hebrew, Korean, the Indic layouts,
  ...), typing a name on Ctrl+S, rename or a new project gave a name
  in that script, which other computers and Git hosts handle badly.
  The name prompt now switches to a Latin layout while it is open:
  one of the active layouts if there is one, otherwise US. The
  previous layout comes back when the prompt closes. A file name also
  takes only plain ASCII characters: accented letters and the
  characters other systems refuse or treat specially in file names
  (`\ : * ? " < > | & ' $`) are ignored when typed.
- **Spaces at the end of a full row**: pressing Space at the end of a
  row that was already full seemed to do nothing -- the cursor went
  off the right edge, and the spaces disappeared once the next letter
  was typed. Spaces past the edge now start the next row, so every
  press moves the cursor and the text appears where it is.
- **USB keyboard going silent**: a USB keyboard (M5Stack Tab5,
  MicroJournal, any board with the new USB host option) stopped
  typing, fully or for most keys, after a single failed transfer --
  more likely behind a USB hub -- until it was unplugged. The input is
  now restarted at once. Keyboards that report their keys on two
  interfaces no longer lose keys either.

## [1.0.33] - 2026-11-24

### Added

- **Draftling for Linux as a Flatpak**: Flatpak bundles for 64-bit
  Intel / AMD (x86_64) and 64-bit Arm (aarch64) computers, which
  install on any distribution with Flatpak and run in a Wayland or
  X11 window. Your documents and settings are kept in the app's own
  folder, `~/.var/app/art.draftling.Draftling/`. The Flatpak uses the
  computer's network connection as it is: it has no WiFi menu or
  Ctrl+W, and Git sync simply tries to connect. It also has no
  backlight setting and no battery indicator, which the sandbox
  cannot reach. The Debian package keeps all of these.
- **Word count during a writing sprint**: the Ctrl+T dialog, now
  titled "Start a writing sprint", has a "Show word count" checkbox
  (Enter or Space ticks it). When ticked, the top bar shows how many
  words you have written since the sprint started, next to the
  keyboard layout, for timers as well as word goals; the status bars
  then stay on screen while you type. The setting is remembered.
- **Brazilian Portuguese (ABNT2) keyboard layout**: the default
  firmware now includes the Brazilian ABNT2 layout (BR), with
  c-cedilla on its own key, the acute / grave / tilde / circumflex /
  diaeresis accents, and the extra `/ ?` key left of the right Shift.
  Turn it on in F1 -> Settings -> Keyboard -> Active layouts.
- **Telugu in the Indic language pack**: the Indic firmware now also
  writes Telugu, shaped on the device like on a desktop: vowel signs
  joined to their consonant and conjuncts with the following
  consonants drawn below the first. Five keyboard layouts: Telugu
  InScript (the Government of India standard), Sarala (the frequent
  letters on the home row), RTS (phonetic: type `telugu` or
  `namaskaaram` in Latin letters and see it in Telugu as you type),
  Pothana and Apple (one key per letter; a vowel key after a
  consonant types its sign). Turn them on in F1 -> Settings ->
  Keyboard -> Active layouts. The letters come from Noto Sans Telugu.
  See docs/typing/indic.md.

### Changed

- **Linux: an application icon**: the Linux program now has its own
  icon in the desktop's menu and task bar instead of a generic text
  editor one.
- **Status bars stay for input methods that use them**: when one of
  your active keyboard layouts shows its typing in the status bar --
  Japanese, Chinese, Tamil Taravinyas or Telugu RTS -- the status bars
  no longer hide while you type, so the candidates and the letters
  being composed stay visible. F1 -> Settings -> Editor shows "Hide
  status bars while typing: on (not with ...)" then; remove that
  layout from Active layouts to let the bars hide again.

### Fixed

- **Over-long names and settings no longer act on the wrong file**: a
  file path too long for the editor used to be cut short, so "Save
  as" could write the document under a different, shortened name; it
  is now refused. Copying a file to another project reports a failed
  write instead of leaving an incomplete copy. In `git.cfg`, a
  repository URL, branch or path too long to fit used to be cut short
  and synced against a different place on the server; Git sync now
  stops with "Repository URL or path in git.cfg too long" (or
  "Invalid branch name in git.cfg").
- **Active layouts list stays put when you tick a layout**: in F1 ->
  Settings -> Keyboard -> Active layouts, ticking or unticking a
  layout near the bottom of a long list (as in the Indic pack) no
  longer scrolls the list; only the checkbox changes.

## [1.0.32] - 2026-11-22

### Added

- **Word count goal**: the Ctrl+T dialog now offers a word goal next
  to the 15, 25 and 50 minute timers. Pick "Word goal" and type the
  number of words you want to write (1000 the first time); your last
  choice, and the figure, are offered again next time. The line on the
  right edge of the screen grows as you write and reaches the bottom
  when the goal is reached, then blinks and goes away. The words you
  add to any open document count; deleted words count against the goal.
  The count catches up a couple of seconds after you stop typing. As
  with the timer, the device does not go to sleep on its own until the
  goal is reached or you stop it (Ctrl+T, "Stop the word goal");
  Ctrl+P still puts it to sleep.

## [1.0.31] - 2026-11-21

### Added

- **Draftling for Linux**: the editor as a native program for Linux
  computers, built from the same code as the firmware. It runs in a
  Wayland or X11 window (which can be resized), with the computer's
  own keyboard (the
  layout is chosen in Draftling) and mouse, keeps the documents in
  `~/.local/share/draftling` (or a folder given with `--data-dir`),
  synchronises projects with Git over the computer's network, and
  connects to WiFi through NetworkManager. Ctrl+P and the inactivity
  timeout save and turn the window black until the next key or click;
  F1 -> "Quit Draftling" ends the program. Ctrl+B and F1 -> Settings
  -> Display -> Backlight set the screen's backlight where the computer
  lets a program do so (laptops, many single-board computer displays),
  and otherwise dim the window. The program has every
  language (all keyboard layouts, input methods and fonts of the
  language packs); single-pack programs can be built too. It is built
  with `make` in `linux/` (also as a Debian package); see
  `linux/README.md`.

### Changed

- **No Bluetooth menu without Bluetooth**: on the MicroJournal Rev 5,
  which takes a USB keyboard and has Bluetooth switched off, F1 ->
  Connectivity no longer offers a Bluetooth sub-menu that could not do
  anything.

## [1.0.30] - 2026-11-19

### Added

- **Writing timer**: Ctrl+T, in the editor or the file browser, starts
  a 15, 25 or 50 minute timer (the last choice is offered first next
  time; 25 minutes the first time). A thin line on the right edge of
  the screen grows from the top and reaches the bottom when the time is
  up, then blinks for 5 seconds and goes away. The text moves aside to
  make room for the line, so nothing is covered. The device does not go
  to sleep on its own while a timer runs. Ctrl+T while a timer runs
  shows the minutes left and lets you restart or stop it.

## [1.0.29] - 2026-11-17

### Added

- **Crimean Tatar keyboard layout**: the default firmware now includes
  Ave Team's Crimean Tatar Roman layout (CRH, see
  https://keyboard.aveteam.org/en/crh-more) and its variant B (CRH-B,
  with the i and dotless i keys swapped): every Crimean Tatar letter on
  its own key, the Ukrainian punctuation, and dead keys for the
  Romanian Crimean Tatar letters. Turn it on in F1 -> Settings ->
  Keyboard -> Active layouts.
- **En / em dashes and the curly apostrophe are displayed**: in the
  default firmware, text containing an en dash, an em dash or a right
  single quote (as typed by many desktop editors) now shows these
  characters; they used to be left blank.

### Changed

- **Layout switch shows the status bars briefly**: while the status
  bars are hidden for typing, switching the keyboard layout (Ctrl+L or
  Win+Space) shows them for half a second, so you can see the new
  layout in the title bar.

### Fixed

- **Crash when WiFi connects**: with the Indic language pack (seen on
  the Seeed reTerminal Sticky), the device could restart the moment
  WiFi connected, before showing "WiFi: connected". WiFi status
  updates are now handled by the user-interface task, which has room
  for them.

## [1.0.28] - 2026-11-16

### Added

- **Status bars hide while you type**: the title bar and the status
  bar of the editor now disappear at the first key press and come
  back when you stop typing for 30 seconds, or right away when there
  is a message to show (Saved, Git progress, input-method
  candidates). While they are hidden the text area grows into their
  space without moving the text: where the title bar was, the text
  above shows. When they return the text stays put too, and the view
  scrolls if the cursor would end up under them. Turn it off with
  F1 -> Settings -> Editor -> "Hide status bars while typing", and
  pick 15, 30, 60 or 120 seconds with "Show status bars after idle".

- **Bengali in the Indic language pack**: the Indic firmware now also
  writes Bengali (Bangla) and Assamese, shaped on the device like on a
  desktop: conjuncts, the reph, ra- and ya-phala and the vowel signs
  drawn before or around their consonant. Three keyboard layouts: the
  Bengali InScript layout (the Government of India standard), Probhat
  (letters on the keys of their Latin sound) and the National (Jatiya)
  layout of Bangladesh, whose vowel keys type the independent vowel
  where no consonant comes before. Turn them on in F1 -> Settings ->
  Keyboard -> Active layouts. The letters come from Noto Sans Bengali.
  See docs/typing/indic.md.

### Fixed

- **OnePage Reader: keyboard no longer drops on Indic text**: on the
  Indic firmware, opening or scrolling through Devanagari or Bengali
  text could disconnect the Bluetooth keyboard, because the text
  shaper used up the memory the radio needs. It now keeps its data in
  the larger external memory (all boards).

### Changed

- **Indic language pack no longer for 4 MB-flash boards**: with
  Bengali added, the Indic firmware no longer fits the Elecrow
  CrowPanel ESP32 HMI 5.0" and the Guition JC4827W543C, and the build
  refuses it there. Their other language packs are unchanged.

## [1.0.27] - 2026-11-14

### Added

- **Indic language pack**: a new firmware image with US-English,
  Devanagari and Tamil. Devanagari (Hindi, Marathi, Nepali, Sanskrit)
  has the Hindi and Marathi InScript layouts (the Government of India
  standard) and the Nepali Traditional and Romanized layouts, and is
  shaped on the device like on a desktop: conjuncts, half forms, the
  reph and the i sign before its consonant cluster. Tamil has the
  official layouts -- Tamil 99 (the Government of Tamil Nadu standard,
  with its automatic pulli), the Tamil Typewriter layout and InScript
  -- and the Taravinyas input engine, which picks letters by place and
  manner of articulation. The letters come from Noto Sans Devanagari
  and Noto Sans Tamil; lines are spaced about 30 % further apart in
  this firmware so the Indic letters can be drawn large enough to
  read. See docs/language-packs.md.

### Changed

- **Layout names in Active layouts**: F1 -> Settings -> Keyboard ->
  Active layouts now shows each layout's full name next to its short
  tag (e.g. "SE/FI  Swedish / Finnish", "TA-TW  Tamil Typewriter").

### Fixed

- **Seeed reTerminal Sticky with the SSD2677 screen**: the picture was
  shown upside down on Sticky units whose screen uses the SSD2677
  controller. It is now the right way up.

## [1.0.26] - 2026-11-12

### Added

- **Canadian French keyboard layout**: the default firmware now
  includes the traditional Canadian French layout (FR-CA, the Windows
  "Canadian French" layout), with e-acute on its own key and the
  circumflex, cedilla, diaeresis, grave and acute (AltGr) dead keys.
  Turn it on in F1 -> Settings -> Keyboard -> Active layouts.
- **OnePage Reader support**: the OnePage Reader (ESP32-C61, 800x480
  e-paper) is a new supported board. Without a keyboard, holding Power
  for 2 seconds puts it to sleep and holding the Up (PREV) side key
  for 2 seconds forgets the paired keyboards. With a keyboard
  connected, Power opens the F1 menu, the side keys are Up / Down and
  the four front keys are Esc / Left / Right / Enter.

### Changed

- **Choosing the Draftbox server**: F1 -> Sync -> "Connect a Draftbox
  repository..." now first offers a choice between `draftbox.art` and
  "connect to a different server..." instead of a site name field
  pre-filled with `draftbox.art`. Only a different server asks for the
  server name.
- **Font set on the Hardware information page**: F1 -> System &
  Storage -> Hardware information now says whether the board uses the
  high-definition (Hack) or low-definition (Greybeard) fonts.
- **WiFi first in Connectivity**: F1 -> Connectivity now lists
  "WiFi..." above "Bluetooth...".
- **Ctrl+G connects WiFi**: like F1 -> Sync -> Synchronize, Ctrl+G now
  connects to WiFi first when it is not connected and then starts the
  sync, instead of asking you to connect WiFi.

### Fixed

- **Keyboard reconnect on the NiceMCU-C5E-DEV_2.8IPS**: after a
  keyboard had connected once, every later connection attempt failed
  ("Connection failed: no link, reason 0x100") until the board was
  restarted. It now reconnects normally.

## [1.0.25] - 2026-11-10

### Added

- **Character name suggestions in screenplays**: in a Fountain
  document, typing the first letters of a character cue drops down the
  character names already used in the script that start with them,
  most recent first. Up/Down pick a name, Enter or Tab inserts it and
  Esc closes the list. On by default; switch it off with F1 ->
  Settings -> Editor -> "Suggest character names".

### Changed

- **Reorganized F1 menu**: the menu is shorter and grouped into
  sub-menus: Settings, Keyboard layout (shown only when more than one
  layout is active), Sync (Synchronize, Connect a Draftbox repository,
  Sync via browser), Connectivity (Bluetooth: status and scan for a
  keyboard; WiFi: status, connect / disconnect and choose a network),
  System & Storage (Hardware information, SD card via USB, Format SD
  card), Sleep now and Help. Enter opens a sub-menu, Esc goes back one
  level and F1 closes the menu. The bold letter keys now pick items on
  the current level (for example F1, Y, S starts a sync).
- **Sync -> Synchronize connects WiFi first**: when WiFi is not
  connected, the device connects to the configured network (as Ctrl+W
  does) and starts the sync as soon as the connection is up.
- **Reorganized Settings**: the settings are grouped into Editor (font
  size, append-only editing), Display (backlight, color theme,
  orientation, rotate 180, invert display, 2x scale and the screen
  margins), Keyboard (active layouts) and System (standby timeout,
  factory reset). After a change that needs a restart, the restart is
  offered when you leave the Display settings. "Display upside down" is
  now called "Rotate 180".
- **Maximum file size moved to Hardware information**: the largest
  document the device can open is shown there instead of in Settings.

### Fixed

- **Seeed reTerminal Sticky drained the battery while switched off**:
  switching off on battery did not actually cut the power, so the
  device stayed in deep sleep and kept drawing current. It now powers
  off completely, as intended.

## [1.0.24] - 2026-11-08

### Added

- **2x scale for the visually impaired** (F1 -> Settings -> "2x scale
  (large view)"): draws every screen pixel as a 2x2 block, so text,
  menus and dialogs are twice as large (with a quarter of the content
  on screen). Applied on the next restart, which is offered when you
  leave the Settings screen.

### Fixed

- **Git sync in repositories with many branches or tags**: the device
  only looked at the first 32 branches and tags the server listed, so
  in a larger repository it could fail to find its own branch and
  then refuse to push or skip the server's changes.
- **Git sync no longer copies non-document files onto the SD card**:
  files in the repository other than `.md`, `.fountain` and `.txt`
  documents (images, a `git.cfg` someone committed, ...) were written
  into the project folder, where a committed `git.cfg` replaced the
  device's own Git settings.
- **Git sync reports files it cannot write**: when a file from the
  server could not be written to the SD card (for example a full
  card), the sync still said it was complete, and the next sync then
  committed the old file over the server's version. It now stops with
  "Cannot write files to the SD card" and tries again next time.
  Documents the card cannot hold at all (a name with `:` or `?`, a
  symbolic link) are left in the repository untouched; the sync
  message says how many were not copied to the card.
- **Projects with many files**: only the first 128 entries of a
  project folder were looked at (in no particular order), so Git sync
  committed the rest as deleted, project deletion could miss unpushed
  files, and the file browser showed at most 64 files or projects. All
  of them now see every file.
- **Move / copy to project with many projects**: the Alt+M / Alt+C
  project picker (and the one for files outside projects) listed only
  the first 32 projects.
- **Git sync keeps the repository's other files**: a sync commit
  replaced the whole synced folder of the repository with the
  documents on the card, deleting sub-folders, images, `.gitignore`
  and any other file there (with no `path=` set: in the whole
  repository). Only documents are changed now; everything else stays.
- **First Git sync no longer deletes documents already on the card**:
  when a project with documents was synced for the first time with a
  repository that already had commits, the server's files were written
  over the card: documents the server did not have were deleted and
  documents with the same name overwritten, and neither had been
  saved in Git. Now both are kept: a document only on the card is
  added to the repository, and one on both sides is merged (with
  conflict markers where they differ).
- **A document saved at the moment the power went off is recovered**:
  saving replaces the old file in two steps, and a power loss between
  them left the new contents only in a hidden temporary file, so the
  document seemed gone. It is now put back the next time the card is
  mounted.
- **Sync via browser no longer passes off a damaged download as
  complete**: when a file could not be read from the SD card part-way
  through, the computer received a cut-off copy as if it were the whole
  file. The transfer is now aborted with "SD card read error".
- **Pasting over a selection in a nearly full document**: when the
  pasted text did not fit, the selected text was deleted anyway. The
  paste is now refused and the selection kept.
- **WiFi network list stuck on "Scanning..."**: on e-paper boards the
  scan result could be dropped while the screen was refreshing,
  leaving the list waiting forever (likewise the Draftbox prompt
  waiting for WiFi). The result is now always shown.
- **No more restarts on a screen bus error**: on boards with an
  ST77922, NV3041A or AXS15231B screen, a transient error while
  updating the screen or changing the brightness restarted the device,
  losing unsaved text. It is now logged and the next update repaints.

## [1.0.23] - 2026-11-07

### Added

- **M5Stack Tab5: C6 firmware version on the hardware information
  page**: F1 -> Hardware information now has a "Radio co-processor"
  section with the esp-hosted firmware version of the ESP32-C6 that
  provides Wi-Fi and Bluetooth.

- **16 more European keyboard layouts**: the default firmware now
  includes Swiss German, Swiss French, Italian, Portuguese, Spanish,
  UK, Swedish / Finnish, Norwegian, Danish, Polish (programmers),
  Czech, Slovak, Hungarian, Romanian, Croatian / Slovenian and Turkish
  Q, and the screen fonts now show the Central and Eastern European
  and Turkish letters (Latin Extended-A). Turn them on in F1 -> Settings -> Active layouts, then
  switch with Ctrl+L. Accents are typed as on a computer: press the
  accent key, then the letter.
- **Caps Lock on accented-letter keys**: on the Swiss and Italian
  layouts Caps Lock now types the capital of the accented letters too.
- **Accent keys on the German and French layouts**: the accent keys
  (^ and the acute / grave key on German, ^ and the diaeresis on
  French) now combine with the next letter, so French can type
  e-circumflex and the like. Press Space after the accent to type the
  accent alone.
- **Waveshare ESP32-S3-ePaper-3.97: wake with the rocker**: pressing
  the center of the rocker wheel now wakes the device from sleep, the
  same button whose 2-second hold puts it to sleep. The BOOT button
  still wakes it too.

### Changed

- **M5Stack Tab5: sleep switches it off**: on battery, going to sleep
  (Ctrl+P, F1 -> Sleep now or the inactivity timeout) now turns the
  Tab5 off completely, after saving open documents; press the side
  power button to turn it on. On USB power it sleeps as before and
  RESET wakes it. The battery keeps charging while it is off, and the
  USB-A port, speaker, camera and external 5 V are switched off first.
- **M5Stack Tab5: no backlight flicker**: the backlight dimming now
  runs at 25 kHz instead of 5 kHz, so the screen no longer flickers
  below full brightness.
- **M5Stack Tab5: speaker off**: Draftling plays no sound, so the
  Tab5's speaker amplifier is now switched off at power-on to save
  battery.
- **M5Stack Tab5: ESP-Hosted 3.1**: Draftling for the Tab5 now needs
  esp-hosted 3.1 on the Tab5's built-in ESP32-C6 (the chip that
  provides Wi-Fi and Bluetooth). Install it once with the new Tab5 C6
  upgrade tool in `misc/p4_upgrade_cp`: it runs on the Tab5 itself,
  upgrades the C6 from any earlier esp-hosted firmware (including the
  one the Tab5 ships with), and shows its progress on the screen. No
  wires or adapters are needed. A Tab5 whose C6 still has older
  firmware shows a message saying so instead of starting.
- **Only US-English layout active by default**: on a fresh install of
  the default firmware, Ctrl+L no longer cycles through Ukrainian.
  Turn other layouts on in F1 -> Settings -> Active layouts. Devices
  that already have a saved layout selection keep it.
- **Sunton ESP32-8048S043: all layouts of the language pack**: this
  board used to build with only the US and German layouts; it now has
  the same layouts as every other board. Devices that had German
  active show Ukrainian in its place after the update: pick German
  again once in F1 -> Settings -> Active layouts.
- **ESP-IDF 6.1 is the minimum version for building**: building the
  firmware yourself now needs ESP-IDF v6.1 or later; older versions
  stop with an error. After updating, delete your existing build
  directories once (`rm -rf firmware/build/<board>`), since an old one
  would otherwise stop the build with a "Bluetooth is off" error.
  Prebuilt images from the web flasher are not affected.

### Fixed

- **M5Stack Tab5: touch was upside down**: a tap at the lower right
  moved the cursor to the upper left. Taps now land under the finger.
- **M5Stack Tab5: crash on sleep with a USB keyboard**: with a USB
  keyboard plugged in, Ctrl+P (or any sleep) crashed and restarted the
  Tab5 instead of switching it off. It now goes to sleep normally.

- **The `<` `>` key on German and French keyboards**: the key left of
  Z typed nothing on the German layout and is now `<` `>` (AltGr: `|`)
  on both. On the French layout the key left of Enter now types `*`
  and the micro sign, as printed on it.

## [1.0.22] - 2026-11-03

### Added

- **Keyboard battery level on the hardware information page**: when a
  Bluetooth keyboard reports its battery level, F1 -> Hardware
  information now shows it under "Keyboard". Keyboards that do not
  report a level show no battery row.

### Changed

- **Git sync no longer needs memory for whole files**: the data
  downloaded from the server, the history being unpacked and the files
  being merged are now kept in temporary files on the SD card instead
  of in memory. Syncing a long history or large documents no longer
  fails for lack of memory.

- **Larger documents**: the editor no longer keeps a second copy of
  the text, so the largest document size (shown in F1 -> Settings) is
  about one and a half times what it was -- on a board with 8 MB of
  PSRAM, around 4.3 MB instead of 2.9 MB.

- **Git sync merges long documents line by line**: when a document of
  more than about 1400 lines was changed both on the device and on the
  server, the whole file used to become one conflict. Now only the
  lines that were really changed on both sides are marked, however long
  the document is.

- **Copying a very large selection**: when there is not enough memory
  for it, the copied text is kept on the SD card instead, so Ctrl+C /
  Ctrl+X no longer silently fail. If even that is not possible, the
  status bar says so.

### Fixed

- **Seeed reTerminal Sticky screen darkening while typing**: after
  every full screen refresh (Ctrl+R, and one every 30 updates), typing
  made the whole screen grow darker and dirtier within a few
  keystrokes. The Sticky now only uses the fast screen update, which
  keeps the screen clean; the only full refresh is the one when the
  device starts. Ctrl+R no longer flashes the screen.

- **Device restart when paging up in a long document**: pressing PgUp
  near the end of a very long document could freeze the editor long
  enough for the device to restart. Paging up is now fast anywhere in a
  document, and Ctrl+Home / Ctrl+End jump instantly.

- **Git push on a weak WiFi signal**: when the connection to the
  server broke during a push, the status bar said the server "rejected
  the push". The push is now tried up to three times, WiFi power saving
  is off while a sync runs (it makes a weak link lose more data), and
  if all attempts fail the status bar says the connection was lost.

- **Documents larger than about two thirds of the size limit could not
  be opened again**: a document that grew big while typing was saved,
  but opening it later failed with "File too large". Any document that
  fits the limit now opens.

- **Seeed reTerminal Sticky would not start after the battery ran
  empty**: switching off only put the device to sleep, which slowly
  drained the battery; once it was empty, the Power button did nothing
  until the RESET pinhole was pressed. On battery, switching off (the
  Power button, Ctrl+P, or the inactivity timeout) now powers the
  Sticky off completely. To switch it on, hold the Power button until
  the screen changes. On USB power it still sleeps as before.

- **Seeed reTerminal Sticky with the SSD2677 screen**: newer Sticky
  units, whose screen uses an SSD2677 controller, could fail to start.
  Draftling now reads the controller's ID, and if it still picks the
  wrong one, it notices within seconds and switches to the other.

- **Bluetooth keyboard that connects but does not type**: rarely, a
  keyboard showed as connected right after pairing, but no key press
  reached the editor until the keyboard was switched off and on. The
  device now notices this within 10 seconds and reconnects to the
  keyboard by itself.

## [1.0.21] - 2026-11-01

### Added

- **Guition JC4827W543C support**: the 4.3" 480x272 touch display
  board from Guition is now supported, with touch, the MicroSD slot
  and an adjustable backlight. The BOOT button wakes it from sleep.

### Changed

- **Larger "Forget KB" and "Off" buttons**: the two touch buttons on
  the keyboard-connection screen are now much bigger, with a wider gap
  between them, so they are easy to hit with a finger.

### Fixed

- **Faster typing in large documents**: typing near the end of a long
  file (hundreds of kilobytes) no longer slows down. The editor used to
  re-read the whole document on every key press; it now only looks at
  the part that changed and the lines on the screen.

## [1.0.20] - 2026-10-30

### Added

- **VIEWE UEDX80480043E-WB-A / -WB-B support**: the 4.3" 800x480
  touch display board from VIEWE is now supported, with touch, the
  MicroSD slot and an adjustable backlight.

### Changed

- **New color themes on color LCD boards**: the "Dark green on black"
  theme is replaced by "Amber on dark-red", "Orange on black" is
  renamed "Amber on black" (same colors), and the background of
  "Black on beige" is a warmer, darker beige that is easier on the
  eyes. If you used "Dark green on black", the editor now starts in
  "Amber on dark-red"; pick another theme in F1 -> Settings -> Color
  theme if you prefer.

### Fixed

- **Caps Lock works**: the Caps Lock key now turns capital letters on
  and off like on a computer. It affects letters only (Shift gives
  lowercase while it is on); digits and symbols are unchanged. On the
  Hebrew layout it types Latin capitals, as on Windows. "CAPS" shows in
  the editor's title bar while it is on, and the keyboard's Caps Lock
  light follows it on keyboards that have one.
- **Hebrew lines no longer jump off the screen when you type a space**:
  a right-to-left line ending in a space was drawn one space too far
  to the right, so its last letter slid past the right edge, and the
  same happened to every wrapped row of a long Hebrew paragraph.
- **Bluetooth keyboard connection: earlier pairing, clearer errors**:
  a new keyboard is now paired as soon as the Bluetooth link is up,
  before the device looks at what the keyboard offers, the way phones
  and computers do it. When a connection fails, the message now says
  at which step (for example "no link, reason 0x3e" or "pairing error
  0x..."), which helps when reporting the problem. If a keyboard does
  not answer the connection request at all, the next attempt uses the
  connection settings phones use. "no link, reason 0x3e" usually means
  the keyboard is not in pairing mode, or is still paired with another
  device.
- **Lower standby current on the Freenove FNK0104 boards**: before
  going to sleep, the device now also puts the LCD controller and the
  touch controller to sleep and releases the MicroSD card, instead of
  only switching the backlight off. The LCD controller change also
  applies to the Viewe UEED035HV display. While the device is awake,
  these boards also lower the CPU clock from 160 to 80 MHz whenever
  there is nothing to do, which reduces the running current.
- **M5Stack PaperMono status LED stays off**: the RGB status LED is
  now kept dark both while the device runs and while it sleeps,
  including an LED left lit by the stock firmware. Before sleeping,
  the device also switches off the microphone supply and the 5 V
  Grove port, so less battery is used in standby.

## [1.0.19] - 2026-10-27

### Added

- **Language packs for Vietnamese, Korean, Japanese and Chinese**:
  besides the default set of layouts, the firmware can now be built
  with one of four language packs, each a separate image with
  US-English plus one language. Vietnamese is typed with Telex
  (aa, dd, s/f/r/x/j for the tones), Korean with the 2-set (Dubeolsik)
  layout, Japanese as romaji that turns into kana and is converted to
  kanji with Space, and Simplified Chinese as pinyin with candidates
  in the status bar. Korean, Japanese and Chinese text is drawn with
  pixel fonts in that language's style at every font size. See
  docs/language-packs.md.

- **Elecrow CrowPanel ESP32 HMI 5.0" support**:
  the 5" 800x480 color touch-screen board, with MicroSD, Bluetooth
  keyboard and adjustable backlight. The RESET button wakes the device
  from sleep. See HARDWARE.md.

### Fixed

- **Wrong colors on the MicroJournal Rev 5.0**: the ILI9341 screen
  showed every color inverted (for example a white background and a
  blue highlight in the "Orange on black" theme). Colors now match
  the selected theme.

## [1.0.18] - 2026-10-23

### Added

- **Projects**: the SD card now holds one folder per project, and each
  project has its own files and its own Git sync settings (`git.cfg`
  in the project folder), so different projects can sync with
  different repositories. The file browser first lists the projects;
  Enter opens one and Esc goes back. Each project remembers the file
  you last selected in it, and the current project's name is shown in
  the status bar. In the list of projects, N creates a project
  (MyDrafts is proposed as its name, or MyDrafts2, MyDrafts3, ... if
  it exists), F2
  (or Alt+R) renames one, Del (or Alt+D) deletes one -- only
  when all its files are on the Git server, after a confirmation --
  and Alt+I shows the project information: name, number of files,
  total size and sync status. Alt+I on a file shows the project
  information too. Inside a project, Alt+M moves the selected file to
  another project and Alt+C copies it, to another project or to the
  same one under a new name; a new project can be created on the way.
  Ctrl+G, F1 -> Git Sync, "Connect a Draftbox repository" and "Sync
  via browser" work on the current project. In split-screen mode the
  two panes can show files from different projects.
- **Your existing files move into a project**: if the SD card root
  holds documents (from an earlier firmware version, or copied there
  over USB), at boot the device lists these files that do not belong
  to any project and offers to move them to one of your projects or
  to a new one (MyDrafts is proposed as its name). They move together with `git.cfg` and the
  Git history, so syncing continues with the same repository. If you
  are not ready to move them, Esc powers the device off; it asks again
  the next time it starts. A card with
  no project (new, or just formatted) asks for the first project's
  name.
- **Missing SD card**: when no SD card is found, the device says so on
  the start screen and asks you to insert a card; Enter then restarts
  the device. The dialog cannot be closed otherwise.

### Changed

- **One MicroJournal Rev 5 firmware for 5.0 and 5.1**: the
  `microjournal_rev5_0` and `microjournal_rev5_1` build presets are
  replaced by a single `microjournal_rev5` preset. At boot the firmware
  reads the display controller's ID and picks the ILI9341 (Rev 5.0) or
  ST7789 (Rev 5.1) settings by itself, so there is no need to know which
  panel the device has. F1 -> Hardware information shows the detected
  controller. Not yet tested on physical hardware.

## [1.0.17] - 2026-10-18

### Added

- **NiceMCU-C5E-DEV_2.8IPS support**: a new build preset,
  `nicemcu_c5_28ips`, for this ESP32-C5 board with a 2.8" color touch
  screen, a MicroSD slot and 8 MB PSRAM. It is the first ESP32-C5 board
  Draftling supports, tested on real hardware. Use
  the board's UART (CH340) USB-C port for flashing; its native USB port
  shares a pin with the MicroSD card and does not work while Draftling
  runs. The device wakes from sleep with the RESET button. See
  HARDWARE.md.
- **Sync via browser**: the new F1 menu item "Sync via browser..."
  (letter B) asks whether to start a Kermit file server on the serial
  console. After Start, a dialog asks you to open
  https://bridge.draftling.art/ on a computer connected to the
  device's USB port and follow the instructions there to synchronize
  the SD card with a Git repository, without WiFi; any other Kermit
  client can list, download, upload, rename and delete the files as
  well. Starting it saves and closes the open documents and switches
  the console's log output off. Until a computer is connected over
  USB, the dialog asks you to plug the cable in, and it tells you when
  the USB connection is lost; the device does not go to sleep while a
  computer is connected, and the normal standby timeout applies while
  none is. Select Finished in the dialog (Enter or Esc) when you are
  done: the server stops and everything is restored. It is available only on boards whose USB port is
  wired to the ESP32-S3's native USB (the boards that offer "SD card
  via USB"),
  not on boards with a USB-to-UART bridge such as the Seeed reTerminal
  E1001 / Sticky and the Elecrow CrowPanel 5.79". See
  docs/sync-via-browser.md.
- **MicroJournal Rev 5.0 firmware target**: adds a dedicated build preset
  for the Micro Journal revision 5.0 ESP32-S3 writerdeck with its ILI9341 display (landscape,
  turned 180 degrees to match the enclosure), shared-SPI MicroSD reader
  and wired USB keyboard host; Bluetooth is disabled in this build. GPIO0 is reserved for hardware power control; after
  deep sleep, wake by hardware reset or power cycling. Not yet tested
  on physical hardware.
- **MicroJournal Rev 5.1 firmware target**: Micro Journal revision 5.1
  has the same wiring as 5.0 in a new enclosure, with an ST7789 display
  instead of the ILI9341. Everything else works as on Rev 5.0. Not yet
  tested on physical hardware.
- **Hardware information page**: the new F1 menu item "Hardware
  information" (letter I) shows the board model and chip, the RAM,
  PSRAM and flash sizes (with free RAM and PSRAM), the screen and touch
  controllers, the screen resolution, the SD card type, size and free
  space, the connected keyboard (with the Bluetooth keyboard's MAC
  address), the state of the USB device functions ("SD card via USB"
  and "Sync via browser", or "not available" on boards without them)
  and the device's WiFi and Bluetooth MAC addresses. Esc or Enter
  closes it.
- **File information page (Alt+I)**: in the editor, Alt+I shows the
  word, paragraph, line and character counts and the size in bytes of
  the document you are editing (unsaved changes included), and its Git
  sync status: whether it is the same as on the server, not there yet,
  or changed since the last sync, with the number of lines added and
  deleted. In the file browser, Alt+I shows the same page for the
  selected file. Esc or Enter closes it.

### Changed

- **Git sync messages name the server**: sync progress and error
  messages show the server's host name instead of the word "remote",
  e.g. "Contacting github.com..." or "Pushing to github.com...".
- **File browser scrolls only the selected name**: a file name too long
  for the screen now scrolls only while it is selected; the other rows
  show the beginning of the name, cut off at the screen edge, instead
  of all scrolling at once.

### Fixed

- **Waveshare ESP32-S3-RLCD-4.2: less battery drain in sleep**: the
  screen controller is now switched off before the device sleeps (the
  screen goes blank), and the on-board temperature sensor, audio chips,
  speaker amplifier and clock output that Draftling does not use are
  put into their power-saving state. Previously they all kept running
  while the device slept. The processor also runs at 80 MHz instead of
  160 MHz, which lowers the current drawn while you type.

## [1.0.16] - 2026-10-10

### Fixed

- **Seeed reTerminal Sticky and Xteink X4 Pro: the Power button no
  longer drops unsaved text**: a short press on Power with unsaved
  changes in the editor now asks first (save, discard or cancel), the
  same as Ctrl+P, instead of going to sleep at once. An untitled
  document used to lose its text this way. While another dialog is
  open, Power tells you to close it first; while an operation such as
  formatting the card is running, Power is ignored.
- **Unsaved-changes dialog works by touch**: on touchscreen boards, tap
  Save, Discard or Cancel in the dialog shown by Esc, Ctrl+P or the
  Power button. Before, it could only be answered from a keyboard.
- **No line-break arrow while typing a space at the end of a line**:
  in Markdown, the return arrow for a hard line break (two trailing
  spaces or a trailing backslash) now appears only after the cursor
  leaves the line, for example when you press Enter, and only when the
  next line continues the same paragraph, list item or quote. Before,
  typing a space at the end of a line that already ended in an
  invisible space showed the arrow right away, and the arrow also
  appeared before an empty line or at the end of the document, where
  Markdown does not break the line.
- **Seeed reTerminal Sticky: much less ghosting**: the screen now
  updates the same way as on the Waveshare ESP32-S3-ePaper-3.97, so
  faint traces of earlier text no longer build up while you type, and
  the periodic full refresh leaves a clean, solid black image.

## [1.0.15] - 2026-10-08

### Fixed

- **Keyboards that ask for a pairing code can be paired**: when a
  keyboard requires a security code, the 6-digit code is now shown on
  whatever screen is open (usually the "connect a keyboard" screen),
  with a hint to type it on the keyboard and press Enter. Before, the
  code only appeared inside the editor, or not at all while the screen
  was refreshing, so pairing such keyboards failed.
- **No more crash when a keyboard drops out while connecting**: if the
  Bluetooth link was lost at the moment a keyboard was (re)connecting,
  the device could crash and restart. It now just keeps trying to
  reconnect.

## [1.0.14] - 2026-10-08

### Added

- **Format the SD card from the menu**: F1 -> "Format SD card..."
  erases the whole card. You can choose to keep the WiFi settings --
  they are written to a new `wifi.cfg` on the formatted card -- or to
  erase them, in which case the device forgets the WiFi network too.
  You confirm twice before anything is erased, and the device restarts
  afterwards.

### Fixed

- **Seeed reTerminal Sticky: the Power button wakes the device again**:
  going to sleep took about 30 seconds after the screen went blank, and
  pressing Power during that time left the device asleep with no way to
  wake it short of re-flashing. It now goes to sleep right away. On all
  boards, a button still held when the device goes to sleep no longer
  disables waking up: the device waits for it to be released, and if
  it stays pressed, wakes up on its own after a minute.
- **Seeed reTerminal Sticky: erased letters no longer stay on the
  screen**: after Backspace, especially pressed several times quickly,
  the erased letter (or half of it) sometimes remained visible. The
  screen now clears it.
- **Seeed reTerminal Sticky: correct battery charging indicator**: on
  battery the "+" charging sign appeared and disappeared on every
  battery update, and with the USB cable connected it was often
  missing. It is now shown exactly while the battery is charging (it
  goes away once the battery is full).
- **Seeed reTerminal Sticky: more accurate battery percentage**: the
  percentage now comes from the battery's fuel gauge, which counts the
  charge going in and out, instead of being estimated from the
  battery voltage. It no longer drops from 100 % to the mid-90s within
  minutes of unplugging USB.

## [1.0.13] - 2026-10-07

### Fixed

- **Seeed reTerminal Sticky: the screen now works**: the display
  stayed blank (or only showed the first screen after flashing) and
  never updated, although the device was running and accepting
  keyboard input. It now shows the editor, updates as you type, and
  keeps working after waking from sleep. Sticky units fitted with the
  alternative SSD2677 display controller are detected and supported
  too, but that variant has not been tested on a real device yet.
- **Seeed reTerminal Sticky: the touchscreen now works**: taps were
  ignored completely. The touch controller is now started the way it
  expects, so tapping works.
- **Double-tap to select a word is easier to hit**: on all touch
  boards, the time your finger rests on the screen no longer counts
  against the double-tap window. On the high-density screens (Seeed
  reTerminal Sticky, Xteink X4 Pro, M5Stack PaperS3 and others) the
  second tap may also land a little further from the first. On the
  Sticky, double-taps were almost never recognised before.
- **Seeed reTerminal Sticky: no leftover traces of earlier text**:
  screen updates, such as the keyboard-search messages, no longer
  leave faint remnants of the previous content behind.

## [1.0.12] - 2026-10-06

### Fixed

- **Faster, more reliable Bluetooth keyboard pairing and reconnection**:
  the device now watches for all of your paired keyboards at once and
  connects as soon as one of them wakes up, instead of trying them one
  by one with a 30-second wait for each keyboard that is switched off.
  Pairing a new keyboard no longer fails with "Pairing stuck,
  retrying..." while you are still typing the passkey, and a pairing
  that finishes late is kept instead of being thrown away and started
  over.
- **More time to retry after a failed keyboard pairing**: after any
  pairing attempt the device now stays awake for 6 minutes from the
  last pairing step before going to sleep for lack of a keyboard,
  instead of possibly sleeping right after a failed attempt.
- **Seeed reTerminal E1001: keyboard connection messages no longer
  overlap**: a new status message could be drawn on top of the
  previous one without erasing it. Connection progress messages are
  also no longer skipped while the screen is busy redrawing.

## [1.0.11] - 2026-10-06

### Fixed

- **Git sync status no longer gets stuck on "Committing local
  changes..."**: when nothing had changed on either side, a sync on a
  slow e-paper screen (e.g. the Seeed reTerminal E1001) could finish
  before the screen had redrawn, and the final "Sync complete" message
  was lost. The status bar now always shows the result of the sync.

## [1.0.10] - 2026-10-04

### Added

- **Connect a Draftbox repository from the F1 menu**: F1 -> "Connect a
  Draftbox repository..." (or `C` in the menu) asks for the Draftbox
  site (`draftbox.art` by default) and the 8-digit one-time password
  shown when you create an access token there. The device fetches the
  repository address, token, user name and branch over HTTPS and
  writes them into `git.cfg`, so Git sync works without editing the
  file by hand. Your
  `author_name` / `author_email` lines are kept. If anything goes wrong
  (wrong or expired password, no network), `git.cfg` is left unchanged
  and a pop-up says why; success is confirmed in a pop-up too. If WiFi is not connected yet, it
  connects to your saved network first.

- **Waveshare ESP32-S3-LCD-3.16 support**: 3.16-inch 320x820 color LCD
  used in landscape (820x320), with MicroSD, battery indicator and
  adjustable backlight. The BOOT button wakes the device and forgets
  paired BLE keyboards on a 2-second hold. The unused motion sensor
  and the clock chip's clock output are switched off to save power.
- **Freenove FNK0104N support**: 3.5-inch 480x320 color LCD with
  touch, MicroSD, battery indicator and adjustable backlight. The on-board RGB
  LED is kept off. An earlier attempt at this board left the screen
  black; that is fixed.

### Fixed

- **Markdown line breaks are shown**: a line ending with a backslash
  (`\`) or with two or more spaces -- the Markdown ways to force a line
  break inside a paragraph -- now shows a small return arrow at its
  end. The backslash itself is replaced by the arrow, and the
  otherwise invisible trailing spaces become visible, so you can tell
  which lines will stay separate in other Markdown viewers and which
  will be joined into one paragraph.

## [1.0.9] - 2026-10-01

### Added

- **Viewe UEDX24320028E-WB-A board with the UEED035HV-RX40-L001
  display**: 3.5-inch 480x320 sunlight-readable transflective color LCD
  with touch and MicroSD. Because the screen is readable in daylight
  without the backlight, the backlight setting (`Ctrl+B` or F1 ->
  Settings) goes down to 0 %, switching the backlight off.

### Fixed

- **Screen now scrolls inside paragraphs taller than the screen**: when
  typing (or moving the cursor) through one long paragraph without line
  breaks, the view used to stop scrolling once the paragraph reached the
  top, and the cursor disappeared below the bottom edge. The view now
  scrolls within the paragraph, by keyboard and by touch drag.

## [1.0.8] - 2026-09-26

### Added

- **Seeed reTerminal Sticky support**: 3.97-inch
  800x480 e-paper (SSD1677) with GT911 touch, BQ27220 battery gauge
  and on-board MicroSD. The Up/Down buttons turn pages; the Power/AI
  button wakes the device, puts it to sleep on a short press and
  forgets paired BLE keyboards on a 2-second hold.
- **M5Stack PaperMono / PaperMono-Lite support**:
  3.97-inch 800x480 e-paper with touch, front-light, battery indicator
  and MicroSD. Button A scrolls up and wakes the device (hold 2 s to
  forget paired BLE keyboards), Button B scrolls down (hold 2 s to
  sleep).
- **Delete files from the file browser**: `Del` or `Alt+D` deletes the
  selected file after a confirmation. To prevent accidental loss this
  only works for a file whose current content is already committed
  and pushed to the Git server, so it can always be recovered from the
  repository history; otherwise the status bar says to sync first.
- **F2 renames files** in the file browser, the same as `Alt+R`.
- **Built-in help**: `F10` (or the new "Help" item in the `F1` menu)
  opens a page listing the shortcuts of the current screen -- the
  editor or the file browser. In the editor it also lists the
  formatting syntax of the open document: Markdown or Fountain. Scroll
  with Up/Down, PgUp/PgDn (or `Ctrl+Up` / `Ctrl+Down`), Home/End;
  `Esc` or `Enter` closes it.
- **Letter shortcuts in the `F1` menu**: each item's key letter is
  drawn bold and picks it directly -- `S` Settings, `B` BLE scan,
  `W` WiFi connect, `N` new WiFi connection, `D` WiFi disconnect,
  `G` Git sync, `K` jumps to the keyboard layout row, `U` SD card via
  USB, `H` Help.

### Changed

- **`Ctrl+Q` is now the Escape substitute** for keyboards without an
  Esc key, instead of `Ctrl+X`.

### Fixed

- **`Ctrl+X` did not cut**: it acted as Escape everywhere, so the
  editor's cut command could never run. It now cuts the selection.
- **Battery level missing while waiting for a keyboard**: the battery
  indicator on the start-up "searching for keyboard" screen stayed
  empty until the keyboard connected. It now shows the level right
  away (and no longer goes blank after changing the color theme).
- **Long file names broke the editor's title bar**: a name too long
  for the screen wrapped onto a second line. It is now shortened with
  an ellipsis so the line and column counters stay visible. The
  ellipsis character is also displayed properly in documents now.

## [1.0.7] - 2026-09-24

### Added

- **Plain text files**: files ending in `.txt` now show up in the file
  browser and open with no formatting at all -- no hidden markers,
  headings or bullets, just the text as typed. Git sync includes
  `*.txt` files alongside `*.md` and `*.fountain`.
- **Choose the format of a new file**: `Ctrl+N` (in the editor or the
  file browser) and `N` in the file browser now ask whether the new
  file is Markdown, a Fountain screenplay or plain text. Pick with
  Up/Down and Enter, or press M, F or T.
- **Rename files**: `Alt+R` in the file browser renames the selected
  file. Its saved cursor position moves with it, and a file that is
  open in the other split pane keeps editing under the new name.
  Changing the extension (e.g. `.md` to `.txt`) changes how the file
  is displayed.

- **Fountain screenplays**: files ending in `.fountain` open in a
  screenplay mode that formats the script as you type, following the
  [Fountain](https://fountain.io/syntax/) rules: bold scene headings,
  indented character names, dialogue and parentheticals, right-aligned
  transitions, centered text, emphasis including `_underline_`, notes,
  boneyard, sections, synopses, page breaks and the title page. Pick
  "Fountain screenplay" when creating a new file to start one, and
  `Ctrl+S` offers a `draft_NNN.fountain` name for it (draft numbers
  continue across `.md`, `.fountain` and `.txt` drafts). Enter after a scene heading or
  transition adds the blank line that follows it, and Tab completes
  character names and scene headings already used in the script. In
  split mode each pane keeps its own format. Git sync now includes
  `*.fountain` files alongside `*.md`.
- **WYSIWYG Markdown rendering**: the editor now displays Markdown
  formatting instead of plain text. **Bold**, *italic*, ***bold
  italic***, ~~strikethrough~~ and `inline code` (boxed) are drawn
  styled; headings are bold; list items get drawn bullets (a different
  shape per nesting level); `---` becomes a horizontal rule. The
  markup characters (`**`, `*`, `_`, `~~`, backticks, `#`, `>`,
  ```` ``` ````) are hidden, except on the line holding the cursor,
  which keeps them visible so they can be edited (its styling is still
  shown). Numbered lists show their numbers again. Inline parsing is
  stricter and closer to CommonMark: `_` / `__` / `***` delimiters,
  nested styles and backslash escapes are supported, while
  `2 * 3 * 4` and `snake_case_names` stay plain text. Leading
  indentation of paragraphs and list items is shown as typed, and tabs
  display as four spaces.
- **WiFi network picker (F1 menu)**: "WiFi: New connection..." scans
  for visible networks and lets you pick one from a list; a secured
  network asks for its password first (the typed text is shown, not
  masked). A successful connection is saved to `/sdcard/wifi.cfg`, so
  `Ctrl+W` and the next boot reconnect to it. "WiFi: Connect to
  <SSID>" keeps the quick reconnect to the saved network. The status
  bar now reports the attempt's outcome: connected, "wrong password",
  or failed.
- **Seeed Studio reTerminal E1001 support**: 7.5-inch 800x480 e-paper
  (UC8179) with fast partial updates (~450 ms) and periodic full
  refreshes, on-board MicroSD. Holding KEY0 for 2 seconds forgets all
  paired BLE keyboards. USB mass storage is not available on this
  board (its USB port goes through a UART bridge chip).

### Fixed

- **Dropped characters on e-paper boards when typing fast**: when
  several keystrokes were processed between two panel refreshes, only
  the last one's area was refreshed, leaving blank gaps in freshly
  typed text. Affected every e-paper board.
- **WiFi: `Ctrl+W` stopped working after a failed connection attempt**
  until a reboot. Reconnecting now works right away. Rejected
  credentials fail immediately instead of being retried; other errors,
  such as a weak signal, are still retried.
- **File browser, F1 menu and Settings lists overlapped the title bar**
  on high-density boards (e.g. the reTerminal E1001).
- **Cursor drawn in the middle of a letter on blockquote lines** (and
  offset on lines inside code blocks); taps on those lines were
  slightly off too.

## [1.0.6] - 2026-09-19

### Added

- **IPv4/IPv6 dual stack**: the device now brings up IPv6 alongside
  IPv4 on the WiFi station interface. When the network advertises a
  global IPv6 prefix (SLAAC router advertisements), the WiFi status
  icon in the editor and file browser status bars switches to a
  "6"-badged variant, and Git sync tries the server's `AAAA` DNS
  record first, falling back to `A` (IPv4) if the connection attempt
  fails or the server has no AAAA record.
- **"SD card via USB" (F1 menu)**: on boards whose USB port wires the
  ESP32-S3's native USB-OTG controller straight to the connector
  (Xteink X4 Pro / Classic, LilyGO T5 E-Paper S3 Pro / Pro Lite /
  H752, M5Stack PaperS3, Waveshare ESP32-S3-ePaper-3.97,
  ESP32-S3-RLCD-4.2, ESP32-S3-Touch-LCD-7 and ESP32-S3-Touch-LCD-3.49,
  and all three Freenove FNK0104 boards -- confirmed working on
  physical hardware for every one of these boards), a new F1 menu
  item opens a picker for Off / Read-only / Read-write; the choice
  takes effect as soon as you leave that picker (Enter to confirm, or
  Esc to back out unchanged), not while you are still choosing.
  Turning it on exposes the SD card to a connected computer as a
  normal USB mass-storage drive;
  editing, creating files, and Git sync are all refused until it is
  switched back off (both from the file browser and from the F1 menu
  itself), switching between Read-only and Read-write while already
  connected forces a clean USB disconnect/reconnect so the computer
  re-reads the new write permission instead of keeping the one it saw
  at first mount, and it switches itself back off automatically if no
  USB host has been connected for 5 minutes (configurable), so
  leaving it on by mistake cannot lock the device out of its own SD
  card indefinitely. Turning it off (manually or via that automatic
  timeout) restarts the device: the ESP32-S3's native USB pins are
  shared between the OTG controller this feature uses and the
  separate USB-Serial-JTAG controller boards without a UART bridge
  chip rely on for flashing and the console, and handing the pins
  back at runtime is not enough by itself to reliably restore
  flashing on every board, so a restart -- the same fix a physical
  reset button press provides -- runs as a safety net every time. The
  menu item is disabled ("no SD card") and does nothing when picked
  if no card is mounted; once a session is running it stays available
  regardless of card state, so a card pulled out mid-session can
  still be switched back off. M5Stack Tab5 was evaluated (its USB-C
  charging port sits on a USB-OTG controller separate from the one
  the wired-keyboard feature already uses in host mode on its USB-A
  port) but does not work there in practice, so it is not on this
  list.

### Fixed

- **WiFi: editing `wifi.cfg` on the SD card now takes effect.**
  Previously `wifi_manager_connect()` only read the file the very
  first time (to seed NVS); every later `Ctrl+W` reconnect used the
  cached NVS credentials and ignored the file entirely, so changing
  the SSID or password on the card had no effect until NVS was wiped
  by some other means. The file is now read on every connect attempt,
  and a mismatch against the cached NVS credentials (new SSID, or a
  changed password for the same one) replaces them before connecting.
- **Git sync: crash on a brand-new sync against an empty remote with
  no local files.** Syncing an empty repository for the first time
  (no commits on the remote, no `*.md` files on the SD card) crashed
  the firmware (`LoadProhibited` at address 0) instead of completing
  as a no-op. The crash was a `NULL` pointer read in the "which files
  changed" bookkeeping, reached only when both sides start out empty.
- **Git sync: pushing to an empty (branch-less) remote never actually
  pushed anything.** The push-trigger check compared the local commit
  against itself instead of against the remote in this case, so it was
  always trivially "nothing changed" and the block never ran -- local
  commits synced to the SD card's own `.git` history but never reached
  the server, silently, with no error shown.
- **Git sync: commit timestamps could drift minutes into the future
  after the device's first-ever boot.** The wall-clock SNTP sync
  skipped itself whenever `time(NULL)` already read a "plausible"
  post-2025 date -- but ESP-IDF's system clock keeps ticking through
  deep sleep via the RTC timer domain (the internal RC oscillator on
  boards with no external 32kHz crystal, which drifts), so it always
  looked plausible after the very first boot and the real correction
  never ran again. SNTP is now attempted once every boot regardless,
  and the query now goes to `2.pool.ntp.org`.

## [1.0.5] - 2026-09-16

### Added

- **Display upside down** setting (F1 -> Settings): turns the whole
  UI 180 degrees, for boards or enclosures that can be mounted either
  way up. Persisted in NVS and applied on the next restart, which is
  offered right when you leave the Settings screen. Boards that
  already expose a live-apply "Rotate 180" toggle keep using that
  instead (no duplicate setting).
- **18px and 22px base font size** options (F1 -> Settings -> "Base
  font size") on non-HIDPI (Greybeard font) boards, alongside the
  existing 11/14/16px. Two new Greybeard heading slots (30px, 34px)
  back their H1/H2 headings.
- **Deep sleep from the rocker button** on the Waveshare
  ESP32-S3-ePaper-3.97: holding the Up/Function/Down rocker's center
  (Function) press for 2 seconds now enters deep sleep, alongside its
  existing short-press Enter injection. Exposed as a generic Kconfig
  option (`DRAFTLING_SLEEP_BUTTON_GPIO`) other boards can opt into.

### Changed

- **Faster e-paper refresh on the Elecrow CrowPanel 5.79"**: full
  refresh now uses the same fast differential waveform as partial
  refresh (matching the Waveshare ESP32-S3-ePaper-3.97) instead of the
  slow flood-fill waveform, and per-keystroke partial refresh fires a
  single activation trigger instead of two. User-tested on real
  hardware as noticeably faster and smoother typing.

### Fixed

- **Screen margin settings ("Margin left" / "Margin top") moved the
  wrong edge of the screen** on every board except the Waveshare
  ESP32-S3-ePaper-3.97 and the Xteink e-paper boards -- e.g. "Margin
  left" visibly shrank the *right* margin on the Waveshare RLCD-4.2.
  The left/top offset is now applied consistently across all display
  backends.
- **Dropped scanlines in the 18px, 22px and 26px Greybeard fonts**:
  freetype's autohinter was dropping rows out of glyphs (a blank row
  mid-stroke on diagonals like "V"/"X", a missing row on "O"/"Q"'s
  ring, etc.) when rendering at exactly these sizes. Regenerated with
  autohinting disabled; only cosmetic at 22px, unnoticed before now
  because 18px only backed headings until this release added it as a
  body size.

## [1.0.4] - 2026-09-11

### Fixed

- **E-paper boards in portrait orientation stopped updating while
  typing** (reproduced on the Waveshare ESP32-S3-ePaper-3.97 and
  Xteink X4 Pro): the fast partial-refresh path clipped the panel
  refresh to a rectangle computed in LVGL's logical, pre-rotation
  coordinates, but the panel driver intersects that clip against a
  dirty region tracked in physical (post-rotation) coordinates. In
  portrait the two spaces don't line up, so the clip usually
  intersected to nothing and every keystroke's refresh was silently
  dropped -- new text was written to the off-screen framebuffer but
  never reached the panel until a full refresh (Ctrl+R) redrew
  everything at once. The clip rectangle is now mapped through the
  same rotation transform the flush path already applies to pixel
  data.

## [1.0.3] - 2026-09-11

### Added

- **Waveshare ESP32-S3-ePaper-3.97** board support: a 3.97" 800x480
  e-paper board with an SSD1677-family panel controller, an AXP2101
  PMIC (battery monitoring, and switching the panel's own analog
  supply rail), no touchscreen (four buttons drive editor navigation
  instead), and on-board MicroSD over SDMMC. Build it with `idf.py
  --preset waveshare_epaper_397`.
- **Xteink X4 Classic** (also sold as "X4 v2") support: the
  buttons-only, no-front-light sibling of the X4 Pro. Shares the X4
  Pro's ESP32-S3, 800x480 e-paper panel (SSD1677 / UC8179 / UC8279,
  auto-detected), CW2017 fuel gauge and SDMMC card slot. Eight buttons
  drive the whole editor without a keyboard: Power = F1 / hold to
  forget keyboards, two side keys = Up/Down, four bottom keys =
  Left/Right/Enter/Esc. Build it with `idf.py --preset
  xteink_x4_classic`.
- **Ctrl+ArrowDown / Ctrl+ArrowUp** as equivalents to Page Down / Page
  Up.

### Changed

- Page Up/Down (and the new Ctrl+Down/Up) now jump by however many
  lines actually fit on screen instead of a fixed estimate, so they no
  longer overshoot past the end of a document made of long,
  word-wrapped lines.
- Scrolling at the edge of the view -- typing or navigating off the
  bottom/top of the screen, including mid-paragraph word-wrap -- now
  jumps by about 60% of the screen instead of one line at a time, so
  continuous typing/navigation near the edge needs far fewer redraws.
  Especially noticeable on e-paper, where every redraw is a visible,
  non-instant refresh.

### Fixed

- **E-paper full refresh no longer leaves black text visibly faded**
  on SSD1677-family panels (Waveshare ESP32-S3-ePaper-3.97, Xteink X4
  Pro / Classic): full refresh now uses the same differential waveform
  already used for partial refreshes, which reaches true black
  cleanly.
- **Fewer unnecessary full e-paper refreshes** on the Waveshare
  ESP32-S3-ePaper-3.97: the check for "is this edit too big for a fast
  partial refresh" now measures how much content actually changed,
  instead of the bounding box between two small, far-apart changes
  (e.g. the title bar and the cursor), which could by itself span most
  of the screen.
- **Selecting part of a word-wrapped line across the wrap point**
  (e.g. Shift+ArrowUp, or several Ctrl+Shift+ArrowLeft, from the end
  of a long line) no longer highlights the whole line as if it were
  fully selected. Backspace was previously deleting only the true,
  smaller selection, leaving the apparently-selected beginning of the
  line behind.

## [1.0.2] - 2026-09-06

### Added

- **Active language layouts** setting (F1 -> Settings -> "Active
  layouts"): choose which of the compiled-in keyboard layouts Ctrl+L /
  Win+Space rotate through, instead of always cycling every layout
  enabled in the firmware build. Defaults to US and UA. The title bar
  only shows the current layout's name when more than one layout is
  active, since there is nothing to switch to otherwise. In the picker,
  Space toggles the highlighted layout the same as Enter.
- All five keyboard layouts (US, UA, DE, FR, HE) are now enabled by
  default in `idf.py menuconfig` (`DRAFTLING Keyboard Layouts`);
  previously only US and UA were on by default.
- **Ctrl+P puts the device into deep sleep.** If the open document has
  unsaved changes the editor first asks: **Save and sleep**, **Sleep
  without saving** (the edits are dropped), or **Cancel**. With no
  unsaved changes it sleeps immediately. `Ctrl+P` and the split
  shortcuts `Ctrl+1` / `Ctrl+2` / `Ctrl+3` now also work from the file
  browser: enabling a split switches to the editor so it is visible
  right away, and `Ctrl+1` collapses a split from anywhere (including
  the file selector a split editor shows on Esc).
- **Portrait display orientation** (F1 -> Settings -> "Display
  orientation": Landscape / Portrait). Portrait turns the whole UI a
  quarter turn; split-screen editing then divides the screen top/bottom
  instead of left/right, since the split always follows the display's
  long side. Takes effect after a restart (the editor offers one on the
  way out of Settings), the same as the screen margins. On the Xteink
  X4 Pro portrait turns the opposite way from the other boards, to suit
  the enclosure.

### Changed

- **"Sleep now" moved from F1 -> Settings to the top-level F1 menu**, and
  now prompts about unsaved changes just like Ctrl+P.
- A user-initiated sleep (Ctrl+P, "Sleep now") that chooses "Sleep
  without saving" genuinely discards the unsaved edits. An *automatic*
  sleep on the inactivity timeout still saves everything first, as
  before.
- **Crash-safe file writes.** Saving a document (and its cursor/scroll
  sidecar, and files written by Git sync) now writes to a temporary
  file that is flushed to the MicroSD card and then renamed over the
  target. A power loss or a card pulled out mid-save can no longer
  truncate or corrupt the file being written -- the previous contents
  stay intact until the complete new version is in place.

### Fixed

- **Touch input was a quarter turn off** on any board rendering at a 90
  or 270 degree rotation -- the natively-portrait Freenove FNK0104B /
  FNK0104S, and any board in the new portrait orientation. The LVGL
  display rotation fed to the touch-point transform did not match the
  sense of the framebuffer rotation; taps now land under the finger.
- **Xteink X4 Pro**: the touchscreen no longer comes up dead after a
  restart from the Settings "restart to apply" prompt (or a panic /
  watchdog). A warm reboot does not reset the GT911, which then came
  back stuck at its fallback I2C address and never scanning; the
  controller is now fully power-cycled and hardware-reset with the
  datasheet address-select timing early in boot, before the shared I2C
  bus is created.
- **Xteink X4 Pro**: the flashed partition table now keeps an `otadata`
  partition and a dual-OTA app layout (`ota_0` / `ota_1`), instead of a
  single `factory` partition. The stock Xteink firmware and the
  third-party Crosspoint firmware are installed by OTA updaters that
  abort with "Partition table has no otadata partition" against the old
  layout; with this change the device can be returned to stock or moved
  to Crosspoint without re-flashing a partition table over USB first.
  (Re-flashing Draftling on an X4 Pro that already runs it clears the
  BLE keyboard pairings once, because the NVS partition is resized.)
- Ctrl-letter shortcuts (and the file browser's unmodified "N: New
  file" key) no longer silently stop working when a non-Latin layout
  (Ukrainian, Hebrew) is active -- they now resolve to the same US
  physical key position as if the US layout were selected. Under a
  Latin layout (German, French) they instead resolve to whatever
  letter that physical key produces on the national layout, even when
  that letter has moved off the classic US letter-key block: Ctrl+Z
  lands on the key printed "Z" on a German (QWERTZ) keyboard, and
  Ctrl+M on a French (AZERTY) keyboard is the semicolon key, since
  AZERTY moves "m" there.

## [1.0.1] - first release

Baseline release. See git history up to tag `v1.0.1` for everything
included.
