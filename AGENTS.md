# Copilot Instructions

All firmware sources and build files live under `firmware/` (see
"Repository Layout" below for the full tree). Every path in this
document -- `main/...`, `components/...`, `CMakeLists.txt`,
`CMakePresets.json`, `sdkconfig.defaults*`, `partitions*.csv`,
`build/<board>` -- is relative to `firmware/` unless stated otherwise.
The repository root also has `docs/`, `images/`, `3D_Prints/`, `misc/`
(separate ESP-IDF projects, see "M5Stack Tab5 and ESP-Hosted" and
"Factory reset image" below),
`online_demo/` (the WebAssembly demo, see "Online demo" below),
`linux/` (the native Linux program, see "Linux application" below),
`web_client/` (the browser application, see "Web client" below), and
the top-level `README.md` / `HARDWARE.md` / `BUILDING.md` / this file.
The web flasher, https://flasher.draftling.art/, is a repository of
its own, github.com/clackups/draftling-flasher, checked out next to
this one as `../draftling-flasher` (see "Publishing a Release" below).

## Git Author

All commits in this repository -- and in every other Draftling-related
repository (draftling, draftling-flasher, draftbox, draftbridge) --
must use `clackups <clackups@gmail.com>` as both author and
committer. Check `git config user.name` / `user.email` before
committing, and pass `--author="clackups <clackups@gmail.com>"` if
they differ. Never commit under any other identity.

## Experimental Branch

This branch, `draftek-exp002` (PR #158, the Draftek experiments), will
never be merged into `main`: it covers testing experiments only.
Anything in it that other boards can use goes to `main` in a PR of its
own. The
dual-display feature (`DRAFTLING_DISPLAY_DUAL`, see "Two displays") is
in `main`, without a board that uses it: make changes to it there and
merge `main` into this branch. Leave this section out of whatever moves
to `main`.

## Code Style

- Do not use non-ASCII characters anywhere in the repository -- in code,
  comments, string literals, commit messages, or documentation (including
  Markdown files under `docs/` and this `AGENTS.md`). All files must be
  ASCII-only. Use ASCII equivalents instead: `u` (or `micro`) for `mu`,
  `->` for an arrow, `--` for an em-dash, `>=` / `<=` for the inequality
  glyphs, `ohm` for the ohm symbol, `deg` for the degree sign, `sec.` for
  the section sign, etc. The only exceptions are the auto-generated LVGL
  font sources under `components/fonts/` (e.g. `lowres_*.c`), whose
  comments reference the Unicode glyphs they encode, and the vendored
  third-party sources under `components/harfbuzz/src/` and its
  `COPYING`, which stay byte-identical to the upstream release.
- All board-specific configuration -- pin numbers, panel dimensions,
  wakeup GPIOs, brand strings, etc. -- belongs in `main/Kconfig.projbuild`
  and the per-board header files under `main/boards/`. C and C++ files
  outside `main/` must NOT reference specific board models (no
  `#if defined(CONFIG_DRAFTLING_MODEL_*)`, no hard-coded board names).
  Use the derived feature flags (`CONFIG_DRAFTLING_DISPLAY_EPD`,
  `CONFIG_DRAFTLING_DISPLAY_RLCD`, `CONFIG_DRAFTLING_DISPLAY_HAS_BACKLIGHT`,
  `CONFIG_DRAFTLING_HAS_BATTERY`, `CONFIG_DRAFTLING_SD_SDMMC`,
  `CONFIG_DRAFTLING_WAKEUP_GPIO`, etc.) exposed by `main/Kconfig.projbuild`
  instead. To add a new model, introduce a new `DRAFTLING_MODEL_*` choice
  option, set the matching derived flags / `default` lines for the existing
  feature symbols, create a new per-board header file under `main/boards/`
  defining the board's `BOARD_NAME`, pin numbers and `WAKEUP_GPIO_NUM`, add
  the corresponding `#elif` include directive in `main/app_config.h`, and
  update `main/main.cpp`'s display init switch as needed -- no other
  C / C++ file should require changes.
- `main/main.cpp` holds only what the boards share and must not test
  `CONFIG_DRAFTLING_MODEL_*` either. Code that one board (or family)
  needs goes to `main/boards/<board>.cpp`, as hooks of `board_ops`
  (`main/board.h`), listed in `main/CMakeLists.txt`; see "main/" under
  "Component Details".

## Changelog

- Every change that adds a user-facing feature, changes user-visible
  behaviour, or fixes a user-visible bug must add an entry to
  `CHANGELOG.md` (repository root) under `## [Unreleased]`, in the
  same commit / PR as the change itself. Use the existing
  `### Added` / `### Changed` / `### Fixed` subsections and the
  existing style: a bold one-line summary followed by a short
  explanation written for users, not developers. Purely internal
  changes (refactors, build tooling, documentation of the development
  process) need no entry.
- When publishing a release (see "Publishing a Release" below), rename
  `## [Unreleased]` to `## [X.Y.Z] - YYYY-MM-DD` and start a new empty
  `## [Unreleased]` section above it.

## User Documentation

- Adding a board, or changing what a board does that a user can see
  (buttons, features), must also update the user
  documentation in the same commit: the board's row in the summary
  table and its section in `HARDWARE.md`, the board list in
  `README.md`, and the board's entries in this file (the "Supported
  Hardware" table, the hardware-model list under
  `main/Kconfig.projbuild`, the preset list under "Building").
- Do not write "tested on physical hardware", "untested", "not yet
  verified on hardware" or similar test-status notes about a board or
  feature anywhere in the repository (code comments, `HARDWARE.md`,
  `README.md`, `CHANGELOG.md`, this file, the flasher manifest):
  everything is tested on physical hardware before it is released.
  Describing what was observed on hardware while debugging ("on
  hardware the panel held GPIO0 LOW") is fine; a status claim is not.

## Project Overview

Draftling is a distraction-free Markdown text editor for ESP32-S3-based
development boards with reflective LCD displays (plus one ESP32-P4, one
ESP32-C5, one ESP32-C61 and one ESP32-S31 board). It is built with the
ESP-IDF framework (v6.1+) and uses LVGL v9 for the graphical
interface.

The user connects a Bluetooth keyboard and edits Markdown files stored on
a MicroSD card. The reflective LCD needs no backlight and works well in
daylight. On request the device connects to WiFi and synchronizes files
with a remote Git repository using a built-in Git client that speaks the
standard smart HTTP protocol (a local commit history is kept on the SD
card).

### Supported Hardware

| Board | Display |
|-------|---------|
| Waveshare ESP32-S3-RLCD-4.2 | 4.2-inch reflective LCD, 400x300 |
| M5Stack PaperS3 | 4.7-inch e-paper (ED047TC1), 540x960 |
| Waveshare ESP32-S3-LCD-3.16 | 3.16-inch ST7701 RGB color LCD, 320x820 portrait rendered landscape at 820x320, no touch |
| Elecrow CrowPanel ESP32 HMI 5.0" | 5.0-inch RGB parallel color LCD, 800x480, GT911 touch (reset via PCA9557 on v3.0), 4 MB flash |
| VIEWE UEDX80480043E-WB-A / -WB-B | 4.3-inch ST7262 RGB parallel color LCD, 800x480, GT911 touch (Sunton ESP32-8048S043C pin map) |
| Waveshare ESP32-S3-Touch-LCD-7B | 7-inch RGB parallel color LCD, 1024x600, GT911 touch, dimmable backlight and battery voltage through Waveshare's IO EXTENSION expander |
| Guition JC4827W543C | 4.3-inch NV3041A QSPI color LCD, 480x272, GT911 touch, 4 MB flash |
| Freenove FNK0104A | 2.8-inch ILI9341 color LCD, 320x240, no touch |
| Freenove FNK0104B | 2.8-inch ILI9341 color LCD, 320x240, FT6336U touch |
| Freenove FNK0104N | 3.5-inch ST77922 QSPI color LCD, 480x320, ST77922 built-in touch |
| Freenove FNK0104S / Hosyond ES3C40P | 4.0-inch ST7796 color LCD, 480x320, FT6336U touch; the ES3C40P is a copy with another ST7796S panel, same image |
| MicroJournal Rev 5.0 / 5.1 | ILI9341 (5.0) or ST7789 (5.1) color LCD, auto-detected, 320x240, shared-SPI MicroSD, USB host |
| MicroJournal Rev.6 | the Rev 5 display and MicroSD wiring (ILI9341 or ST7789, auto-detected, 320x240), built-in 48-key keyboard matrix on GPIO pins, no Bluetooth |
| MicroJournal Rev.8 | 4.2-inch ST7306 reflective LCD (YDP420H001, "type 2"; or the older "type 1" module, Ctrl+Alt+D), 400x300, built-in key-matrix keyboard, documents in internal flash (16 MB), no Bluetooth |
| Viewe UEDX24320028E-WB-A + UEED035HV-RX40-L001 | 3.5-inch ST7365 transflective color LCD (separately sold display on the board's connector), 480x320, CHSC6540-compatible touch |
| Xteink X4 Pro | 4.26-inch e-paper (SSD1677/UC8179/UC8279, auto-detected), 800x480, GT911 touch |
| Xteink X4 Classic (X4 v2) | 4.26-inch e-paper (SSD1677/UC8179/UC8279, auto-detected), 800x480, no touch, no front-light |
| LilyGO T5 4.7" E-Paper (ESP32-S3) / MicroJournal Rev.7 | 4.7-inch e-paper (ED047TC1, shift-register control lines, FastEPD), 960x540, no touch; Rev.7 = the same board with its USB-C port as a USB keyboard host |
| Elecrow CrowPanel ESP32-S3 5.79" E-Paper HMI | 5.79-inch e-paper (SSD1683 x2), 792x272, no touch |
| Waveshare ESP32-S3-ePaper-3.97 | 3.97-inch e-paper (SSD1677-compatible), 800x480, no touch |
| Seeed Studio reTerminal E1001 | 7.5-inch e-paper (UC8179), 800x480, no touch |
| Seeed Studio TRMNL 7.5" (OG) DIY Kit | the reTerminal E1001's 7.5" UC8179 e-paper, 800x480, on a XIAO ESP32-S3 Plus + XIAO ePaper driver board EE04, no MicroSD slot: documents in internal flash (16 MB) |
| Draftek experiment #001 | WEMOS LOLIN S3 Pro + Waveshare 7.5inch e-Paper HAT (V2): 7.5" UC8179 e-paper, 800x480, MicroSD on the LOLIN's SPI slot |
| Draftek experiment #002 | WEMOS LOLIN S3 Pro + a 5.83" UC8179 e-paper module, 648x480, MicroSD on the LOLIN's SPI slot |
| Draftek experiment #003 | WEMOS LOLIN S3 Pro + a JLX384160G-9805-PN module: 5.1" ST7586S LCD, 384x160, 4 grey levels, backlight, no touch, MicroSD on the LOLIN's SPI slot |
| Draftek experiment #004 | WEMOS LOLIN S3 Pro + two YDP420H001-V3 modules: 4.2" ST7306 reflective LCDs, 2 x 400x300, one document on each (`DRAFTLING_DISPLAY_DUAL`), no touch, MicroSD on the LOLIN's SPI slot |
| Draftek experiment #005 | WEMOS LOLIN S3 Pro + a GoodDisplay GDEH0576T81 on a DESPI-C02 adapter: 5.76" SSD2677 e-paper, 920x680, no touch, MicroSD on the LOLIN's SPI slot |
| Draftek experiment #006 | WEMOS LOLIN S3 Pro + a Sipeed SPI2HDMI module: an HDMI monitor, 640x480 or 1280x720 with a 640x360 canvas (`DRAFTLING_DISPLAY_RESOLUTIONS`), no touch, MicroSD on the LOLIN's SPI slot |
| ZECTRIX NOTE4 Developer Kit (monochrome) | 4.2-inch SSD2683 e-paper with pulse refresh, 400x300, no touch, documents in internal flash (16 MB) |
| Seeed reTerminal Sticky | 3.97-inch e-paper (SSD1677/SSD2677, auto-detected), 800x480, GT911 touch |
| M5Stack PaperMono / PaperMono-Lite | 3.97-inch e-paper (SSD1677), 800x480, FT6336G touch |
| NiceMCU-C5E-DEV_2.8IPS (ESP32-C5) | 2.8-inch ST7789 IPS color LCD over PARLIO, 320x240, CST816D / FT6336G touch |
| OnePage Reader (ESP32-C61) | 4.26-inch e-paper (SSD1677), 800x480, no touch, MicroSD on the panel's SPI bus |
| WKS ESP32-S31 CB (ESP32-S31) | one of four RGB parallel color LCDs on its 40-pin connector (4.3" 480x272, 4.3" 800x480, 5" 800x480, 7" 1024x600; Ctrl+Alt+D), GT1151 / GT911 / FT5446 touch, USB-A keyboard host |

The Seeed Studio reTerminal E1001 uses a Good Display GDEY075T7 7.5-inch
monochrome e-paper panel driven by an UltraChip UC8179 controller over
SPI. It uses OTP waveforms with hardware windowing (PARTIAL_IN 0x91,
PARTIAL_WINDOW 0x90, PARTIAL_OUT 0x92) for fast partial updates (~450 ms)
and TSSET 0x5A for periodic full refreshes (~1.2 s). The Waveshare
7.5inch e-Paper HAT (V2), the same 800x480 UC8179 panel class, runs on
the same backend in the Draftek experiment #001 board, and a 5.83"
648x480 UC8179 module (the GDEQ0583T31 class, which GxEPD2 drives with
the E1001's sequences) in the Draftek experiment #002. The Xteink X4 Pro's UC8179 / UC8279 panel
variants use their own reverse-engineered OEM waveforms and are also
supported.

The Freenove FNK0104N (3.5-inch ST77922 QSPI color LCD) was dropped
once (commit 7412216) because its screen stayed black, and was later
re-added. The cause was an ESP-IDF bug, not the panel protocol:
`spicommon_bus_initialize_io()` tests `flags & SPICOMMON_BUSFLAG_OCTAL`,
which is also true for `SPICOMMON_BUSFLAG_QUAD` (OCTAL = QUAD |
IO4_IO7). On a bus whose pins are the SPI2 IOMUX pins (GPIO9-14 on the
ESP32-S3, as on this board) it then calls `bus_iomux_pins_set_oct()`
and moves the clock and data pins to the octal IOMUX function, so no
signal reaches the device. Never pass `SPICOMMON_BUSFLAG_QUAD` (or
`_OCTAL`) to `spi_bus_initialize()` on SPI2 IOMUX pins: quad
transfers work without it, the flag only adds pin checks. See
`components/display/display_st77922.cpp`.

The NiceMCU-C5E-DEV_2.8IPS is the only ESP32-C5 board. The C5 has a
single general-purpose SPI controller (SPI2), and this board puts the
LCD and the MicroSD slot on different pins, so the LCD is driven by
the PARLIO peripheral in 1-bit SPI mode (`esp_lcd_new_panel_io_parl()`,
`CONFIG_DRAFTLING_LCD_BUS_PARLIO`) and SPI2 serves the SD card. Other
C5 differences handled in shared code: no SDMMC host (`sd_card_init()`
is a stub there), `gpio_hold_en()` holds a pad through deep sleep on
its own (`gpio_deep_sleep_hold_en()` does not exist), no EXT0 wake
and deep-sleep wake only on GPIO0-6 (the board wakes by RESET), the
`vroland/epdiy` component is pulled in only for `target == esp32s3`,
BLE 5.0 features off in `sdkconfig.defaults.bluetooth.esp32c5` (as on the
C61: Bluedroid otherwise reconnects with LE Extended Create Connection,
which the controller refuses after legacy scanning, reason 0x100),
and IDF's C5 `BT_CONTROLLER_INIT_CONFIG_DEFAULT()` needs
`-Wno-missing-field-initializers` in `components/ble_keyboard`.

## Factory reset image

`misc/s3_factory_reset/` is a separate ESP-IDF project (ESP32-S3, 4 MB
flash, `idf.py build`, user docs in its `README.md`): an image that
erases 0x9000 .. 0xEFFF, the NVS partition of every Draftling
partition table (all settings, WiFi and Bluetooth bonds; also the
`otadata` of the 16 KB-NVS tables), checks it reads back blank and
prints the result every 5 s on the console. Documents are not
touched. If a partition table moves NVS or makes it larger than
0x6000, update its `partitions.csv` too.

## M5Stack Tab5 and ESP-Hosted

The Tab5 (ESP32-P4) reaches its Wi-Fi / BLE radio, an on-board
ESP32-C6, over SDIO with `espressif/esp_hosted ~3.1.0`
(`main/idf_component.yml`, `target == esp32p4`). The P4 settings are in
`sdkconfig.defaults.esp32p4`: ESP-Hosted's Tab5 profile
`CONFIG_ESP32P4_TAB5_C6_BOARD` fixes the pins and the C6 reset line;
`CONFIG_ESP_HOSTED_AUTO_CALL_INIT_BEFORE_APP_MAIN=n`, because the C6
has no supply until `main/boards/m5stack_tab5.cpp` enables WLAN_PWR_EN
through the BSP and
then calls `esp_hosted_init()` itself. It then reads the C6's
version (`esp_hosted_get_coprocessor_fwversion()`), shows it on the
F1 -> System & Storage -> Hardware information page
(`editor_ui_set_coprocessor()`) and
halts with an on-screen message below 3.1: ESP-Hosted 3.x keeps the link up with
older C6 firmware, but the Bluetooth bring-up in `ble_keyboard.cpp`
(`esp_hosted_bt_host_stack_setup()`, `CONFIG_ESP_HOSTED_HOST_FEAT_BT`)
needs 3.1 and would otherwise abort in a reboot loop.

`misc/p4_upgrade_cp/` installs esp-hosted 3.1 on a P4 board's radio
co-processor from the P4 (user docs: its `README.md` and
`docs/tab5-esp-hosted.md`). Both projects are built per board with
`idf.py --preset <board>` (`m5stack_tab5` is the only one so far;
`build.sh <board>` builds both, `cp` first); the README lists what a
new board needs:

- `cp/`: the co-processor image (esp_hosted 3.1.0 co-processor, Wi-Fi
  + BLE controller over hosted HCI, SDIO packet mode), output
  `cp/build/<board>/cp_hosted.bin`. `sdkconfig.defaults` is common,
  `sdkconfig.defaults.<board>` sets the target, flash and partition
  table. The app version is taken from the esp_hosted pin in
  `cp/main/idf_component.yml`; the build fails above the preset's
  `CP_MAX_APP_SIZE` (Tab5: 1536 KB, the C6 app slot of the
  esp-hosted-mcu 1.x partition table; OTA keeps the old table).
- `p4/`: the upgrade tool. The board is a Kconfig choice
  (`P4UP_BOARD_*`, `main/Kconfig.projbuild`, selected by
  `sdkconfig.defaults.<board>`); `main/board.h` includes the board's
  header from `main/boards/` (names shown on screen, the image's chip
  id, SDIO slot and pins, reset line, `board_cp_power_on()`, display
  start / lock), and the board's BSP comes in through a
  `$CONFIG{P4UP_BOARD_*}` rule in `main/idf_component.yml`. It embeds
  `../cp/build/<P4UP_BOARD_ID>/cp_hosted.bin`, shows progress on the
  screen (LVGL, `ui.c`), and does not use the esp_hosted component:
  `cp_sdio.c` is a minimal host for the co-processor's SDIO slave (the
  `esp_serial_slave_link` register protocol, the same in every
  esp-hosted version), and `hosted_proto.c` speaks the frame header,
  the serial TLV framing and the few RPCs needed (hand-encoded
  protobuf) in two dialects: esp-hosted-mcu (`RPCRsp`, ids 0x1xx,
  0.0.x - 3.x; OTA ids and message layouts are the same in all of
  them) and ESP-Hosted-FG (`ctrlResp`, ids 1xx, legacy interface
  numbers). `upgrader.c` tries bus settings from fast to slow, picks
  the dialect from the INIT event and a GetMACAddress probe, reads
  the version (INIT TLV 0x17 on 2.x+, GetCoprocessorFwVersion
  otherwise), runs OTA begin / write (1 KB chunks) / end / activate
  (activate is required on 2.6+; 1.x and FG switch the boot slot in
  OTA end), then resets the C6 and checks the new version.

## Online demo

`online_demo/` builds the editor firmware to WebAssembly with
Emscripten for https://demo.draftling.art/; `online_demo/README.md` has
the toolchain installation, build, deployment and design notes. The
visitor picks a screen -- a simulated Freenove FNK0104S (color LCD) or
Seeed reTerminal Sticky (e-paper) -- and a language pack; each pair is
its own build (`BOARDS` x `PACKS` in the `Makefile`, one variant per
`variant.mk` run, LVGL shared as one library from `lvgl.mk`). A
variant's `sdkconfig.h` is generated from the real `Kconfig.projbuild`
files, `sdkconfig.defaults.<board>` and `sdkconfig.defaults.lang_<pack>`
(`tools/gen_sdkconfig.py`, kconfiglib) and read back into make, which
selects the firmware's own `components/editor`, `kb_layout`, `fonts`,
`ime`, `harfbuzz`, `sd_card/sd_card.cpp` and
`display/display_{margins,orientation,flip,scale}.cpp` -- compiled
unchanged against LVGL 9.6.0 -- the way the component `CMakeLists.txt`
files do; `EMBED_FILES` blobs come in through `.incbin`
(`tools/gen_embed.py`). ESP-IDF headers are stood in for by
`online_demo/shim/include/` (its `miniz.h` cannot inflate, so the
demo reads only stored EPUB entries), and FreeRTOS, NVS, the display / touch
port, BLE keyboard, board buttons, WiFi, Git sync, USB MSC / Kermit,
standby and battery by `online_demo/src/*_demo.*`: single-threaded (a
task runs from a one-shot LVGL timer), storage in IndexedDB, network
and USB simulated. The e-paper panel (`src/display_demo.c`) follows
`display_reterminal_sticky.cpp` (first refresh full, later ones fast,
the next update waits while the panel is busy); keep the two in step.
When the editor starts using a new ESP-IDF / FreeRTOS call or a new
function of one of those component APIs, or a font / input-method
source or data file is added, add the stand-in or the `variant.mk`
selection there too, and check that `make` in `online_demo/` still
builds. The build output (`build/`, `dist/`, the `.wasm`) is not
committed.

## Linux application

`linux/` builds the editor firmware as a native Linux program with GNU
make; `linux/README.md` has the build requirements, options, packaging
and design notes. It works like the online demo -- the firmware's own
`components/editor`, `kb_layout`, `fonts`, `ime`, `harfbuzz`,
`sd_card/sd_card.cpp`, `display/display_{margins,orientation,flip,
scale}.cpp` and, unlike the demo, the real `components/git_sync`
compiled unchanged against LVGL 9.6.0, with ESP-IDF headers stood in
for by `linux/shim/include/` and the hardware by `linux/src/` -- but
it is a hardware model of its own: `DRAFTLING_MODEL_LINUX` (depends on
ESP-IDF's `IDF_TARGET_LINUX`, declared by `linux/tools/Kconfig.linux`;
`main/boards/linux.h`), selected by `linux/sdkconfig.defaults`, which
sets the derived flags (COLOR, HIDPI, TOUCHSCREEN for the mouse,
HAS_BATTERY for `/sys/class/power_supply`, NO_BLUETOOTH, no wake GPIO)
and `DRAFTLING_DISPLAY_RESIZABLE`. With that flag `editor_ui.cpp`
takes `SCR_W` / `SCR_H` from the LVGL display, splits panes along the
window's long axis (`split_top_bottom()`), leaves out the orientation,
rotate-180 and margin rows, and offers `editor_ui_can_relayout()` /
`editor_ui_relayout()` (a `rebuild_screens_for_theme()`): the LVGL port
(`linux/src/lvgl_port_linux.c`) changes the LVGL resolution only when
the former says yes (no dialog, picker or pop-up open) and calls the
latter. Real POSIX threads run the editor's tasks
(`linux/src/freertos_linux.c`); the main thread holds the recursive
LVGL lock while it runs `lv_timer_handler()`. I/O backends (Wayland,
X11 / XCB) are chosen at build time (`IO=`) and at run time (Wayland,
then X11, or `--io`; a backend without file descriptors -- the web
client's canvas -- waits through its `wait` hook instead of `poll()`);
everything but libc is linked
statically (libwayland-client is built from source). The data folder
is the process's current directory and the SD card layer is mounted at
`.`, since the firmware's path buffers are sized for `/sdcard`. Git
sync and Draftbox run over `linux/src/http_client_linux.c`
(`esp_http_client` on sockets + OpenSSL); WiFi state and
NetworkManager control are `nmcli` calls (`linux/src/wifi_linux.c`).
Standby is `DRAFTLING_STANDBY_DISPLAY_OFF` there: Ctrl+P, "Sleep now"
and the inactivity timeout (`linux/src/standby_linux.c`) run the
pre-sleep hook and blank the window (`display_sleep()`), and
`standby_enter_sleep()` returns; the next input wakes it
(`linux_standby_wake()`, the waking input is swallowed).
`DRAFTLING_HAS_QUIT` adds F1 -> "Quit Draftling" (`MENU_ITEM_QUIT`,
letter `Q`; with unsaved changes in any open document the leave prompt with
`EXIT_PURPOSE_QUIT`), which calls `standby_quit()`.
`make` builds the Linux-only `all` language pack
(`DRAFTLING_LANG_PACK_ALL`, see "Language packs") with every I/O
backend as `build/bin/draftling`; other packs (`PACKS=`) become
`draftling-<pack>` (`MAIN_PACK` names the one called `draftling`).
`FEATURES=neo` (comma-separated, see "Feature packs") adds
`firmware/sdkconfig.defaults.feature_<name>` per feature pack; objects
go to `build/p/<pack>+<features>-<io>/`, and the program keeps its name
and is relinked through a stamp file (`build/p/features-<pack>`) when
the set changes. Packages are built without feature packs.
`ARCH=<Debian architecture>` (`linux/arch.mk`, included by every
makefile there) cross-builds with the `<triplet>-` toolchain into
`build/<arch>/`, with `PKG_CONFIG_LIBDIR` set to the target's
multiarch folder and a generated meson cross file for libwayland;
`make deb ARCH=arm64` gives an arm64 package.
Desktop clipboard: Ctrl+C / Ctrl+X hand the copied text to the weak
`editor_host_clipboard_set()` hook (no-op on a device), and Ctrl+V
asks `editor_host_clipboard_request()`; when that returns true the
text arrives later through `editor_ui_host_clipboard_text()` and
`key_drain_cb()` holds the key queue meanwhile (`HOST_PASTE_TIMEOUT_MS`).
`linux/src/clipboard_linux.c` implements the hooks over the backend's
`clip_set` / `clip_request` (and `poll_fds`, extra descriptors the
main loop waits on): `io_wayland.c` uses `wl_data_device` with
non-blocking pipes, `io_x11.c` the CLIPBOARD selection with INCR. No
primary (middle-click) selection.
"WiFi connected" (`wifi_manager_is_connected()`) means the computer's
WiFi device; Backlight (`DRAFTLING_DISPLAY_HAS_BACKLIGHT`, default level
`DRAFTLING_BACKLIGHT_DEFAULT_PCT` = 100): `display_linux.c` sets the
screen's `/sys/class/backlight` device (`--backlight NAME|none`,
otherwise the best by type) through its `brightness` file or, failing
that, logind's `Session.SetBrightness` via `busctl`, checked at start
by writing the current level (`linux_backlight_init()`); it reports
that level through `display_get_backlight()` (weak `-1` default in
`editor_ui.cpp`), which the editor keeps while no level is saved.
Without one, `linux_port_set_dim()` makes `lvgl_port_linux.c` present
a dimmed copy of the frame, unless the I/O backend's optional
`set_dim` hook dims it itself (the web client).
`wifi_manager_network_up()` (any default route on Linux,
the same as WiFi on a device) is what Git sync, Draftbox and the
Ctrl+G / Draftbox "connect first" checks ask. When the editor or
the Git client starts using a new ESP-IDF / FreeRTOS call or component
API, or a font / input-method / git_sync source or data file is added,
add the stand-in or the `draftling.mk` selection there too, and check
that `make` in `linux/` still builds. The build output (`build/`,
`dist/`) is not committed.

`make flatpak` builds Flatpak bundles (`dist/draftling_<version>_
{x86_64,aarch64}.flatpak`; Flathub has no armhf runtime) from
`linux/packaging/flatpak/art.draftling.Draftling.yml` with
flatpak-builder in the Freedesktop SDK 25.08 (aarch64 under
qemu-user-binfmt). The manifest builds with `FLATPAK=1`:
`linux/sdkconfig.defaults.flatpak` sets `DRAFTLING_LINUX_FLATPAK`
(prompted, `depends on DRAFTLING_MODEL_LINUX`), which turns off
`DRAFTLING_DISPLAY_HAS_BACKLIGHT` and `DRAFTLING_HAS_BATTERY` and sets
`DRAFTLING_NETWORK_HOST_MANAGED`: `src/wifi_host.c` replaces
`src/wifi_linux.c` (`wifi_manager_network_up()` always true, no WiFi
device), and `editor_ui.cpp` leaves out the WiFi menu (and F1 ->
Connectivity, empty without Bluetooth), Ctrl+W, its help row and the
WiFi step and wording of Format SD card. `FLATPAK=1` also means
`LINK=dynamic` (the runtime's shared OpenSSL / XCB / libwayland and
the SDK's wayland-scanner / wayland-protocols, output in
`build/flatpak/`). Documents and settings stay at `$XDG_DATA_HOME` /
`$XDG_CONFIG_HOME` `/draftling`, which Flatpak maps into
`~/.var/app/art.draftling.Draftling/`; permissions are wayland,
fallback-x11, ipc and network only. The LVGL, Kconfiglib and miniz
pins in `linux/Makefile` are repeated in the manifest (flatpak-builder
builds offline): keep them in step.

## Web client

`web_client/` builds the editor firmware to WebAssembly as a web
application that fills the browser window; `web_client/README.md` has
the toolchain, build, deployment and design notes. It is the Linux
program's sibling, not the online demo's: a hardware model of its own,
`DRAFTLING_MODEL_WEB` (`depends on IDF_TARGET_WEB`, which
`main/Kconfig.projbuild` declares off for every other build and
`web_client/tools/Kconfig.web` sets; `main/boards/web.h`), selected by
`web_client/sdkconfig.defaults` and always built with the `all`
language pack (feature packs: `FEATURES=neo`, as for the Linux program,
objects in `build/p+<features>/`; the deployed client has none). Its derived flags follow the Linux Flatpak's: COLOR,
HIDPI, TOUCHSCREEN, RESIZABLE, NETWORK_HOST_MANAGED, NO_BLUETOOTH,
STANDBY_DISPLAY_OFF, HAS_QUIT, HAS_BACKLIGHT ("Brightness", default
100: the backend's `set_dim` hook hands the level to the page,
`Module.webBrightness`, which dims everything it shows with a CSS
`brightness()` filter on `#turn`); no battery or wake GPIO. It
compiles the firmware sources `linux/draftling.mk` does (the real
`git_sync` included) and reuses the Linux stand-ins that are plain
POSIX -- `freertos_linux.c`, `nvs_linux.cpp`, `standby_linux.c`,
`clipboard_linux.c`, `keyboard_linux.c`, `lvgl_port_linux.c`,
`display_linux.c`, `wifi_host.c`, `battery_linux.c` (`LINUX_SRCS` in
`web_client/client.mk`) -- with `linux/shim/include/`, overridden by
`web_client/shim/include/` (SHA-1 and base64 without OpenSSL). Emscripten
pthreads with `PROXY_TO_PTHREAD`: `main()` and every task are Web
Workers, so the LVGL loop, the Git client and the file system may
block while the page's thread owns the DOM; this needs cross-origin
isolation (COOP / COEP headers, added by `web/sw.js` when the server
does not send them). Storage is the origin-private file system through
WasmFS (`/opfs/documents` is the SD card and the current directory,
`/opfs/settings` holds `settings.nvs`); `web/client.js` starts the
program only with persistent storage (`navigator.storage.persist()`)
and a Web Lock (one copy per browser profile). `src/io_web.c` is an
I/O backend of the Linux port (`LINUX_IO_WEB`; it uses the backend's
`wait` hook instead of file descriptors): the page queues DOM input
lock-free (`web_input()`, `WEB_EV_*` in `src/web_host.h`, keep in step
with `WEB_EV` in `client.js`; keys as Linux key codes from
`KeyboardEvent.code`, Command as Ctrl on a Mac) and gets changed
rectangles as RGBA (`Module.webPresent`); clipboard over
`navigator.clipboard` / the `paste` event. Touch mode (a coarse
pointer or a touch on the canvas): a tap focuses a hidden input
(`#kbd-proxy`, `type="password"` by default: Gboard and the like ignore
`autocomplete` / `autocorrect` / `spellcheck` but drop suggestions,
autocorrection and learning for passwords -- a "Suggest" button that
made it a text field showed no suggestions on Android and was removed;
the on-screen keyboard is kept up while there is no physical keyboard
(`keepKeyboard()`: after the field's blur, a viewport resize that
leaves `keyboardShown()` false, i.e. the visual viewport >= 3/4 of the
screen, or a tap on the canvas, with no Files panel or message open;
the field is blurred and focused again `REFOCUS_MS` later, plus
`navigator.virtualKeyboard.show()`, since a blur and focus in one go
leave a dismissed keyboard hidden); the key bar is a grid of
`--kb-cols` columns, `fitKeybar()`: as few equally full rows as fit
the width; the field is
emptied on blur / hide so no browser offers to save it; Enter /
Backspace / Tab keydowns without a code are mapped by `e.key`), which
brings up the on-screen keyboard and is what
Android hands a Bluetooth keyboard's input to; keys with a
`KeyboardEvent.code` still go through `onKeyDown()`, on-screen keyboard
text is read back from the field as a diff (Backspaces + US-keyboard
keys, as in the online demo), `#app` follows `visualViewport` and the
`#keybar` adds Esc / Tab / sticky Ctrl / arrows / F1 / Files / full
screen (hidden while a physical keyboard's coded keys arrive,
`setHwKeyboard()`). Modifier keys whose keydown the page saw count as
held until their keyup or a blur (`realDown`, `heldMods()`), also for
text read from the field: Android may leave `altKey` off the next key
or turn Alt + a letter into field input. A physical key the input
method takes (Android: AltGr+I is a dead key, keydown `keyCode` 229
with no code) is sent from its keyup, which still has the code; the
text the input method composed for it is dropped (`dropImeText()`),
and field text right after such a keydown waits `IME_WAIT_MS` for that
keyup. A keydown for a key already down is a repeat (Android does not
set `e.repeat`). Rounded screen corners: the editor tells the page the
setting (`editor_host_corners_changed()` -> `Module.webCorners`, which
pads the key bar's ends, `body.round-corners`), and the page reports
which corners of the canvas are screen corners (`reportCorners()`,
`WEB_EV_CORNERS`: only in full screen, the bottom ones only when the
canvas reaches the bottom of the screen -- no key bar or on-screen
keyboard below it) and the device pixels per CSS pixel; `io_web.c`
retries `editor_ui_set_screen_corners()` while a dialog is open.
Orientation (`DRAFTLING_DISPLAY_HOST_ROTATE`): the editor hands the
setting to `Module.webRotation`, and `layoutTurn()` sizes and turns
`#turn` (everything the page shows; with a transform always, it is
the box its fixed elements are placed in) a quarter turn clockwise
when the screen's shape (phones: `screen.orientation`, else the
window's) is the other one, half a turn more for Rotate 180; kept in
`localStorage` so the page starts turned. `localPoint()` /
`localSize()` undo the turn for pointer positions and sizes, and the
corner mask is turned to the program's frame. The size comes from
`localSize()` x `devicePixelRatio` when the observer's
`devicePixelContentBoxSize` disagrees with it (Chrome reports CSS
pixels there for a turned element). Mac key names: `main_web.cpp`
calls `editor_ui_set_mac_key_names(Module.webMacKeys)` before
`editor_ui_init()`; with `DRAFTLING_WEB_PAGE` `editor_ui.cpp` then
turns the `Ctrl+` / `Alt+` of every label (`lv_label_set_text()` and
`lv_list_add_button()` are macros there; document lines bypass them
with `(lv_label_set_text)()`) and help row into `Cmd+` / `Opt+`,
except Command keys macOS or the browser keep (`mac_reserved_cmd()`).
Back: Android turns a physical keyboard's Escape into Back, which
closed the installed app even though the page took the key; a
`CloseWatcher` (Chrome) and, on Android or installed, a history entry
of the page's own (`popstate`; the installed app still left with only
the watcher) catch it, re-armed on every key, key release and tap
(`armBack()`). Back fires the watcher's `cancel`, cancelable only after
user input; otherwise `close` follows (Back is handled there only, not
twice) and a new watcher is made at once, since Android hands the page
only the keyup of an Escape, never its keydown.
Chrome's back button skips an entry the page was on when it added the
next one without user input (Escape is none), so the entry is added
only after a key or tap (`histActivated`) and after a Back the page
goes `history.forward()` onto it again; `?keylog` (kept for later
starts, `?nokeylog` ends it) lists Back events, and Back acts as Esc (`backPressed()`, skipped
right after an Escape keydown, closes the Files panel); leaving is
F1 -> "Quit Draftling" (`quitApp()`).
`?keylog` lists the last key / input events over the
screen. `src/http_client_web.c` is
`esp_http_client` over one synchronous `XMLHttpRequest` per request
(the sync task is a worker), so Git servers must allow the page with
CORS headers (Draftbox does). The page's Files panel (F9) runs its
requests on the LVGL loop (`src/files_web.c`, `WEB_EV_FILES`): list,
download a document or a ZIP (documents and `.epub` books only, never
`git.cfg`), upload into a project (refused while the document is open with
unsaved changes, or while a book is open at all; reloaded through
`editor_ui_files_changed()` /
`editor_reload_path()` otherwise), create a project. F11 is full
screen with `navigator.keyboard.lock()` where available. The help page
(F10) lists these in a "Web browser" section (`build_help_text()`,
gated on the derived `DRAFTLING_WEB_PAGE`); keep it in step with
`client.js`. When the
editor or the Git client starts using a new ESP-IDF / FreeRTOS call or
component API, or a font / input-method / git_sync source or data file
is added, add it as for the Linux program (the shared stand-ins cover
both) and to `web_client/client.mk`, and check that `make` in
`web_client/` still builds. The build output (`build/`, `dist/`) is not
committed.

## Repository Layout

Paths below are relative to `firmware/` (see the note at the top of
this document).

```
CMakeLists.txt              Top-level CMake project file
CMakePresets.json           Per-board build presets (idf.py --preset <board>)
partitions.csv              Custom partition table (16 MB flash, single
                            "factory" app) -- used by every board except
                            the ones below
partitions_8mb.csv          8 MB-flash variant (Elecrow CrowPanel 5.79",
                            MicroJournal Rev.6 N8R2)
partitions_4mb.csv          4 MB-flash variant (Elecrow CrowPanel 5.0",
                            Guition JC4827W543C)
partitions_xteink_x4_pro.csv Dual-OTA layout (otadata + ota_0/ota_1) so
                            the Xteink X4 Pro can be re-flashed with the
                            stock or Crosspoint firmware afterwards
partitions_xteink_x4_classic.csv  Same dual-OTA layout for the Xteink
                            X4 Classic (X4 v2)
partitions_seeed_reterminal_sticky.csv  Same dual-OTA layout for the
                            Seeed reTerminal Sticky (32 MB flash)
partitions_microjournal_rev7.csv  Dual-OTA layout for the MicroJournal
                            Rev.7 (nvs kept at 0x9000 / 0x6000 as in
                            partitions.csv, otadata at 0xf000, ota_0 at
                            0x20000), for firmware updates from the SD
                            card
partitions_storage_{4,8,16}mb.csv  factory app + "storage" data/fat
                            partition for CONFIG_DRAFTLING_STORAGE_FLASH
                            (documents in internal flash, see
                            components/sd_card/)
sdkconfig.defaults.storage_flash_{4,8,16}mb  Turn on flash document
                            storage and select the matching table;
                            appended to a preset's SDKCONFIG_DEFAULTS
sdkconfig.defaults          Common Kconfig defaults for all targets
sdkconfig.defaults.esp32s3  ESP32-S3-specific defaults (PSRAM, WiFi)
sdkconfig.defaults.esp32c5  ESP32-C5-specific defaults (quad PSRAM, WiFi)
sdkconfig.defaults.bluetooth  BLE keyboard host (Bluedroid) defaults, in
                            every preset except boards without Bluetooth
                            (MicroJournal Rev 5); .bluetooth.esp32s3 /
                            .bluetooth.esp32c5 add the target-specific
                            options (ESP-IDF loads <file>.<target> right
                            after each defaults file)
sdkconfig.defaults.<board>  Per-board target + hardware-model defaults, one
                            per CMakePresets.json preset (e.g.
                            sdkconfig.defaults.waveshare_rlcd42)
sdkconfig.defaults.lang_<pack>  Language-pack defaults (jkv,
                            chinese, indic; all, Linux and web only),
                            appended by
                            idf.py --lang-pack
sdkconfig.defaults.feature_<name>  Feature-pack defaults (neo),
                            appended by idf.py --feature-pack
idf_ext.py                  idf.py extension: --lang-pack option /
                            DRAFTLING_LANG_PACK variable (see
                            "Language packs") and --feature-pack /
                            DRAFTLING_FEATURE_PACKS (see "Feature
                            packs")
main/                       Application entry point and hardware config
  main.cpp                  app_main(): initializes all subsystems
  app_config.h              Display macros; includes the active board header
  board.h                   Hooks of the board files (board_ops) and the
                            helpers they share (board_common.cpp)
  boards/                   Per-board pin definitions (one .h file per board)
                            and board-specific code (<board>.cpp, only
                            for boards that need any)
  Kconfig.projbuild         Menuconfig: hardware model, display size, rotation
  idf_component.yml         IDF component manifest (pins lvgl 9.6.0~1)
  CMakeLists.txt            Registers main as an IDF component
components/                 Reusable IDF components
  battery/                  Battery monitor: ADC divider, fuel gauges
                            (BQ27220, CW2017), PMICs (AXP2101, M5PM1),
                            INA226
  ble_keyboard/             BLE HID keyboard host (Bluedroid)
  display/                  Display backends (RLCD, e-paper, SPI / QSPI /
                            RGB / MIPI-DSI color LCDs) and the LVGL port
  editor/                   Gap-buffer text editor, Markdown / Fountain
                            parsers, Markdown / Fountain / plain-text /
                            NEO format hooks, LVGL UI, EPUB reader
                            (epub.cpp), NEO libraries (neo_*.cpp)
  fonts/                    Custom LVGL bitmap fonts (Greybeard, Hack,
                            Vietnamese subsets, CJK pixel-font driver,
                            Tamil cluster-glyph driver, Devanagari /
                            Bengali / Telugu glyph driver + HarfBuzz
                            shaping)
  git_sync/                 Native Git client (smart HTTP) + local history
  harfbuzz/                 HarfBuzz 15.0.0 text shaper (vendored, only
                            the files the HB_TINY build uses), for
                            Devanagari, Bengali and Telugu
  io_expander/              CH422G (Waveshare Touch-LCD-7), Waveshare
                            IO EXTENSION (Touch-LCD-7B), M5IOE1
                            (M5Stack PaperMono) and PCA9557 (Elecrow
                            CrowPanel 5.0") I2C IO-expander drivers
  ime/                      Input methods: Vietnamese Telex, Korean
                            Hangul, Japanese kana-kanji, Chinese pinyin,
                            Tamil 99 / Typewriter / Taravinyas, Bengali
                            National (Jatiya) vowel forming
  kb_layout/                Keyboard layout translation (US/UA/DE/FR/HE/
                            VI/KO/JA/ZH/TA/HI/MR/NE/BN) and language-pack
                            Kconfig
  kermit/                   Kermit file server on the serial console
                            ("Sync via browser")
  fastepd/                  FastEPD (vendored) for the shift-register
                            e-paper panels (LilyGO T5 4.7" S3, H752)
  fw_update/                Firmware update from an image file on the
                            SD card or from the web flasher over WiFi
                            (OTA slots) + the Draftling app description
                            in every image
  power/                    TCA9554-latched battery rail + PWR-button driver
  sd_card/                  SD card (SDMMC 1-bit or SPI) and internal-
                            flash document storage, file operations
  standby/                  Deep-sleep / standby inactivity timer
  matrix_kbd/               Keyboard matrix on GPIO pins (MicroJournal
                            Rev.6, Rev.8)
  tab5_kbd/                 M5Stack Tab5 attachable keyboard (I2C + INT)
  touchscreen/              Touch controllers (GT911 / GT1151, FT6336U /
                            FT5446, ST77922, ...) as an LVGL input device
  wifi_manager/             WiFi STA connection manager (+ the access
                            point of the web file server)
  wifi_file_server/         Web file server: browser file manager over
                            WiFi, password-protected
  usb_kbd/                  USB HID keyboard host (boot protocol)
  usb_msc/                  "SD card via USB": the card as a USB mass-
                            storage device (TinyUSB)
```

## Component Details

### main/

The application entry point. `app_main()` in `main.cpp` initializes every
subsystem in order: NVS flash, display hardware, LVGL, battery monitor,
editor UI, SD card, BLE keyboard, WiFi manager, Git sync, and standby
timer. It also registers an auto-save callback (`pre_sleep_autosave()`,
run from every board's pre-sleep hook) that persists every open document
before entering deep sleep through `editor_ui_save_all_docs()` (also
used by the Linux / web / demo pre-sleep hooks and before every
`esp_restart()` of the editor: restart to apply settings, factory
reset, and SD card via USB, whose end restarts): a titled document is
saved to its file, an untitled one with text under a new
`draft_NNN.<ext>` name in the last project (`generate_default_name()`;
deep sleep and restarts are reboots, nothing else would keep it), and
every sidecar is written. A user-initiated sleep that chose "Sleep
without saving" first calls `editor_discard_all_changes()`, so this
callback has nothing to save; an automatic
(inactivity-timeout) sleep never discards. It also calls
`editor_ui_save_session()`, which stores the path of a book the
focused pane shows (NVS `editor` / `lastbook`, erased otherwise); the
first `editor_ui_show_file_browser()` after a start reads and erases
it (`resume_book_once()`, skipped while a start-up dialog is up) and
reopens the book through `open_path_in_editor()`, at the position in
its sidecar.

With `CONFIG_PM_ENABLE=y` (every target but the ESP32-P4), `app_main()`
calls `esp_pm_configure()` right after NVS init for dynamic frequency
scaling: max `CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ`, min
`CONFIG_DRAFTLING_CPU_MIN_FREQ_MHZ` (derived): 80 MHz, not the 40 MHz
crystal, so the clocks under SPI / I2C / LEDC / SDMMC stay the same; 160
MHz on the ESP32-S31, whose memory bus, which the RGB panel reads the
picture over, slows down below that. The Bluetooth controller switches
its radio off between connection events (`sdkconfig.defaults.bluetooth.
<target>`: modem sleep on the ESP32-S3, `BT_LE_SLEEP_ENABLE` on the C5 /
C61, `BT_CTRL_SLEEP_ENABLE` on the S31, which otherwise holds the CPU at
full speed), timed by the main crystal. On a LOLIN S3 Pro with an
e-paper panel this took the idle current with a keyboard connected from
65 to 50 mA.

`DRAFTLING_LIGHT_SLEEP` (derived; the battery boards with e-paper or the
reflective LCD and Bluetooth, the OnePage Reader included) adds automatic
light sleep, 50 -> 31-33 mA on the same board. It selects the ESP-IDF
options it needs (tickless idle, main crystal on during sleep, ...), and
`light_sleep_start()` turns it on at the end of `app_main()`. What keeps
the chip awake: a computer on the USB port
(`CONFIG_USJ_NO_AUTO_LS_ON_CONNECTION`), TinyUSB (`usb_keep_awake()` in
`usb_msc.cpp` / `kermit_port.c`), WiFi, and `KeepAwake`
(`components/display/keep_awake.h`): a PWM front-light that is on
(`bl_ledc.h`) and a panel the chip scans itself (epdiy, FastEPD).
ESP-IDF's SPI, I2C and SDMMC drivers hold locks of their own; code that
drives a peripheral without one must use `KeepAwake`. What it needs:
- No short periodic timers: LVGL's tick comes from `esp_timer_get_time()`,
  a key wakes the LVGL task (`draftling_lvgl_port_wake()`, the hook makes
  the key drain timer due), and the key-repeat timer pauses. A woken LVGL
  task still sleeps `LVGL_TASK_MIN_DELAY_MS` per pass: with keys arriving
  faster than they are drawn it never blocked, and the task watchdog
  fired.
- Board buttons are polled by one timer, `btn_poll_start()`
  (`board_common.cpp`): every 60 ms, and every `BTN_POLL_PERIOD_MS` (30)
  while one is pressed, which is what sample and hold counts mean.
- `light_sleep_keep_pins()` keeps every pin but the flash's and the
  PSRAM's as it is; ESP-IDF would isolate them all during sleep.
- The USB pads are off in sleep, so a computer plugged in later does not
  see the device until a button press keeps it awake for 10 s
  (`light_sleep_pause_for_usb()`, `DRAFTLING_NATIVE_USB_PORT` boards).
- `standby.cpp` turns light sleep off and clears its wake sources before
  deep sleep: the timer left armed would wake the chip at once.

The connection interval decides the saving, as every event wakes the
chip, and the ESP32-S3's controller keeps the radio on when the gap is
7.5 ms or less. Keyboards ask for 7.5 to 11.25 ms, so `conn_interval.c`
(`components/ble_keyboard`, compiled into the `bt` library and linked
with `-Wl,--wrap`) raises every interval Bluedroid sets to 15 ms, on
every board, and scales the slave latency down with it. Idle current of
the LOLIN S3 Pro with light sleep: 31-33 mA with three keyboards; without
the longer interval 39 mA at 11.25 ms and over 60 mA at 7.5 and 8.75 ms.

`app_config.h` defines display-dimension and scale macros from Kconfig
symbols and then delegates all board-specific pin constants to a thin
per-board header included from `main/boards/`. Each file in `main/boards/`
(e.g. `waveshare_rlcd42.h`, `m5stack_papers3.h`) defines exactly one board:
`BOARD_NAME`, SPI pins (MOSI, SCK, DC, CS, RST, TE), SD card pins
(CLK, CMD, D0 for SDMMC, or MOSI/MISO/SCK/CS for SPI), I2C pins, the
battery ADC pin, and the deep-sleep wakeup GPIO. The M5Stack PaperS3
header omits panel data-bus / control-line pins because the `vroland/epdiy`
driver configures them internally from the in-tree PaperS3 board definition
(`components/display/epd_board_papers3.c`).

**Board-specific code** is in `main/boards/<board>.cpp`, never in
`main.cpp`. Each such file defines `board_ops` (`board_ops_t` in
`main/board.h`), the hooks `app_main()` calls at fixed points, in this
order: `early_init` (first thing, before NVS), `power_on` (settings
loaded, before the shared I2C bus), `i2c_ready` (the shared bus
exists), `before_display` / `after_display` (around `display_init()`),
`battery_init` (instead of the `DRAFTLING_BATTERY_*` choice),
`before_sd` / `after_sd`, `radio_init`, `keyboard_init`,
`usb_host_start`, `touch_config` (the filled-in `touchscreen_config_t`,
before `touchscreen_init()`), `pre_sleep` (NULL =
`pre_sleep_autosave()`; a board's own hook calls that first),
`buttons_init`, `wakeup_short_press`; `own_wakeup_button` turns off
main.cpp's wake-button poller. A hook left NULL does nothing. The
initializers must follow the order of the struct. `main/CMakeLists.txt`
picks the file by model; boards that need no code get
`boards/default.cpp`. Families share a second file
(`lilygo_t5_radios.cpp`, `xteink_x4_common.cpp`) or one file
(`freenove_fnk0104.cpp`,
`draftek_exp.cpp`). `board_common.cpp` has the helpers:
`pre_sleep_autosave()`, `inject_key()`, `btn_update()`,
`btn_poll_start()`, `btn_keys_poll()`, `board_power_button_sleep()`. Drivers and choices
several boards can share stay in main.cpp behind derived feature flags.

### components/battery/

Two backends:

* **ADC + resistive divider** (`battery_init(gpio, en, divider)`):
  reads the cell voltage through a configurable ADC pin and applies
  exponential moving average smoothing over 8 samples. Voltage maps
  to percentage as >=4.10 V = 100 %, >=3.95 V = 75 %, >=3.80 V = 50 %,
  >=3.60 V = 25 %, below 3.60 V = 0 %. The M5Stack PaperS3 reads its
  cell through ADC1 on GPIO3 with a 1:2 divider, matching the
  M5Unified Power_Class configuration for that board. When
  `BATT_ADC_PIN < 0`, `battery_init()` is a no-op.
* **TI BQ27220 fuel gauge** over I2C (`battery_init_bq27220(bus)`):
  used on the LilyGO T5 E-Paper S3 Pro / Pro Lite, where the cell is
  routed through a BQ25896 charger + BQ27220YZFR coulomb counter at
  0x55 on the I2C bus shared with epdiy (TPS65185 / PCA9535) and
  GT911. main.cpp creates the bus and passes its handle in. Voltage
  comes from the Voltage register (0x08, mV), and percentage is
  derived from that voltage via the same LiPo discharge LUT used by
  the ADC backend -- the gauge's StateOfCharge register (0x2C) is
  ignored because the factory ships it with default Data Memory and
  its Impedance-Track SoC stays pinned around 50 % even after
  several full discharge/charge cycles. On the T5 the BQ25896 charger
  supplies the charge state; without it, charge state comes from the
  sign of AverageCurrent (0x14, > 10 mA = charging). Note 0x06 is
  Temperature, not a flags register (BatteryStatus is 0x0A); reading
  it as "Flags" once made the charging glyph follow the temperature's
  lowest bit. Also used on the Seeed
  reTerminal Sticky, but on its own dedicated I2C bus (its board file
  creates a second bus for it) rather than a bus shared with epdiy or
  touch -- see `main/boards/seeed_reterminal_sticky.h`. There is no
  I2C charger on that bus (the reTerminal Sticky's BQ25616 charger is
  enabled purely through a GPIO, `CHARGE_EN_PIN`), so charge state
  comes from AverageCurrent. The Sticky's gauge ships with Data
  Memory programmed for its pack (DesignCapacity = FullChargeCapacity
  = 7500), so `CONFIG_DRAFTLING_BATTERY_BQ27220_GAUGE_SOC` makes
  `battery_read_percent()` report its StateOfCharge (0x2C) there.
* **TI INA226 power monitor** over I2C
  (`battery_init_ina226(bus, addr, cells)`): used on the M5Stack
  Tab5. Bus voltage (register 0x02) is divided by the cell count
  to derive per-cell mV. Charge state comes from the signed
  shunt-voltage register (0x01): positive shunt voltage means
  current is flowing into the pack (the Tab5 wires the shunt so
  the IP2326 charger pushes positive current into the cell). See
  `docs/tab5-esp-hosted.md` for the CHG_EN enable path.
* **CellWise CW2017 fuel gauge** over I2C
  (`battery_init_cw2017(bus)`): used on the Xteink X4 Pro and X4
  Classic, at 0x63 on the I2C bus (shared with GT911 touch on the X4
  Pro). Unlike BQ27220, the CW2017's
  SOC register (0x04) reports a direct integer percentage -- no
  voltage-to-percent LUT needed -- but only once a matching 80-byte
  "BATINFO" battery profile is resident; `battery_init_cw2017()`
  verifies (or uploads, on first boot) that profile before returning.
  Register map, reset sequence and the profile bytes were recovered
  from the X4 Pro OEM firmware by the FreeInk SDK
  (github.com/Free-Ink/freeink-sdk). There is no charger IC on this
  board's I2C bus and the CW2017 has no current register, so
  `battery_read_charging()` always returns -1 (unknown) for this
  backend.
* **X-Powers AXP2101 PMIC** over I2C (`battery_init_axp2101(bus)`):
  used on the Waveshare ESP32-S3-ePaper-3.97, at 0x34. Unlike the
  CW2017, this chip has a real integrated charger, so
  `battery_read_charging()` reads STATUS2 (register 0x01, bits
  [7:5]: 0=standby, 1=charging, 2=discharging) instead of always
  returning -1. Voltage comes from the ADC result at registers
  0x34/0x35 (13-bit, 1 mV/LSB, direct millivolts); percentage comes
  from register 0xA4 as a direct integer 0-100, like the CW2017's SOC
  register but without needing a profile upload -- just three enable
  bits set once at init (battery detection 0x68 bit 0, battery-
  voltage ADC 0x30 bit 0, fuel gauge 0xA2 bit 0). This same chip also
  switches the e-paper panel's own analog supply rail through its
  ALDO3 LDO output; a separate entry point,
  `battery_axp2101_enable_display_rail(bus)`, brings up just that
  rail (3300 mV) and is called by the display backend
  (`display_ws_epd397.cpp`) via `display_set_shared_i2c_bus()` --
  before `display_init()` sends anything over SPI and before
  `battery_init_axp2101()` runs later in the normal boot sequence.
  Both entry points share one cached I2C device handle so the chip is
  only ever added to the bus once, regardless of call order.
* **M5Stack M5PM1 power-management chip** over I2C
  (`battery_init_m5pm1(bus)`): used on the M5Stack PaperMono, at
  0x6E. The chip keeps its registers across ESP32 resets and may sit
  in I2C idle sleep, so init first wakes it with an address probe,
  then disables its I2C idle sleep (register 0x09) and watchdog
  (0x0A) and sets the rail/charging bits in PWR_CFG (0x06) -- the same
  writes as M5GFX's board_M5PaperMono bring-up. main.cpp therefore
  calls it early, before `display_init()`, and the normal battery-init
  call later is a no-op. Voltage comes from VBAT (0x22/0x23, 12-bit
  mV); there is no fuel gauge, so the percentage uses the LiPo LUT.
  `battery_read_charging()` reports 1 while PWR_SRC (0x04) says USB
  (5VIN) powers the board. The chip's GPIO3 doubles as PWM0, which
  drives the PaperMono front-light:
  `battery_m5pm1_set_frontlight(percent)`, called by that board's
  display backend from `display_set_backlight()`. PWR_CFG bit 4 is
  the red leg of the PaperMono's RGB status LED (green / blue are
  M5IOE1 PYG8 / PYG9, also its PWM2 / PWM1); the chip and the
  expander keep their state across resets, and the stock firmware
  leaves the LED lit, so boot and the pre-sleep hook switch all three
  legs (and the expander's PWM) off.
  `battery_m5pm1_prepare_sleep()` also clears the Grove 5 V boost
  (bit 3); LDO / DCDC / charging stay on.
* **External reader** (`battery_init_external(read_mv)`): the board
  supplies a function returning the cell voltage in mV (<= 0: no
  reading); used on the Waveshare ESP32-S3-Touch-LCD-7B, whose cell
  reaches the IO EXTENSION expander's 10-bit ADC through a 1:3
  divider (`ws7b_battery_mv()` in its board file). Smoothed with the same
  8-sample EMA, percentage from the LiPo LUT, charging state unknown.

When no backend has been initialized, `battery_read_percent()`
returns -1 and the editor UI hides the battery indicator.
The INA226 backend also returns -1 when the per-cell BUS voltage
drops below ~2.8 V, which is interpreted as "no battery attached"
(otherwise the floating cell rail would be misread as ~14-18 % via
the Li-ion discharge curve).
Similarly `battery_read_charging()` returns -1 on backends that
cannot detect charge state (the GPIO-ADC backend), so the UI auto-
hides the `+` charging glyph on those boards.

Public API: `battery_init()`, `battery_init_bq27220()`,
`battery_init_ina226()`, `battery_init_cw2017()`,
`battery_init_axp2101()`, `battery_axp2101_enable_display_rail()`,
`battery_init_m5pm1()`, `battery_m5pm1_set_frontlight()`,
`battery_init_external()`, `battery_read_mv()`, `battery_read_percent()`, `battery_read_charging()`.

### components/ble_keyboard/

BLE HID keyboard host built on ESP-IDF Bluedroid. Handles device scanning,
pairing with passkey authentication, connection/disconnection callbacks,
and keyboard event dispatching. Each key event carries the HID keycode,
ASCII character, modifier flags, and pressed/released state.

Public API: `ble_keyboard_init()`, `ble_keyboard_start_scan()`,
`ble_keyboard_is_connected()`, `ble_keyboard_set_callback()`,
`ble_keyboard_forget_all()`, `ble_keyboard_get_device_addr()`, and
several other callback registration
functions.

With a wired keyboard present at boot main.cpp calls
`ble_keyboard_init_idle()` instead of `ble_keyboard_init()`: only the
bond list is loaded, the BT controller and Bluedroid stay off
(`s_deferred`, component disabled), and the first
`ble_keyboard_enable()` (the USB keyboard unplugged, or "Scan for
keyboard") starts them on a task of its own (`ble_bring_up_task()`;
a failure is reported in the status text instead of aborting). A
`ble_keyboard_forget_all()` meanwhile removes Bluedroid's own bonds once
the stack is up. On a hosted controller (Tab5) it is still init +
disable.

(Re)connection is scan-driven: the host scans continuously and connects
to the first advertiser that is either bonded (by Draftling's own NVS
list or by Bluedroid's bond list, any advertisement type -- directed
advertising carries no HID data) or a new HID keyboard. There are no
blocking direct connects to individual bonded addresses: each one costs
`CONFIG_BLE_ESTABLISH_LINK_CONNECTION_TIMEOUT` (30 s) when that keyboard
is off. `esp_hidh_dev_open()` blocks through connect, service discovery
and pairing (including the user typing the passkey), so its watchdog
measures time without progress: `open_watchdog_progress()` re-arms it on
every security milestone, and a late but successful open is kept.

Encryption is requested as soon as the link is up: for a bonded keyboard
with `ESP_BLE_SEC_ENCRYPT`, which resumes the stored key, for a new one
with `ESP_BLE_SEC_ENCRYPT_MITM`. Do not use `_MITM` on a bonded one: a
keyboard paired without a passkey has an unauthenticated key, so
Bluedroid would start a new pairing on every reconnect, which some
keyboards reject. Without a stored key `_ENCRYPT` pairs as well.

`hid_discovery.c` works around ESP-IDF's BLE HID host
(`esp_hid/src/ble_hidh.c`, `read_device_services()`), which reads into
arrays of 10 services, 20 characteristics and 20 descriptors but takes
Bluedroid's count, the total number of matches, as the number of entries
filled in: it read past the arrays and never saw the HID service of a
keyboard with more services before it (the ZSA Wireless Voyager has 12,
HID last). The component's `CMakeLists.txt` compiles the file into the
`esp_hid` library and redirects that library's three
`esp_ble_gattc_get_*` calls to it with compile definitions, so the SDK
is not edited and other GATT clients are not affected. The wrappers
bound the counts and, when the service list overflows, look up HID,
battery, device information and generic access by UUID, in that order;
characteristics past the 20th of a service are still ignored. The same
way `esp_ble_gattc_write_char_descr()` is redirected to send Write
Requests: `ble_hidh.c` subscribes with Write Commands, which a keyboard
may ignore for a CCC descriptor without telling, while Bluedroid
reports success (issue #166). After an
ESP-IDF update check that `ble_hidh.c` still makes these calls that way,
or drop the file once ESP-IDF handles it. Host test:
`test/discovery/run.sh` (stand-in GATT cache, ASan / UBSan); run it
after changing hid_discovery.c.

`ble_keyboard_forget_all()` erases every stored keyboard bond (both from
the Bluedroid stack and from NVS), disconnects any currently-connected
keyboard, resets the reconnection state machine, and immediately starts a
fresh scan. After the call the device behaves as if it has never paired
with any keyboard. It can be triggered in three ways: a 2-second hold of
the wakeup / boot button (all boards that define `WAKEUP_GPIO_NUM`), a
2-second hold of the side key on the LilyGO T5 E-Paper S3 Pro H752
(GPIO48), or the "Forget KB" touch button on the BLE-prompt screen
(boards with `CONFIG_DRAFTLING_TOUCHSCREEN`).

### components/display/

Per-board display backends behind a single C API:

- **display_rlcd.cpp** -- Waveshare ESP32-S3-RLCD-4.2 reflective LCD
  over SPI. Also the MicroJournal Rev.8's Osptek YDP420H001-V3 module
  (`CONFIG_DRAFTLING_RLCD_PANEL_YDP420`): same RAM layout and window,
  the supplier's voltage / timing sequence from the upstream
  `ST7305_4p2_BW_DisplayDriver` (`RLCD_TYPE` 2), ending with
  inversion on so ink stays a clear bit. The Rev.8's older "type 1"
  module (`CONFIG_DRAFTLING_RLCD_REV8_TYPE1`, compiled in next to the
  YDP420 on the Rev.8; the panels are write-only, so no detection:
  `display_init()` drives type 1 when `display_type_get()` is 1, the
  YDP420 when it is 2, see `display_type.cpp` below; `RLCD_T1` /
  `RLCD_T2` and the runtime `s_t1` pick the code paths) uses
  upstream's `RLCD_TYPE` 1 sequence and RAM:
  150 bytes x 200 rows, window 0x05..0x36 x 0x00..0xC7, row r =
  landscape columns 2r / 2r + 1, two 4-bit groups per byte for two
  landscape rows counted from the bottom: 2 bits per pixel, a group
  being the column pair, its bits alternating between the two columns
  as in the type 2 layout (`T1_X0_MASK` 0xA: the left column's bits).
  Upstream fills a group for one pixel, so a column pair shares a dot,
  which smeared small text on hardware; giving each column a
  neighbouring bit pair (0xC / 0x3) still blurred, in either order.
  The driver keeps a 1-bpp frame (`s_disp_buf`, row-major) and
  `display_flush()` packs it into `s_panel_buf`. A type-2 frame on
  a type-1 panel lands in the middle half of its column window,
  squeezed to half height (seen on hardware).
  Both layouts render in LVGL PARTIAL mode with a 5 ms LVGL task
  sleep floor (`lvgl_port.cpp`, `DRAFTLING_DISPLAY_RLCD`; it was FULL
  mode and 50 ms, which delayed the editor's 20 ms key timer). The
  2x4-pixel layout takes each tile through `display_push_rgb565()`:
  `rlcd_rgb565.h` (`rlcd_blit_rgb565()`, clipped to the panel) writes
  it straight into the packed RAM image; the type 1 module declines it
  at run time (`s_t1`) and takes the per-pixel `display_set_pixel()`
  path. `s_dirty` is set when a pixel changes (and by clear, invert
  and the refresh calls), and `display_flush()` (on the last tile)
  sends the whole frame only then, keeping the flag when the transfer
  fails. Typing in a long paragraph would still redraw the whole
  paragraph, since the editor rebuilds the cursor line's label and
  LVGL invalidates all of it: `RowClipGuard` in `editor_ui.cpp`
  (`DRAFTLING_ROW_CLIP`: every PARTIAL-mode display, i.e. RLCD,
  e-paper and color; typed text, Backspace, Delete without a
  selection) compares the label's display text and styling before
  and after the key (`pane_t::cur_slot` is the cursor line's slot) and
  cuts the areas invalidated during that key inside the label's box
  (with its extra draw size) to the rows from the first changed
  character, less one row for a word moving back up, down to the row
  where the wrap lines up again: `row_clip_resync_row()` breaks the
  old and new display text into rows side by side with
  `lv_text_get_next_line()` (the label's own row breaking, as
  Home / End rely on) and finds the first row past the last changed
  character (the common suffix of text and styling) that starts at
  the same character as before; it and every row after it keep their
  pixels (the cursor bar, before and after, is always kept in). It
  gives up when the cursor line, scroll, bars, line type or base
  direction changed, and drops only the bottom cut when the label's
  content box moved. Host test: `test/rlcd/run.sh` (the blit against the scalar
  mapping, ASan / UBSan); `test/rlcd/render_bench.cpp` compares FULL
  and PARTIAL frames with real LVGL (see `docs/rlcd-performance.md`).
- **display_epdiy.cpp** -- E-paper backend for the M5Stack PaperS3
  ED047TC1 panel and the LilyGO T5 E-Paper S3 Pro / Pro Lite
  ED047TC2 panel, both driven by the `vroland/epdiy` managed
  component. epdiy keeps a 4-bpp grayscale framebuffer (one
  nibble per panel pixel, ~253 KB at 960x540) in PSRAM; the LVGL
  port pushes RGB565 pixels straight into it through the optional
  `display_push_rgb565()` fast path, one LVGL pixel per panel pixel
  (1:1; the former 2x framebuffer upscale has been removed -- these
  high-density boards render the larger Hack font instead, see
  `CONFIG_DRAFTLING_DISPLAY_HIDPI`). The backend
  accumulates a dirty bounding box across pushes and, on
  `display_flush()`, powers on the EPD rail and runs an
  `epd_hl_update_area()` partial refresh over the bbox using the
  single-pulse `EPD_MODE_FAST` waveform (one visible flash,
  ~80-150 ms); every `CONFIG_DRAFTLING_EPD_FULL_REFRESH_INTERVAL`
  partials (or whenever the dirty area covers most of the screen,
  or after `display_clear()` / `display_full_refresh()`) the next
  refresh is promoted to a full-screen `MODE_GC16` flashing
  update to clear ghosting. The LilyGO T5 path selects epdiy's
  built-in `epd_board_v7`; the PaperS3 path selects the in-tree
  `epd_board_papers3` defined in `epd_board_papers3.c`, which
  drives EPD_EN (GPIO 45) and BST_EN (GPIO 46) directly (no
  TPS65185 / PCA9555 expander) and uses the LCD peripheral for
  STH/CKH/STV/CKV/XLE/D0-D7. Grayscale UI is still TODO.
- **lvgl_port.cpp** -- creates the LVGL display object, sets up a
  flush callback that first tries `display_push_rgb565()` (used by
  the epdiy and AXS15231B backends) and otherwise converts LVGL's
  RGB565 output to the backend's 1-bpp pixel format via
  `display_set_pixel()`, and runs the LVGL tick/task timer. Thread
  safety is provided by a mutex exposed as `lvgl_port_lock()` /
  `lvgl_port_unlock()`. `flush_cb` software-rotates each tile
  (`rotate_tile_rgb565()` + `map_area_to_physical()`) for a 90/180/270
  rotation -- the backends only ever see physical panel coordinates.
  Its rotation sense is the mirror of LVGL's own
  `lv_display_rotate_area/point()`, so `lv_display_set_rotation()` is
  fed the mirrored quarter turn via `lvgl_rotation_for_port_deg()` --
  see the "Display orientation" section for why that keeps touch input
  aligned.
- **display_rgb.cpp** -- parallel RGB565 backend for the ESP32-S3 LCD
  RGB peripheral (`esp_lcd_new_rgb_panel`), selected by
  `CONFIG_DRAFTLING_DISPLAY_RGB`. Shared by the Sunton ESP32-8048S070C
  / ESP32-8048S043C (direct-GPIO backlight via LEDC PWM, no LCD reset
  line) and the Waveshare ESP32-S3-Touch-LCD-7
  (`CONFIG_DRAFTLING_HAS_CH422G`: backlight and LCD reset instead
  routed through a CH422G I2C IO-expander -- see
  `components/io_expander/`), the Elecrow CrowPanel ESP32 HMI 5.0"
  (`CONFIG_DRAFTLING_RGB_BOARD_CROWPANEL_50`: PCLK is GPIO0, the BOOT
  button net; `display_deep_sleep_prepare()` deletes the panel and
  latches the backlight off, and `display_init()` calls
  `gpio_deep_sleep_hold_dis()` because the digital-pad autohold
  survives the wake reset and would freeze the sync / data pads),
  the Waveshare ESP32-S3-LCD-3.16
  (`CONFIG_DRAFTLING_RGB_PANEL_ST7701`: an ST7701 controller that is
  first configured over a bit-banged 3-wire SPI bus -- CS=GPIO0 (BOOT),
  SCK=GPIO2, SDA=GPIO1, which are the SDMMC CMD / CLK lines -- inside
  `display_init()`, after which the pins are released; direct-GPIO
  reset, active-low LEDC backlight that is latched off for deep
  sleep) and the VIEWE UEDX80480043E-WB
  (`CONFIG_DRAFTLING_RGB_BOARD_UEDX80480043`: the Sunton 8048S043C
  pin map with the timings of VIEWE's ESP-IDF BSP, 16 MHz; panel
  stopped and backlight latched off for deep sleep, like the
  CrowPanel 5.0"). Each board selects its own pin/timing
  branch and data-line order at build time; keeps its own RGB565
  framebuffer in PSRAM with the same dirty-bbox
  `display_push_rgb565()` / `display_flush()` pattern as the epdiy
  backend.
- **display_ili9341.cpp** -- shared 4-wire SPI backend for the
  ILI9341 (Freenove FNK0104A/B, MicroJournal Rev 5.0), ST7796
  (Freenove FNK0104S), ST7365 (Viewe UEED035HV) and ST7789
  (NiceMCU-C5E-DEV_2.8IPS, MicroJournal Rev 5.1) color LCDs, selected
  by `CONFIG_DRAFTLING_DISPLAY_ILI9341` / `_ST7796` / `_ST7365` /
  `_ST7789`, which pick the controller's init sequence. With
  `CONFIG_DRAFTLING_DISPLAY_SPI_TFT_AUTODETECT` (MicroJournal Rev 5,
  one build for 5.0 and 5.1) both the ILI9341 and the ST7789 sequences
  are compiled in and `probe_controller()` picks one at boot, like the
  Xteink probe: before the SPI bus is set up it bit-bangs RDDID
  (0x04; ST7789 answers 85 85 52) and RDID4 (0xD3, also through the
  undocumented 0xD9 index register; ILI9341 answers 00 93 41), samples
  both MISO and MOSI, and searches the bit stream at every offset
  because the dummy cycles differ. `display_spi_tft_config_t::
  shared_cs` (the SD card's CS, `LCD_SHARED_BUS_CS_PIN` in the board
  header) is held high so the card cannot drive MISO. No answer means
  ILI9341; `display_controller_name()` reports the result. The ST7789 has
  two init sequences: Adafruit_ST7789's (NiceMCU: inversion on,
  landscape MADCTL `0xA0`, RGB order) by default, and TFT_eSPI's with
  `CONFIG_DRAFTLING_ST7789_INIT_TFT_ESPI` (MicroJournal Rev 5, as in
  the upstream Micro Journal `rev_5_st7789` build: inversion off,
  landscape MADCTL `0x68` = MX | MV | BGR). With
  `CONFIG_DRAFTLING_LCD_BUS_PARLIO` (NiceMCU, ESP32-C5)
  the panel IO is created on the PARLIO peripheral in 1-bit SPI mode
  (`esp_lcd_new_panel_io_parl()`: data line 0 = MOSI, the "valid"
  signal = CS) instead of a GP-SPI host. That panel IO's `tx_param()`
  always sends a command byte (it has no `-1` = "parameters only"
  case, unlike the SPI one), so `send_cmd_data()` sends a command and
  its parameters in one call there -- separate calls sent the
  parameters after a bogus 0xFF command, and MADCTL / CASET / RASET
  never took effect (portrait, smeared image on hardware). Parameters
  are copied to RAM first (the init tables are const data in flash).
  A flush is byte-swapped from the PSRAM framebuffer into two 4 KB
  internal-RAM bounce buffers and sent piece by piece (RAMWR, then
  RAMWRC 0x3C); there is no PSRAM scratch buffer on this bus. DMA'ing
  the whole dirty rectangle from PSRAM starved the MicroSD card's SPI
  DMA: SD writes overlapping a screen update (Format SD card, with its
  busy pop-up being drawn) broke off and wedged the card until a power
  cycle (reproduced and fixed on hardware with a concurrent SD / full
  refresh stress test). The file holds no board pins:
  main.cpp fills a `display_spi_tft_config_t` from the board header's
  `LCD_*` macros (MOSI, MISO, SCK, CS, DC, RST, BL, IM0, IM1, SPI
  clock, backlight PWM frequency; -1 for an unwired pin) and passes it
  to `display_spi_tft_config()` before `display_init()`. A wired RST
  gets a hardware reset pulse before the init sequence, wired IM
  straps are driven HIGH before it, and `bl = -1` disables backlight
  control. One shared
  `display_flush()` path byte-swaps the whole dirty rectangle
  into a PSRAM scratch buffer and sends it with a single
  `esp_lcd_panel_io_tx_color()` call -- refilling the scratch buffer
  row-by-row across multiple queued `tx_color()` calls previously
  raced with the async DMA hardware, corrupting the lower portion of
  the screen once the transaction queue filled up.
- **display_st77922.cpp** -- QSPI backend for the Freenove FNK0104N's
  3.5" 320x480 ST77922 panel, gated on `CONFIG_DRAFTLING_DISPLAY_ST77922`.
  A port of Freenove's own Arduino driver onto the raw `spi_master`
  API: register writes are opcode 0x02 + 24-bit address on one lane,
  pixel writes opcode 0x32 + RAMWR / RAMWRC with 4-lane RGB565 data
  (COLMOD 0x01), sent in 8K-pixel chunks from internal DMA memory at
  40 MHz. SWRESET then the vendor init table (the panel's RESET pin is
  tied to CHIP_PU, which a software reset does not toggle). Works in
  the native portrait frame; the LVGL port's 90-degree base rotation
  turns it landscape. Flush windows are widened to 4-column
  boundaries. Logs RDDPM after init as a health check (0x9C = on,
  0xFF = no reply). See the ESP-IDF QUAD-flag bug noted under
  "Supported Hardware".
- **display_nv3041a.cpp** -- QSPI backend for the Guition
  JC4827W543C's 4.3" 480x272 NV3041A panel, gated on
  `CONFIG_DRAFTLING_DISPLAY_NV3041A`. Same framing as Arduino_GFX's
  `Arduino_ESP32QSPI` (used by the vendor demos): register writes are
  opcode 0x02 + 24-bit address on one lane; a flush sends CASET /
  RASET / RAMWR as register writes, then the pixels in 8K-pixel chunks
  with opcode 0x32 + RAMWRC (0x3C) on 4 lanes. SWRESET (no reset
  GPIO), Arduino_GFX's `nv3041a_init_operations[]` byte for byte, then
  INVON and MADCTL 0xC0 once more after the vendor register bank is
  closed (0xFF 0x00), as `Arduino_NV3041A::begin()` does. The table's
  own MADCTL write (inside the 0xFF 0xA5 bank) does not set the
  orientation: without the trailing writes the picture was upside down
  and inverted. The panel has no reset GPIO and keeps its state across
  ESP32 resets, which hid this on warm boots; a test pattern cycling
  MADCTL x INVON / INVOFF confirmed 0xC0 + INVON after cold and warm
  starts. Native landscape, no base rotation.
  Pins come from the board header through `display_nv3041a_config()`
  (`display_nv3041a_config_t`), called by main.cpp before
  `display_init()`. The panel's TE output is wired to GPIO0 (BOOT, the
  wake source) and never enabled; `display_init()` logs the GPIO0
  level. `display_deep_sleep_prepare()` sends DISPOFF + SLPIN and holds
  the backlight LOW; it does not hold the QSPI CS (GPIO45, a strapping
  pin).
- **display_st7586.cpp** -- 4-wire SPI backend for ST7586S grey LCD
  modules (the Draftek experiment #003's JLX384160G-9805-PN), gated on
  `CONFIG_DRAFTLING_DISPLAY_ST7586`. The register sequence, voltages
  and timing are the module manual's: 4-level grey mode (0x38, DDRAM
  interface 0x02), 5 MHz with the clock HIGH 70 % of the period (HIGH
  >= 140 ns, LOW >= 60 ns; raw `spi_master` for `duty_cycle_pos`). Pins,
  Vop (contrast) and bias come from the board header through
  `display_st7586_config()`. One byte per pixel in PSRAM (0 white .. 3
  black); `st7586_gray.h` (no ESP-IDF dependency) turns RGB565 into
  levels and packs three pixels per RAM byte. `display_flush()` sends
  the changed rows at full width (about 0.2 ms a row, 33 ms a screen).
  Inversion is done while packing. `display_deep_sleep_prepare()` puts
  the controller to sleep and holds the backlight LOW.
- **display_spi2hdmi.cpp** -- QSPI backend of the Sipeed SPI2HDMI module
  (an FPGA with a framebuffer and an HDMI output; the Draftek experiment
  #006), gated on `CONFIG_DRAFTLING_DISPLAY_SPI2HDMI`. ILI9341 commands
  in the ST77922's QSPI framing, plus 0x8B (HDMI mode) and 0x88 (zoom),
  from the module's wiki page and Sipeed's MIT drivers. IO3 HIGH while
  RST is released selects QSPI. `MODES[]` are the resolutions, one per
  display type (`DRAFTLING_DISPLAY_RESOLUTIONS`): 640x480, and 1280x720
  with a 640x360 canvas (the module has no 1:1 canvas in 720p);
  `display_spi2hdmi_config()` sets the panel size from the
  type. Every row keeps its own changed columns; windows are at least
  128 pixels wide, since narrow ones overflow the module's input FIFO,
  which then drops the rest of the transfer. The module is write-only:
  `display_init()` measures TE (60 or 30 Hz) and logs a warning when it
  is silent or at the other mode's rate.
- **display_xteink_epd.cpp** -- from-scratch SPI e-paper backend for
  the Xteink X4 Pro and X4 Classic, gated on
  `CONFIG_DRAFTLING_DISPLAY_XTEINK_EPD`. The two boards share the
  controller code and differ only in the DC/RST/BUSY pin set and
  whether the front-light code compiles in -- both switched at build
  time on `CONFIG_DRAFTLING_MODEL_XTEINK_X4_CLASSIC` /
  `CONFIG_DRAFTLING_DISPLAY_HAS_BACKLIGHT`.
  Unlike the other e-paper backends this board carries one of three
  possible panel controllers depending on manufacturing run (SSD1677,
  or one of two UltraChip parts, UC8179 / UC8279); `display_init()`
  bit-bangs a small VER/FLG identification probe over the panel pins
  before the SPI peripheral claims them, then drives whichever
  controller is present through its own register sequence (SSD1677:
  dual-RAM 0x24/0x26 differential refresh; UC8179 / UC8279: KW-mode
  DTM1/DTM2 differential refresh via PARTIAL_IN/PARTIAL_OUT). A 1bpp
  PSRAM framebuffer + dirty-rect tracking and the full-vs-partial
  promotion policy (`CONFIG_DRAFTLING_EPD_FULL_REFRESH_INTERVAL`)
  mirror `display_h752.cpp`. Only the black/white differential path
  is implemented; grayscale / anti-aliasing is out of scope. Register
  sequences, timing and the controller probe are ported from the
  FreeInk SDK (github.com/Free-Ink/freeink-sdk, MIT licensed), which
  reverse-engineered the OEM firmware. Drives a dual-channel (cool/
  warm) front-light LEDC PWM, both channels always driven identically.
- **display_ssd1683.cpp** -- from-scratch dual-controller SPI
  e-paper backend for the Elecrow CrowPanel ESP32-S3 5.79" E-Paper
  HMI Display, gated on `CONFIG_DRAFTLING_DISPLAY_SSD1683`. The
  792x272 panel is built from two SSD1683 driver chips, one per half
  (a "slave" driving columns 0-399 and a "master" driving columns
  392-791, differentiated purely by command set on a shared SPI
  bus, every slave command being the master's command `+0x80`); every
  refresh rewrites each chip's *entire* RAM window (not just the
  dirty rectangle -- narrower windowing was found unreliable on real
  hardware) from a 1-bpp PSRAM framebuffer. The master/slave
  RAM-window addressing math (including the master's inverted
  X-address counting and the seam-alignment special case) originates
  from the community ESPHome driver at
  github.com/samperk1/esphome-crowpanel-579. A single Master
  Activation trigger on this panel can leave an incomplete pixel
  transition regardless of waveform or RAM content; `display_flush()`
  runs both the full and partial refresh paths twice, back-to-back, to
  reliably complete it (matching what pressing Ctrl+R always did).
  The repeat must rewrite the RAM: a bare second trigger on unchanged
  RAM erased the content just drawn. Ruled out on hardware first: a
  large union dirty box, the dual-chip cascade setting (register
  0x21), Old RAM not resynced after a partial refresh, settle time
  (100-2500 ms) and the waveform (factory fast LUT and two custom
  LUTs showed the same symptom). See PR #47 for the full
  investigation. That is the standard method; the fast one, the
  default (`DRAFTLING_EPD_SSD1683_PULSE`, F1 -> Settings -> Display ->
  "Refresh"), is SolarOS's pulse mode (github.com/nilseuropa/solar_os,
  Apache-2.0) with the Fastwave SSD1683 waveform (Apache-2.0, built by
  `pulse_build_waveform()`): both chips get a custom LUT (a pixel with
  old / new RAM bits 1 / 0 is driven black, 0 / 1 white, 0 / 0 not at
  all; 8 frames at frame-rate code 4 plus one VSS frame), every pixel
  whose target changes gets 6 such drives, one per activation, and
  the RAM planes hold only that drive mask (rows of the current and
  previous mask, both chips' full width, rewritten when it changes).
  The activations run on `pulse_task()`; `display_flush()` only hands
  it a copy of the frame (`pulse_submit()`), so keys typed meanwhile
  join the next activation. Rails stay on through a burst (0xCC, then
  0x0C) and go off (0x03) when no pixel is left;
  `display_deep_sleep_prepare()` waits for that (`pulse_drain()`).
  Clean refreshes (`pulse_clean()`: controller reset to the OTP
  waveforms, then the standard full refresh twice): the first frame,
  Ctrl+R, a repaint after `display_clear()` /
  `display_request_full_refresh()`, and the next large change once 256
  changed frames or 384 drives of one pixel have passed (any change
  past twice that). The SolarOS frame is turned 180 degrees from this
  backend's, so the addressing is this backend's own.
- **display_ws_epd397.cpp** -- from-scratch SPI e-paper backend for
  the Waveshare ESP32-S3-ePaper-3.97, gated on
  `CONFIG_DRAFTLING_DISPLAY_WS_EPD397`. Unlike the Xteink X4 Pro, this
  board carries a single panel controller, so there is no boot-time
  controller-detection probe -- the register sequence is the same
  SSD1677-family dual-RAM 0x24/0x26 differential refresh already
  implemented by `display_xteink_epd.cpp`'s `ssd1677_*` functions,
  reimplemented here for this board's own pins (not shared code, but
  the same protocol). No front-light. Its
  `display_set_shared_i2c_bus()` is NOT a no-op (unlike the Xteink
  backend's): this board's e-paper panel is powered through an
  on-board AXP2101 PMIC's ALDO3 LDO output, so `display_init()` cannot
  talk to the panel over SPI until ALDO3 is enabled over I2C first --
  see `components/battery/battery.cpp`'s
  `battery_axp2101_enable_display_rail()`, called from this hook.
- **display_seeed_e1001.cpp** -- from-scratch SPI e-paper backend for
  the Seeed Studio reTerminal E1001, the TRMNL 7.5" (OG) DIY Kit and
  the Draftek experiments #001 (Waveshare 7.5" e-Paper HAT V2) and
  #002 (5.83" 648x480), gated on `CONFIG_DRAFTLING_DISPLAY_SEEED_E1001`. Drives the 7.5-inch
  800x480 monochrome panel directly over SPI (SPI2_HOST; on the E1001
  shared with the on-board MicroSD slot) using the UltraChip UC8179
  controller and OTP waveforms.
  Supports full refresh (~1.2 s, TSSET 0x5A) and fast partial windowed
  updates (~450 ms, TSSET 0x6E, PARTIAL_IN/WINDOW/OUT). No backlight.
  The pins come from the board header: main.cpp fills a
  `display_uc8179_config_t` (SPI, CS / DC / RST / BUSY, the panel
  supply enable `power_en`, the MicroSD card's CS / power enable; -1
  when not wired) and passes it to `display_uc8179_config()` before
  `display_init()`. `power_en` is driven HIGH at init and LOW, held,
  after the deep-sleep command. `width` / `height` give another panel
  size (0: 800x480).
- **display_ssd2683.cpp** -- monochrome SSD2683 over 3-wire SPI (SPI3,
  20 MHz; the temperature is read back over SDA at 2 MHz), the ZECTRIX
  NOTE4. Pins come through `display_init()`. The fast method, the
  default, is the shared engine `epd_pulse.cpp` through the `pulse_*()`
  callbacks: 4 drives per change, the pulse waveform of `epd_ssd26xx.h`
  under the SSD2683's own voltages, VCOM and 85 Hz frame rate,
  `full_mask` (repeated drives through a partial window leave edge
  artifacts) and `idle_ms` 2000 (after a power-off the controller is
  reset and gets its waveform again, about 200 ms). The standard method
  uses the OTP partial waveform in a 0x83 window around what was drawn,
  with a full refresh every `DRAFTLING_EPD_FULL_REFRESH_INTERVAL`
  updates, and waits for BUSY. Clean refreshes of both are the OTP full
  refresh with the waveform bucket of the measured temperature; a
  refresh without a BUSY pulse counts as failed and is followed by a
  clean one, tried twice from a hardware reset.
  `display_deep_sleep_prepare()` drains the engine once; everything
  after it is ignored.
- **display_ssd2677.cpp** -- monochrome SSD2677 panels over 3-wire SPI
  (SPI2, 20 MHz; temperature read back over SDA at 1 MHz), the
  GDEH0576T81 of the Draftek experiment #005. Built like
  `display_ssd2683.cpp` (pins through `display_init()`); register values
  and OTP waveforms from GoodDisplay's sample code, PSR 0x2F with rows
  top to bottom from GxEPD2. The fast method, the default, is
  `epd_pulse.cpp` with the Sticky's SSD2677 waveform and the mask in a
  0x83 window, tuned with a camera for a short delay after a key: 3
  frames per drive (49 ms), 9 drives, `idle_ms` 5000, the Sticky's line
  timing (0x62; GoodDisplay's takes 1.29 times as long, a shorter one
  shows nothing or hangs the controller), only the drawn rows submitted
  (`epd_pulse_submit_rows()`), and the 5 ms LVGL task sleep floor
  (`lvgl_port.cpp`; the other e-paper boards have 50 ms). PLL (0x30)
  codes 6 and 7 do not work. The standard method is the OTP partial waveform over the whole screen
  (0.65 s), with a full refresh (0.9 s) every
  `DRAFTLING_EPD_FULL_REFRESH_INTERVAL` updates. Unlike the SSD2683, the
  controller keeps its waveform while the rails are off, so only a change
  of waveform starts with a reset. `display_deep_sleep_prepare()` sends
  the deep-sleep command and holds RES HIGH.
- **epd_ssd26xx.h** -- shared by the SSD2677 (Sticky, Draftek experiment
  #005) and the SSD2683:
  two-bit pixel packing, the 0x83 window parameters, SolarOS's 535-byte
  pulse LUT (`ssd26xx_pulse_lut()`: only the 7-byte header and the
  frame count differ between the controllers) and the wait for a
  refresh's BUSY pulse.
- **display_reterminal_sticky.cpp** -- from-scratch SPI e-paper
  backend for the Seeed reTerminal Sticky, gated on
  `CONFIG_DRAFTLING_DISPLAY_RETERMINAL_STICKY`. Sticky units carry
  either an SSD1677 or an SSD2677 controller; `display_init()` tells
  them apart as Seeed_GFX2's `Driver_Sticky_Auto` does: a chip-ID
  read (command 0x70, 0x07 = SSD2677; 0x00 / 0xFF = panel SDO not
  wired), else BUSY polarity after reset (the SSD1677 holds BUSY high
  while busy, the SSD2677 low). Init BUSY waits are bounded to 2 s,
  and a timeout retries with the other controller -- a wrong guess
  otherwise ran every 30 s BUSY wait to its end and the device seemed
  not to boot. The SSD1677 path (dual-RAM differential
  refresh) uses the same
  sequences as `display_ws_epd397.cpp` (see "SSD1677 refresh method"
  below). Its earlier sticky-micronotes sequences (full CTRL2 0xF7,
  fast 0xFF, plus a re-driven band around each change) left
  noticeably more ghosting. The first attempt with the ws_epd397
  sequence seemed not to change the glass, but the panel was blank
  then anyway because of the unpowered SD card (see below). The
  SSD2677 path (2bpp DTM1 data, waveform latch, no RAM windows) is ported from Seeed_GFX2's
  `Driver_SSD2677.cpp`, with the frame turned 180 degrees (rows sent
  bottom to top, unmirrored: Seeed's mirrored-row order showed the
  picture upside down on hardware). The SPI bus is shared with the
  on-board MicroSD card (separate `CS`, same `SCLK`/`MOSI`/`MISO`):
  main.cpp powers the card (`SD_EN_PIN`) and drives its CS high before
  `display_init()`, because an unpowered card on the bus kept the panel
  from ever showing an image. The panel's SDO is not readable over
  `MISO`. No PMIC: the panel's power-enable pin is a plain GPIO.
  The SSD1677 refresh is started without waiting for BUSY (it runs
  from the LVGL flush callback, and blocking there for the ~0.4 s
  waveform stopped touch polling, so the second tap of a double-tap
  was lost); `sticky_wait_idle()` waits before the next panel command
  and then re-syncs both RAM planes from `s_shown`, the driver's copy
  of the frame on the glass. Only the first refresh after power-on is
  a full one; every later refresh (whole-screen changes, Ctrl+R, the
  pre-sleep screen) is a fast one, on both controllers, and
  `DRAFTLING_EPD_FULL_REFRESH_INTERVAL` is ignored. On hardware
  (SSD1677) a full refresh made the following fast refreshes darken
  the whole screen within a few keystrokes -- the same in every
  release since the board was added, found by comparing v1.0.20 /
  v1.0.21 with and without a Ctrl+R before typing -- while fast
  refreshes alone keep it clean. The SSD2677 path follows suit.
  That is the "standard" method of both controllers. The "fast" one,
  the default on both (F1 -> Settings -> Display -> "Refresh", restart
  to apply, `display_refresh_fast()` read once in `display_init()`;
  `DRAFTLING_EPD_STICKY_PULSE`), is SolarOS's pulse mode
  (github.com/nilseuropa/solar_os, Apache-2.0), the method of the
  CrowPanel 5.79" port in `display_ssd1683.cpp`, through the shared
  engine `epd_pulse.cpp` (the SSD1677 through `epd_ssd1677_pulse.cpp`,
  the SSD2677 through this file's `pulse2677_*` callbacks), with
  SolarOS's Sticky parameters: the RAM holds a drive mask (01 white, 10 black, 00 not
  driven; SSD1677 RED = black drives, BW = white drives; SSD2677
  (black << 1 | white) pairs through its partial window PTLW 0x83),
  every pixel whose target changes gets 5 (SSD1677) / 8 (SSD2677)
  short drives, one per activation, run by the engine's task, and the
  rails go off when none is left. Waveforms: SSD1677 Fastwave's Mode 2
  table (8 frames at 5 ms, nominal voltages), SSD2677 SolarOS's 535-byte
  RAM LUT (`epd_ssd26xx.h`; 4 frames at PLL 0x05). Clean
  refreshes (first frame, Ctrl+R, after `display_clear()`, the next
  large change after 256 changed frames or 64 x drives of one pixel)
  reset the controller and use its OTP waveform: on the SSD1677
  SolarOS's Mode 1 full refresh for the Sticky (CTRL2 0xF7, border
  0x01, both planes holding the frame -- the exception to "SSD1677
  refresh method" below, as in SolarOS), on the SSD2677 the standard
  method's full refresh. It replaced the shared `epd_ssd1677_quick.cpp`
  engine (SSD1677 units only), which had replaced PR #138's
  Sticky-specific fast method (a 110-byte LUT, 0xCC activations, a
  vendor 0xF7 clean refresh every 120 updates). The standard method's `sticky_wait_idle()` /
  `sticky_complete_refresh()` re-sync the RAM planes of the last
  refreshed window from `s_shown` with queued transfers: a RAM-window
  command (which waits for them) must come before `s_shown` is
  overwritten.
- **display_m5_papermono.cpp** -- from-scratch SPI e-paper backend
  for the M5Stack PaperMono / PaperMono-Lite, gated on
  `CONFIG_DRAFTLING_DISPLAY_M5_PAPERMONO`. Same single-SSD1677
  differential-refresh protocol and RAM addressing as
  `display_ws_epd397.cpp` (M5GFX's Panel_SSD1677 addresses this panel
  the same way), with M5GFX's booster soft-start / border values. The
  panel has no reset GPIO: its supply and RST are M5IOE1 expander
  outputs that main.cpp drives before `display_init()`, so
  `display_set_shared_i2c_bus()` is a no-op here. The front-light is
  the M5PM1's PWM0 (`battery_m5pm1_set_frontlight()`).
- **epd_fb.h** -- the 1-bpp framebuffer, dirty rectangle and RGB565
  push shared by the e-paper backends that keep their own framebuffer
  (ws_epd397, m5_papermono, reterminal_sticky, xteink_epd, seeed_e1001,
  h752). Each keeps one `epd_fb_t` (`s_epdfb`) and aliases its old
  `s_fb` / `s_width` / `s_dirty_*` names onto it.
- **epd_ssd1677_quick.cpp** (`epd_ssd1677_quick.h`) -- the fast
  refresh method, the default on these boards (F1 -> Settings ->
  Display -> "Refresh", see
  `DRAFTLING_DISPLAY_FAST_REFRESH_OPTION`) of the SSD1677 backends of
  800x480 panels without the pulse refresh below:
  `display_ssd1677_spi.cpp` (OnePage Reader) and
  `display_m5_papermono.cpp`, gated on `DRAFTLING_EPD_SSD1677_QUICK`.
  The method is XType's (github.com/arussellturner/XType, MIT,
  `src/Hw.cpp`): the engine keeps the frame on the glass (`s_shown`),
  finds the byte-aligned window that changed by comparing whole frames
  (so the editor's typing clip and the dirty box do not matter; a long
  paragraph's edit sends only the rows that changed) and drives it with
  a custom waveform: "Type" (only the changing pixels,
  `DRAFTLING_EPD_QUICK_FRAMES` frames of 20 ms), every 8th update
  "TypeHold" (also two 5 ms frames holding the unchanged pixels, which
  otherwise grey), a "Settle" pass over the whole panel 600 ms after
  typing stops; rails off after 1.5 s, and with a `reinit` callback
  (hardware reset + the backend's init) the controller goes into deep
  sleep after 2.5 s and the next update wakes and repaints it ("Wake").
  A window over 8192 bytes uses the panel's OTP partial waveform
  (0xFC / 0x3C); the first update, `display_full_refresh()` (Ctrl+R), a
  repaint after `display_clear()` and the next large change after 250
  updates are clean refreshes (the standard method below). Updates do
  not wait for BUSY; the next command and the engine's LVGL timer do,
  and then write the window to both RAM planes. The backend passes its
  SPI calls in `epd_quick_cfg_t`: `param` must be synchronous (stack
  buffers), `data` may be queued. No `reinit` on the PaperMono (its
  reset is an M5IOE1 output) or the OnePage Reader (the panel's reset
  line also switches the MicroSD card's supply), so their controller
  only has its rails switched off when idle. It replaced the Sticky's
  own fast method (an older XType LUT with a vendor 0xF7 clean refresh,
  which left more artifacts).
- **epd_pulse.cpp** (`epd_pulse.h`) -- the pulse refresh engine,
  SolarOS's pulse mode (github.com/nilseuropa/solar_os, commit e2e415f,
  Apache-2.0), gated on `DRAFTLING_EPD_PULSE`: the controller RAM holds
  a drive mask (a pixel is driven white, black or not at all), every
  pixel whose target changes gets `drives` short drives, one per
  activation, kept in a per-pixel `uint16_t` (drives left + drives
  since the last clean refresh; 768 KB of PSRAM at 800x480). The mask
  is rewritten only when it changes, over the box of the pixels still
  driven and the previous box. The activations run on the `epd_pulse`
  task (internal stack, priority 4); `epd_pulse_submit()` (from
  `display_flush()`) only copies the frame, so keys typed meanwhile
  join the next activation; the rails go off when no pixel is left, or
  `idle_ms` after the last drive when the backend sets it. With
  `full_mask` the whole mask is written before every activation (both
  options only on the SSD2683, `idle_ms` also in `display_ssd2677.cpp`). Clean refreshes with the OTP waveform: the first frame, a submit with
  `clean` (Ctrl+R, after `display_clear()`), the next large change (>
  1/6 of the frame) after 256 changed frames or 64 x drives of one
  pixel, any change after twice that, and after an activation the panel
  did not answer. `epd_pulse_drain()` before deep sleep waits for the
  task (up to 15 s) and suspends it. The controller is reached through
  `epd_pulse_ops_t` callbacks (load the waveform, write the mask,
  activate, rails off, clean), only from that task. Users:
  `epd_ssd1677_pulse.cpp`, the Sticky's SSD2677, `display_ssd2677.cpp`,
  `display_ssd2683.cpp` and the LilyGO T5 4.7" S3 (`display_h752.cpp`, the only user of
  `own_core`, `units` and `settle`). Host test: `test/pulse/run.sh` (the engine on
  a simulated panel, ASan / UBSan; also `epd_ssd26xx.h`); run it after
  changing either. (The CrowPanel
  5.79" keeps its own copy of the method in `display_ssd1683.cpp`,
  whose two chips need their own RAM addressing.)
- **epd_ssd1677_pulse.cpp** (`epd_ssd1677_pulse.h`) -- the SSD1677
  controller for `epd_pulse.cpp`, gated on `DRAFTLING_EPD_SSD1677_PULSE`:
  the fast method of `display_reterminal_sticky.cpp` (SSD1677 units),
  `display_ws_epd397.cpp` and `display_xteink_epd.cpp` (SSD1677 units).
  SolarOS's SSD1677 pulse mode with Fastwave's Mode 2 table (8 frames
  at 5 ms, the panel's nominal voltages; RED = black drives, BW = white
  drives; activations 0xCC then 0x0C, rails off 0x03), the drive count
  from `DRAFTLING_EPD_SSD1677_PULSE_DRIVES` (5 on the 3.97" panels, as
  SolarOS on the Sticky; SolarOS's generic 3 on the X4). The clean
  refresh resets the controller through the backend's `reinit` and
  runs the standard method's full refresh, or with `mode1_clean` (the
  Sticky) SolarOS's Mode 1 one (0xF7, border 0x01). The backend passes
  its SPI calls as for `epd_ssd1677_quick.cpp` (`param` synchronous,
  `data` may be queued).
- **epd_uc8179_quick.cpp** (`epd_uc8179_quick.h`) -- the same fast
  refresh (the default) for UC8179 panels, XType's UC8179 variant,
  gated on `DRAFTLING_EPD_UC8179_QUICK`: the X4 boards' UC8179 units
  (`display_xteink_epd.cpp`) and `display_seeed_e1001.cpp` (reTerminal
  E1001, TRMNL 7.5" (OG) DIY Kit, Draftek experiments #001 and #002).
  It follows
  the rule of the UC8151D fast-LUT notes in u8g2 issue #1393 for
  partial refreshes: the VCOM LUT (0x20) stays at DC (all levels 00),
  since VCOM drives the front electrode of the whole panel and anything
  else fades the pixels outside the window; the speed comes from one
  short drive group at the fastest frame rate. The changed window (whole-frame
  compare with `s_shown`) goes to NEW (DTM2) inside a PTL window and
  is driven with custom LUTs (registers 0x20-0x24, PANEL_SETTING
  REG = 1) at PLL 0x0F, `DRAFTLING_EPD_UC8179_QUICK_FRAMES` (12)
  frames; TypeHold every 16th update and for windows over 4096 bytes,
  a settle pass 600 ms after typing stops, rails off after 1.5 s (from
  an LVGL timer created on the first update: `display_init()` runs
  before `lv_init()`). The backend passes its row order
  (`rows_bottom_first`: the X4 sends rows bottom first into an 800x600
  frame), its PANEL_SETTING bytes (the engine restores the OTP one after
  each update), the idle VCOM_DATA_INTERVAL, the POWER_OFF_SEQUENCE /
  GATE_SCAN values its init sets (-1: not sent; the X4's GATE_SCAN 0x02
  on the E1001 drew every gate twice), its POWER_ON flag, and two
  callbacks: `clean` (its full refresh: first update, Ctrl+R, after
  `display_clear()`, the next large change after 250 updates) and
  `otp_partial` (its OTP partial refresh over the frame, for windows
  over 8192 bytes; the E1001's re-runs its init, since the engine
  changed PLL, TSSET and the LUTs). Unlike the SSD1677 engine it waits
  for BUSY. UC8279 units have the standard method only.
- **display_margins.cpp** / **display_orientation.cpp** /
  **display_flip.cpp** -- the three runtime, NVS-persisted,
  frozen-at-boot display settings that feed `SCR_W`/`SCR_H` and the
  LVGL rotation angle. See the "Screen margins", "Display
  orientation" and "Display upside down" sections further down.
- **display_type.cpp** -- the display type of boards that come with
  one of several display modules the firmware cannot tell apart
  (`CONFIG_DRAFTLING_DISPLAY_SWITCHABLE`: the MicroJournal Rev.8 and
  the WKS ESP32-S31 CB): types 1 .. `CONFIG_DRAFTLING_DISPLAY_TYPES`, as the board's
  backend numbers them, the first boot's from
  `CONFIG_DRAFTLING_DISPLAY_TYPE_DEFAULT`; NVS namespace `disptype`,
  key `type` (u8). Frozen like the flip setting: main.cpp calls
  `display_type_init()` before `display_init()`, which reads
  `display_type_get()`. Ctrl+Alt+D (`process_key_event()` in
  `editor_ui.cpp`, before any screen sees the key, since Alt+D alone
  deletes in the browser) calls `switch_display_type()`:
  `display_type_select_next()`, a busy message pop-up, the open
  documents saved (`editor_ui_save_all_docs()`, unless the card is
  handed off) and `esp_restart()`. `display_type_select_next()` also
  stores a one-shot NVS flag (key `switched`), which
  `display_type_init()` reads and erases; with it
  `display_type_just_switched()` is true and `editor_ui_init()` shows
  "Display type N of M" and `display_controller_name()` in a box on
  `lv_layer_top()` for 5 s (`show_display_type_notice()`). The help page lists the shortcut
  and the Hardware information page the type. Without the option the
  shortcut, the help row and the page row are compiled out, and
  `display_type_get()` is 1. To give a board this option: the
  `default` lines of the three Kconfig symbols, and a backend that
  compiles in every module and picks one from `display_type_get()` in
  `display_init()` (and names it in `display_controller_name()`).
  Modules of different sizes (WKS ESP32-S31 CB): the board file also calls
  `display_panel_set_size()` (`display_panel.cpp`) with the type's size
  before `display_init()`; `DISPLAY_WIDTH` / `DISPLAY_HEIGHT` and the
  editor's `SCR_W` / `SCR_H` read `display_panel_width()` /
  `display_panel_height()`.
  With `CONFIG_DRAFTLING_DISPLAY_RESOLUTIONS` the types are resolutions
  of one display: F1 -> Settings -> Display -> "Resolution"
  (`SET_ITEM_RESOLUTION`, `display_type_select()` /
  `display_type_get_pending()`, restart to apply), and the texts name
  them with the backend's `display_resolution_name()`.

**SSD1677 refresh method.** Every SSD1677 e-paper backend must use
the method of
`display_ws_epd397.cpp`, which gives the cleanest image with the least
ghosting on these 3.97" / 4.26" 800x480 panels (confirmed on the
Waveshare ePaper-3.97 and the Seeed reTerminal Sticky):

- Init: booster soft-start `0xAE 0xC7 0xC3 0xC0 0x80`, border `0x80`,
  BW and RED RAM auto-filled white (0x46 / 0x47 `0xF7`).
- Fast refresh: write the new frame to RAM_BW (0x24) and leave RAM_RED
  (0x26) holding the previous frame, then CTRL1 (0x21) `0x00`, border
  (0x3C) `0xC0`, CTRL2 (0x22) `0xFC`, MASTER_ACTIVATION (0x20).
- Full refresh: the same `0xFC` sequence, but RAM_RED is loaded with
  the bitwise inverse of the new frame so every pixel counts as
  changed and is re-driven. Do not use the Mode 1 `0xF7` / Mode 2
  `0xC7` / `0xFF` flood sequences or CTRL1 `0x40`.
- After each refresh, write the shown frame to both RAM_BW and
  RAM_RED so the next fast refresh diffs against a clean baseline.
- Before DEEP_SLEEP (0x10 `0x03`), power analog and clock off with
  border `0x80`, CTRL2 `0x03` and an activation, since `0xFC` leaves
  them on.

Board-specific needs (SPI clock, pins, power rails, a non-blocking
refresh as on the Sticky) may differ; the register sequence should not.
This is the standard method ("Refresh: standard"). The fast method,
the default, is `epd_ssd1677_pulse.cpp` on the
`DRAFTLING_EPD_SSD1677_PULSE` boards and `epd_ssd1677_quick.cpp` on the
`DRAFTLING_EPD_SSD1677_QUICK` ones; both use custom waveforms, and
these sequences for their clean (and the quick engine's large-change)
refreshes.

**Spaces at a wrap point.** `lv_text_get_next_line()` lets the
spaces after a row's last word hang past the right edge and, at an
automatic wrap, skips all of them, so Space at the end of a full row
seemed dead (cursor off screen, the next letter at the start of the
next row). `lv_wrap_spaces.c` (in `lvgl__lvgl`, linked with
`-Wl,--wrap=lv_text_get_next_line` and
`-Wl,--wrap=lv_text_get_size_attributes`; also in the Linux, web and
online-demo makefiles) ends such a row after the spaces that fit plus
the one it breaks at, so further spaces start the next row; the size
function is redone with that breaking because it calls the row
function inside `lv_text.c`, where `--wrap` does not reach. The editor
clamps the cursor to the label's right edge after the one hanging
space.

**Right-to-left rows.** LVGL right-aligns a row with
`lv_text_get_line_width()`, which leaves out trailing spaces; in a
right-to-left row the bidi reordering draws them at the left, so a
Hebrew row ending in a space (the line being typed, every soft-wrapped
row) was pushed one space past the right edge. `lv_rtl_line_width.c`
is compiled into the `lvgl__lvgl` library (like `lv_mem_psram.c`) and
linked with `-Wl,--wrap=lv_text_get_line_width` (display
`CMakeLists.txt`): for a row that `lv_bidi_detect_base_dir()` finds
right to left it counts the trailing spaces. Still unfixed in LVGL
master; drop the wrapper once LVGL handles it. The wrapper must not
call `lv_bidi_detect_base_dir()` itself on the common path: it decodes
and classifies every character to the end of the string, and the
wrapper runs for every soft-wrapped row, so each label measurement
walked the rest of the paragraph once per row (a 620-character
paragraph took 68 ms to measure instead of 10 ms on an 80 MHz S3, and
typing in long paragraphs lagged). `text_has_rtl()` is the same test
as a byte scan for the UTF-8 forms of LVGL's right-to-left set
(`lv_bidi_letter_is_rtl()`); keep the two in step.
`lv_bidi_detect_base_dir()` is wrapped the same way and answers with
that scan, since a label asks it for every cursor position and drawing.

**Anti-aliased text.** Every font is 1 bpp. `lv_glyph_aa.c` (in
`lvgl__lvgl`, linked with
`-Wl,--wrap=lv_font_get_glyph_bitmap_internal`; also in the Linux, web
and online-demo makefiles) smooths each A1 glyph LVGL's software
renderer fetches into its A8 draw buffer, while `glyph_aa_enabled()`
(`include/glyph_aa.h`; the editor turns it on from its setting on
`DRAFTLING_DISPLAY_COLOR` builds only, a 1-bpp panel would threshold
the grey away): a 4x enlargement by a Scale2x rule applied twice, then
4 x 4 averaging (17 levels). The rule differs from Scale2x in leaving
square corners and the inside corners of L-shapes alone, so straight
glyphs keep their exact pixels; it never adds ink outside the glyph's
box. Results are cached in PSRAM keyed by the 1-bpp pixels (box size
and packed mask, compared in full), so any font, the runtime ones
included, is served without glyph ids: a direct-mapped table of 1024
entries, at most 256 KB, cleared when turned off. One draw unit, so no
lock. Host test: `components/display/test/glyph_aa/run.sh` (against the
Linux build's LVGL, ASan; checks levels, ink, the box, the cache and
that straight glyphs do not change, writes `out/aa.pgm`); run it after
changing lv_glyph_aa.c.

The component's `idf_component.yml` declares the `vroland/epdiy`
dependency required by both e-paper backends; the source files
themselves are gated by `CONFIG_DRAFTLING_DISPLAY_EPDIY` so
non-e-paper builds do not link epdiy into the final image.

Public API: `display_init()`, `display_clear()`, `display_set_pixel()`,
`display_flush()`, `display_full_refresh()`, `display_push_rgb565()`,
`display_set_partial_clip()`, `display_set_backlight()`,
`display_controller_name()`, `display_spi_tft_config()`,
`display_type_init()`, `display_type_get()`, `display_type_count()`,
`display_type_select_next()`, `display_panel_set_size()`,
`display_panel_width()`, `display_panel_height()`,
`display_rgb_config()`, `draftling_lvgl_port_init()`, `draftling_lvgl_port_lock()`,
`draftling_lvgl_port_unlock()`.

### components/editor/

The largest component. Contains:

- **editor.cpp** -- gap-buffer text engine with a document size limit
  sized dynamically at `editor_init()` from the PSRAM that is free
  when the editor starts (three quarters of it after a 2 MB reserve,
  at least 64 KB; the gap buffer is the only allocation of that size
  -- there is no flat copy of the text, and `editor_open_file()` reads
  the file straight into the buffer: into the gap when it fits there,
  so a failed open keeps the old text, and UTF-16 files are transcoded
  from the file in a stream). With `CONFIG_DRAFTLING_STORAGE_FLASH`
  every capacity check (`doc_capacity()`) and
  `editor_get_max_doc_size()` are also capped at 1 /
  `CONFIG_DRAFTLING_STORAGE_FLASH_DOC_DIVISOR` (default 8) of the
  mounted flash volume (`storage_doc_limit()`, read once after the
  mount): the save copy, the Git scratch files in `.git/tmp`, the
  fetched pack and the history all need room next to the document. A copy too large for a PSRAM block goes
  to `/sdcard/.clipboard` and is pasted from there into the gap. Exposes `editor_get_max_doc_size()`
  for the UI, which shows it on the F1 -> System & Storage ->
  Hardware information page ("Max file size").
  Provides cursor movement, selection, clipboard, insert/delete, and
  file I/O. Per-keystroke cost does not grow with the document: the
  newline counts before the gap and in total are kept up to date by
  every gap move and edit (line count and cursor line are O(1)).
  Readers go to the gap buffer directly: `editor_get_line()` /
  `editor_get_line_off()` walk from the nearest known line start (the
  cached line, the cursor line or line 0), forward or backward, and
  return a pointer into the buffer -- only the cursor line, which the
  gap splits, is copied to a per-document scratch buffer (`line_buf`).
  Such a pointer is valid until the next edit or cursor move, and
  two lines' pointers must not be subtracted: use the offsets.
  `editor_get_length()`, `editor_char_at()`, `editor_find()` (gap-aware
  search), `editor_copy()` and `editor_save_file()` (the two halves via
  `sd_card_write_file_parts()`) need no copy either. The rare
  whole-text job (Alt+I counts and Git diff) uses `editor_text_begin()`
  / `editor_text_end()`, which move the gap to the end and back.
  `editor_change_mark_get()` / `_reset()` (one slot per pane) report
  the lowest offset changed since a reset; `refresh_active_pane()` in
  `editor_ui.cpp` uses it to keep a per-pane checkpoint of the
  format's scan state at the scroll line (`pane_t::scan_ck_*`), so the
  lines above the screen are not re-parsed on every refresh; a table
  of the same state every 128 lines (`pane_t::scan_tab`) covers
  scrolling up, which otherwise re-parsed from line 0 on every PgUp
  (seconds on a 3 MB document, enough to trip the task watchdog). The scan
  (`fmt_scan_t`) carries the index of the line being parsed; a format
  that needs the next line (Markdown hard breaks, Fountain elements)
  fetches it with `editor_get_line(sc->line + 1)`.
- **Undo** (`editor.cpp`, `editor_undo()` / `editor_redo()`): every
  edit function records its primitive operations (`undo_op_t`: an
  insertion with the inserted bytes, a deletion with the deleted ones,
  at a logical offset) into the document's history of
  `UNDO_MAX_ACTIONS` (10) actions within `UNDO_MAX_BYTES` (512 KB,
  PSRAM). `undo_begin()` merges an edit into the open action -- typing
  (`UNDO_K_TYPE`, also an input method's `editor_replace_before()`,
  which shortens the insertion it rewrites) after typing or after a
  deleted selection, Backspace after Backspace, Delete after Delete --
  when the cursor is where the last edit left it and the edit is not
  a line break after typing; anything else starts a new action, which
  drops the redoable ones. Paste, cut and `editor_replace_range()` are
  actions of their own; `editor_undo_group_begin()` / `_end()` make
  several calls one action (paste replacing a selection), and
  `editor_undo_seal()` ends the open one (the UI calls it after
  `UNDO_PAUSE_MS` without a key, and every save does). An edit too
  large for the budget clears the history (`undo_fail()`); replacing
  the whole text clears it too (`doc_invalidate_caches()`). Each
  action carries a state id; `undo_saved` is the saved file's, so the
  modified flag follows undo and redo. Undo restores the cursor and
  selection from before the action. Ctrl+Z, Ctrl+Y and Ctrl+Shift+Z in
  `handle_editor_key_main()` (`editor_undo_redo()`, refused while
  append-only editing is on). Host test: `test/undo/run.sh` (against
  `linux/shim/include`, ASan); run it after changing the editing
  functions or the history.
- **editor_ui.cpp** -- LVGL-based user interface: title bar with battery
  and layout indicators, scrollable text area with Markdown rendering,
  status bar, file browser dialog, and settings menu (F1).
- **md_parser.cpp** -- single-pass Markdown line parser. Recognizes
  headings H1-H4, bullet and numbered lists, blockquotes, code fences,
  horizontal rules, and inline spans: `` `code` `` (any backtick-run
  length), `*italic*` / `_italic_`, `**bold**` / `__bold__`,
  `***both***` and `~~strikethrough~~`. A simplified subset of the
  CommonMark delimiter rules applies (an opener must be followed and a
  closer preceded by non-whitespace, `_` never matches inside a word,
  closer run length must equal the opener's, backslash escapes and
  code spans are skipped), and emphasis spans nest ("**a *b* c**").
  Each `md_span_t` carries `mark_len`, the length of its marker on
  each side, so the UI can hide the markers.
- **fountain_parser.cpp** -- line classifier for the Fountain
  screenplay format (https://fountain.io/syntax/). A Fountain element
  depends on its neighbours, so the caller threads an `ftn_state_t`
  from the first line down and says whether the next line is blank.
  Results are reported as an `md_line_info_t`: the `MD_LINE_FTN_*`
  types (scene heading, action, character, dialogue, parenthetical,
  transition, centered, lyric, synopsis, title page, note, boneyard),
  plus `MD_LINE_H1..H3` for sections, `MD_LINE_HR` for page breaks and
  `MD_LINE_EMPTY`; `content` excludes forcing characters (`.`, `!`,
  `@`, `>`, `~`, `=`), the dual-dialogue `^` and centering `<`. Spans
  carry `*` / `**` / `***` emphasis, `_underline_` (`md_span_t::
  underline`), notes (`code`, `mark_len` 0) and boneyard text
  (`strikethrough`, `mark_len` 0); notes and boneyard may span lines.
- **epub.cpp** (`private_include/epub.h`) -- EPUB books. The ZIP
  central directory is read once (`epub_open()`; no ZIP64), entries
  are inflated whole into PSRAM with the ROM miniz (`tinfl_decompress()`,
  raw deflate, the ~11 KB `tinfl_decompressor` on the heap -- never
  `tinfl_decompress_mem_to_mem()`, which puts it on the stack and
  overflowed the LVGL task that opens books; encrypted entries are
  refused as DRM; `EPUB_MAX_ENTRY` 8 MB). `META-INF/container.xml` ->
  the OPF: `dc:title`, manifest, spine (reading order = chapters);
  chapter titles from the EPUB 3 nav document (`properties="nav"`,
  the `<nav epub:type="toc">` links) or else the NCX (`navPoint`),
  matched to spine files after resolving the href (URL-decoded, no
  fragment, `..` folded). `epub_xhtml_to_markdown()` is a forgiving
  tag scanner (no XML parser, CSS ignored): `h1`-`h6` -> `#`..`####`,
  `p`/`div`/... -> blank lines, `br` -> newline, `em`/`i` -> `*`,
  `strong`/`b` -> `**`, `s`/`del` -> `~~`, `code` -> backticks, `pre`
  -> a fence, `blockquote` -> `> `, `ul`/`ol`/`li` -> `- ` / `N. `
  indented by depth, `hr` -> `---`, `img` (`src`) -> a line of its own
  `![alt](path)`, the path resolved against the chapter's folder
  (`md_writer::image_line()`; without a `src`: `[image: alt]`), table
  cells joined by ` | `; `head`, `script`, `style`, `svg`, `math`,
  `rt`, `rp` skipped (an svg becomes the image line of the `<image
  xlink:href>` it wraps, as in covers, else `[image]`); entities decoded;
  whitespace collapsed; soft hyphens, zero-width spaces and BOMs
  dropped; punctuation the fonts lack mapped to a look-alike they have
  (`punct_substitute()`: the em dash, and U+2015 horizontal bar as in
  The Great Gatsby, -> two em dashes, since one fills a single cell of
  the monospace fonts and reads like a hyphen; figure dash -> en dash; U+2010 -> `-`; reversed quotes;
  two- / three-em dashes) -- extend it when a book shows a missing-glyph
  box; and a character the build's fonts cannot draw at all becomes an
  ASCII look-alike (`ascii_fallback()`: dashes, quotes, ellipsis,
  spaces, bullets, a few symbols), typed through the escaping. The
  editor answers `epub_set_glyph_check()` from its font chain
  (`book_font_has_glyph()`: `lv_font_get_glyph_dsc()` on `FONT_14`),
  so e.g. the Indic pack, without the dash and quote subsets, shows
  `--` and `"`. Emphasis is closed before a line break and reopened after
  it, and waits for the first non-space character, so every span
  stays on one line and hugs its text. The rendered Markdown shows
  backslash escapes as typed, so only what would otherwise become
  formatting is escaped (`*` next to a non-space, `_` outside a word,
  backticks, `~~`, `#` / `>` / `- ` / `+ ` / `N. ` at a line start).
  A chapter that does not fit is cut short with a note (`RESERVE`
  bytes kept for it). Book metadata lives in PSRAM (`ps_alloc`
  containers). Host test: `test/epub/run.sh` (books written by
  `make_book.py`, miniz 1.14 as in the ROM, AddressSanitizer); run it after
  changing epub.cpp.
- **Book pictures** (`book_image.cpp`, `private_include/book_image.h`):
  `refresh_active_pane()` turns a book's image line
  (`book_image_line()` / `book_image_view()`) into as many empty label
  rows as the picture is tall and `line_deco_draw_cb()` draws the
  picture over them (`line_view_t::img`, one reference per line view,
  given back by `view_drop_image()` when the slot is hidden or shows
  another line and in `teardown_screens()`; part of the render-cache
  check). `book_image_acquire()` reads the file through
  `editor_book_read_file()` (`epub_read_file()`) and decodes it to an
  RGB565 `lv_image_dsc_t` in PSRAM that fits the pane, never enlarged:
  JPEG with TJpgDec R0.03 vendored from LVGL 9.6 into `tjpgd/`
  (compiled through `book_jpeg.c`, so the Linux / web / demo wildcards
  pick it up), with its entry points renamed (`book_jd_prepare()` ...)
  and descaling on (`JD_USE_SCALE`; up to 1/4, since LVGL's copy lacks
  the 1/8 output code): the ESP32-C5 / C61 ROM linker scripts assign
  `jd_prepare` / `jd_decomp` to an older ROM TJpgDec with another
  `JDEC` layout, which took over LVGL's functions and crashed on the
  C61, so LVGL's own JPEG decoder (`CONFIG_LV_USE_TJPGD`) is left off
  as well. Baseline only; pixels come out B, G, R; the decoder pauses
  (`vTaskDelay(1)` every 50 ms) so the task watchdog does not fire on
  IDLE on the single-core chips; box-filtered as the MCUs arrive into a few
  rows of accumulators; PNG with LVGL's LodePNG (`CONFIG_LV_USE_LODEPNG`;
  in LVGL's copy `lodepng_decode32()` returns an `lv_draw_buf_t`, freed
  with `lv_draw_buf_destroy()`, and lodepng.h cannot be included from
  C++), the whole RGBA picture in memory, so it must fit the largest
  free PSRAM block. Without `DRAFTLING_DISPLAY_COLOR` it is
  Floyd-Steinberg dithered to pure black and white. Results (and
  failures, shown as the alt text) are cached, LRU, up to 1.5 MB or a
  third of the largest free PSRAM block. LodePNG is enabled in
  `sdkconfig.defaults` and in the `lv_conf.h` of `linux/shim/` and
  `online_demo/shim/`. Host test: `test/book_image/run.sh` (against
  the Linux build's LVGL, pictures made with ImageMagick, ASan); run it
  after changing book_image.cpp.
- **Books in the engine** (`editor.cpp`): `editor_open_file()` on a
  `.epub` (`editor_path_is_book()`) opens it as a book
  (`editor_doc_t::book`, `chapter`): the text is one chapter's
  Markdown written straight into the gap buffer (the whole buffer, not
  `doc_capacity()`: it is never saved), and the document is read only
  -- `READ_ONLY()` makes every mutating function refuse (inserts,
  deletes, replace, cut / paste, save, set_format), so no UI path can
  change or save it. The sidecar (`.<name>.epub.meta`) gets a
  `chapter=` line next to `cursor=` / `scroll=` (`meta_read()`), so the
  close, pre-sleep and chapter-change meta saves keep the reading
  position; `book_keep_position()` saves it before a book's text is
  replaced by another document. `editor_book_goto()` loads another
  chapter (cursor at its start or end); `editor_reload_path()` and
  `editor_discard_all_changes()` leave books alone.
  `editor_rename_file()` re-points the book (`epub_set_path()`).
- **Book UI** (`editor_ui.cpp`): `refresh_file_list()` lists `.epub`
  files after the projects at the root and with the documents in a
  project; `browser_activate_item()` opens them through
  `open_path_in_editor()` (the single-pane / split open code, shared
  with the book browser). Del (`browser_selected_book()`, no Git
  check), F2 (`.epub` to `.epub`) and Alt+I (`build_bookinfo_text()`)
  have book branches, checked before the root's project branches.
  `editor_ui_show_file_browser()` returns from a root book to the list
  of projects with it selected; from a book elsewhere the browser
  stays where it was. The book browser (`s_books_open`, B in the
  browser or F1 -> "Open a book...", `MENU_ITEM_BOOKS` letter `B`) is
  a picker in `s_menu_list` over every folder of the card
  (`s_books_dir` below the mount point; `..`, folders, `.epub` files,
  "System Volume Information" left out, `BOOKS_MAX_ROWS`); it refuses
  while the focused document has unsaved changes, since the book
  replaces it, and Esc returns to where it was opened
  (`s_books_from_menu`, `s_books_from_inpane`). While a book is focused, `handle_editor_key_main()`
  first asks `book_editor_key()`. A book has no cursor:
  `refresh_active_pane()` neither draws it nor reveals the cursor
  line's Markdown markers (every line, headings included, shows its
  content only) nor scrolls to it. The keys move the view instead
  (`book_scroll()`: `bars_shift_view()` by pixels, then
  `book_snap_top()` onto a row of the top line, `book_room_below()`
  for the end): Down / Up one row, PgDn / PgUp / Space / Shift+Space /
  Right / Left / Ctrl+Down / Ctrl+Up a page (the pane less a row; past
  the last / first page the next chapter's start / the previous one's
  last page), Home / End the chapter's start / last page
  (`book_view_start()` / `book_view_end()`); Down / Up go on into the
  next chapter's start / the previous one's last page like the page
  keys; N / P and Ctrl+PgDn /
  PgUp change chapter (`book_show_chapter()`: every pane on the book
  adopts the new view, e-paper full refresh), C opens the contents
  picker (`s_toc_open`, `TOC_MAX_ROWS`). Editing and selecting keys
  (typing, Enter, Backspace, Delete, Tab, Ctrl+V / X / H / S / A / C)
  only post a status hint; Esc, Caps Lock, F-keys and the other Ctrl
  shortcuts (find, open, panes, ...) fall through. The reading
  position saved in the sidecar is the top line of the view
  (`editor_save_meta()`). The title bar shows the book title,
  `Ch N/M` and the percentage of the chapter above the top line (no
  line / column, layout, Caps Lock or word-count tags), the status
  bar the chapter's name and the reader keys
  (`editor_default_status()`). The bars hide while the reader keys
  turn the pages, as while typing (`bars_may_hide()`, without the
  input-method check); `bars_relayout()` then snaps a book's view to a
  row (`book_snap_top()`) and skips the cursor check, since a book's
  cursor stays where the chapter was opened. F10 in a book replaces the editor's key list with the
  reader's (every key that works, touch, the contents list and the
  book browser, `help_book_browser_rows()`, which the file browser's
  help shows too); the pickers themselves have no F10, so keep these
  rows in step with `book_editor_key()` and the picker key handlers.
- **editor_format.h** (`private_include/`), **md_editor.cpp**,
  **fountain_editor.cpp**, **text_editor.cpp** -- per-format editing
  behaviour. `editor_ui.cpp` holds everything the formats share and
  asks `editor_format_active()` (picked from the active document's
  `editor_get_format()`) for line classification with scan state
  (`parse_line`), marker hiding / line-wide decoration (`mark_line`),
  per-element label layout (`apply_layout`: Fountain's screenplay
  indents and alignment), the e-paper typing fast-path check
  (`line_is_plain`; always false for Fountain) and Enter / Tab hooks
  (Fountain: a blank line after a scene heading / transition, and
  Slugline-style Tab completion of character names and scene
  headings) and the optional `suggest` hook (Fountain: the known
  Character names starting with the cue being typed, `ftn_suggest()`,
  the name list cached while only the cue line changes). After every
  editor key that changes the text, `suggest_update()` in
  `editor_ui.cpp` asks the hook and shows the result in a drop-down
  under the cursor (`s_sugg_panel`); while it is open Up / Down / Enter
  / Tab / Esc go to `suggest_handle_key()`, and any other key closes or
  refreshes it. Gated on F1 -> Settings -> Editor -> "Suggest character
  names" (`s_name_suggest`, NVS key `namesugg`, on by default). Markdown's
  `typed` hook (`md_typed()`) turns one to four numero signs (U+2116)
  at the start of a line into `#`s when a space is typed after them
  (layouts without `#`, e.g. Ukrainian; not in a code block; also in
  append-only editing), as an undo action of its own; host test
  `test/md_edit/run.sh`. The
  plain-text format classifies every line as a
  paragraph (or empty) with no spans, markers or decorations, so the
  text displays exactly as typed (tabs still expand to four cells).
  Keep format-specific code in these files rather than in
  `editor_ui.cpp`.
- **draftling_logo.c** -- embedded LVGL image for the splash screen.

**Document format** is a per-document `editor_doc_format_t` in
`editor_doc_t` (`EDITOR_DOC_MARKDOWN`, `EDITOR_DOC_FOUNTAIN`,
`EDITOR_DOC_TEXT`; `editor_get_format()` / `editor_set_format()`).
`editor_path_format()` maps a `.md` / `.fountain` / `.txt` name to its
format (and is what the file browser filters on);
`editor_open_file()` sets the format from the path (Markdown for an
unrecognised extension), `editor_save_file_as()` follows a recognised
extension and otherwise keeps the current format, and
`editor_format_ext()` gives the extension `generate_default_name()`
proposes (`draft_NNN.<ext>`, numbers shared across all three). Because
every pane renders its own bound document, the two panes of a split
can show different formats.

**Projects.** The SD card holds one folder per project
(`/sdcard/<project>`); the root holds only `wifi.cfg`, the hidden
`.projects.meta` (`last=<project>`) and `.projects.ignore` (root
documents the user keeps outside projects, one name per line, matched
ignoring case). Filesystem logic lives in
`projects.cpp` / `private_include/projects.h`: `project_name_problem()`
(ASCII letters, digits, `-`, `_`, space; no leading or trailing space,
FAT drops the latter; at most `PROJECT_NAME_MAX` = 32; "System Volume
Information" reserved), `project_list()` (root folders with a valid
name), `project_create()` / `project_delete()` (`sd_card_remove_tree()`,
`.git` included), `project_of_path()`, `project_root_docs()` (root
documents with their ignore state, at most `max` stored -- callers use
the returned count, never `*total`, as the array bound -- and the
counts over all of them), `project_root_doc_set_ignored()` (also drops
names of files that are gone), `project_migrate_root()` (root documents
that are not ignored, never `My Clippings.txt` -- the clippings file of
reader firmware sharing the card -- with their `.meta` sidecars, then
`git.cfg` and `.git` unless the project has its own; a taken name
gets `-2`, `-3`, ... from `project_free_file_name()`), `project_stats()`
and the per-project `.project.meta` (`last=<file>`, the last selected
file). Jobs over every file of a project (`git_sync_project_status()`,
`project_delete()`) run on the LVGL task and call `job_step()` for each
file: a count in the message pop-up, drawn with `lv_refr_now()`, and Esc.
The drawing comes on top of the job's own stack use (it overflowed 8 KB),
so keep large buffers out of the functions that call `job_step()`.
`editor_rename_dir()` renames a project folder and re-points
open documents inside it; `editor_dir_has_open_doc()` guards deletion.

The file browser has two levels: `s_cur_project` is the project shown
(`""` = the list of projects, `browser_at_root()`), `s_last_project`
the one last worked in (untitled documents are saved there,
`new_doc_dir()`). `refresh_file_list()` lists project folders at the
root and only documents inside a project, with a placeholder row (user
data -1) when empty. `browser_enter_project()` / `browser_go_up()`
(Esc or Backspace, in both browsers; Esc does nothing in the list of
projects, and the in-pane selector is left with Ctrl+Tab or by opening
a file) switch levels and persist the selection. The first `editor_ui_show_file_browser()` opens the last
project; returning from the editor opens the closed document's project
with it highlighted. `check_project_setup()` runs whenever the browser
shows: no card -> message pop-up with `s_msg_restart` (Enter restarts;
nothing else closes it, and `show_msg_popup()` does not replace it),
root documents not ignored -> the "Files outside projects" pop-up
(`s_msg_migrate`, up to six names from `project_root_docs()`; I or the
touch "Choose files..." button `s_msg_choose_btn` ->
`open_rootdocs_picker(true)`, a list in `s_menu_list` where Enter
toggles a document between move and keep (`[move]` / `[keep]`, then
"Done"), which returns to the browser so the check runs again; the
same list is F1 -> System & Storage -> "Files outside projects..."
(`MENU_ITEM_ROOT_DOCS`, letter `O`, only while root documents exist),
returning to that level; no pop-up when every root document is
ignored; Enter ->
`migrate_popup_accept()`: with projects on the card the Alt+M picker in
`s_xfer_migrate` mode (`show_migrate_picker()`, all projects plus "New
project...", `migrate_into_project()`; `s_setup_busy` keeps the dialog
from reappearing while it hands over to the browser, and its Esc
returns to the dialog), otherwise straight to the
`SAVE_MODE_PROJECT_MIGRATE` prompt for a new project,
`default_project_name()`, whose Esc returns to the pop-up;
Esc -> `migrate_popup_power_off()`, `standby_enter_sleep()`), no project ->
`SAVE_MODE_PROJECT_FIRST` (default name `MyDrafts`); Esc sets
`s_setup_dismissed` until the next boot. `editor_ui_set_ble_prompt_text()`
also mentions a missing card, since the browser only appears once a
keyboard connects. The prompts reuse the save-as overlay with a
`save_mode_t` (`s_save_mode`; project-name modes filter characters).
`context_project()` is the project commands act on: the focused
document's (an untitled one: `s_last_project`) in the editor, else the
browsed or highlighted project; Ctrl+G / F1 -> Sync -> Synchronize
(`start_project_sync()`), Draftbox and Sync via browser (the Kermit
server is rooted at the project folder, so Draftbridge sees the
pre-project layout) use it. In the list of projects N / Ctrl+N creates
(`default_project_name()`: `MyDrafts`, or `MyDrafts2`, `MyDrafts3`, ...
when taken; also proposed by "New project..." in the Alt+M / Alt+C picker),
F2 / Alt+R renames, Del / Alt+D deletes (`show_project_delete_prompt()`: refused while
a file of it is open, and unless `git_sync_project_status()` finds every
document pushed or there are none) and Alt+I shows
`build_projectinfo_text()`. Inside a project Alt+M / Alt+C open a
project picker on the menu screen (`s_xfer_open`,
`show_xfer_picker()` / `handle_xfer_picker_key()`; copy lists the
current project first for a copy under a new name, both end with "New
project..."), followed by `SAVE_MODE_XFER_NAME` when the name is taken
or the target is the same project, or `SAVE_MODE_XFER_PROJECT`;
`xfer_do()` saves an open modified copy first, then
`sd_card_copy_file()` or `editor_rename_file()`, and the browser stays
in the original project. The project name leads the default status of
both screens (`browser_status_hint()`, `editor_default_status()`, fitted
by `fit_status_text()`).

**NEO projects** (user docs: `docs/neo-projects.md`), the `neo`
feature pack (`CONFIG_DRAFTLING_FEATURE_NEO`, see "Feature packs"):
without it the `neo_*.cpp` files are not compiled
(`components/editor/CMakeLists.txt`; the Linux / web / demo makefiles
filter them out), `editor_path_is_neo()` is always false, and the NEO
code of `editor.cpp`, `editor_format.h` and `editor_ui.cpp` (the NEO
browser, the choice pickers, NEO keys, help rows, the host hooks) is
under `#if defined(CONFIG_DRAFTLING_FEATURE_NEO)`; `ask_project_type()`
then creates a Draftling project at once. The project type,
`project_dir_is_neo()` and git_sync's full-tree registration stay in
every build, so a NEO project made by a NEO build still syncs whole,
takes no documents (`new_doc_dir()`, Alt+M / Alt+C) and lists only
"(a NEO library -- needs the NEO feature pack)". Keep new NEO code
inside those gates. A project has a
type (`project_type_t`, `project_set_type()`, `type=neo` in its hidden
`.project.meta`, so local to the device): asked after the name of a
new project (`ask_project_type()`, a choice on the menu screen:
`choice_begin()` / `choice_add()` / `choice_show()`, `choice_done()` /
`choice_cancel()`, `s_choice_*`, reused for the NEO pickers). A NEO
project holds a library of Hugh Howey's NEO app
(github.com/hughhowey/neo; the formats as of NEO commit `bd76b79f59f5`,
2026-12-08, also named in `CHANGELOG.md`: compare NEO's later changes
to its file formats against that commit): `library.json` (shelves), `book-*/book.json`
(`chapterOrder`, `chapterTitles`, `chapterKinds`, `restartNumbering`,
`removedChapters`), `book-*/chapters/<id>.html`, `darlings.json`.
`editor_ui_init()` registers `project_dir_is_neo()` as git_sync's
full-tree test, so it syncs every file (see components/git_sync/).
Files:
- `neo_json.cpp` (`neo_json.h`): a small JSON DOM (`nj_*`) that keeps
  key order and number lexemes and writes what NEO's
  `JSON.stringify(v, null, 2)` writes, so unchanged parts diff clean.
- `neo_html.cpp` (`neo_html.h`): a chapter's HTML <-> editor text, one
  line per `<p>` (the syntax is in the header: `*i*`, `**b**`, `_u_`,
  `~~s~~`, `***` section break, trailing `\` = `<br>`, `{^note}`
  footnote, `{!sid}` placeholder, `{<tag>}` / `{&ent;}` / `{attrs}` /
  `{=html}` keep any other markup); saves write NEO's own tags; also the
  darling helpers (`neo_text_fragment_html()`, `neo_text_cut_glue()`,
  `neo_text_to_plain()` with NEO's plain-text offsets) and the line
  tokenizer the format hooks use.
- `neo_editor.cpp`: `neo_editor_format` (`EDITOR_DOC_NEO`, `.html`,
  `editor_path_is_neo()`; `.html` stays out of `editor_path_format()`
  so Draftling projects do not list it). `editor_open_file()` converts
  on open, `editor_save_file()` on save. NEO's editing gestures (its
  `app/typing.js` `handleEnter()`, `paragraphs.js` `handleFlush()`,
  `typing-rules.js` `sceneBreakDelete()`): `neo_enter()` counts a run of
  Enters by the document's generation and cursor (`run_note()`): an
  empty paragraph under text, or the second Enter at a paragraph's
  start, becomes `***`; under a `***` it calls the host's `split()`;
  only where the host's `is_story()` says so. Shift+Enter makes
  `{class="flush"}` paragraphs (`set_class()` edits the prefix);
  `neo_delete()` (the `handle_delete` hook) removes a `***` whole and
  makes a flush / poetry paragraph prose; `neo_typed()` (the `typed`
  hook, before a key goes in) applies `neo_typing_rule()` to the
  paragraph's plain text and replaces only a tail that is the same in
  the raw text, never with a character the host's `has_glyph()` lacks.
  The host (`neo_editor.h`, `neo_editor_set_host()`) is `editor_ui.cpp`:
  `neo_host_is_story()` (the chapter's kind, cached in `s_neo_kinds`),
  `neo_split_chapter()` (the new chapter's file and `book.json` first,
  via `neo_chapter_create()` with its HTML, then this chapter saved
  without the text), `neo_host_language()` (`library.json`
  `spellLanguage`, `neo_library_language()`, cached in `s_neo_langs`;
  both caches are dropped by `neo_show()`), `book_font_has_glyph()`.
  `neo_toggle_style()` (Ctrl+B / I / U, Ctrl+Shift+S, checked in
  `handle_editor_key()` before the Ctrl switch, so Ctrl+B is not the
  backlight in a NEO chapter): a line is points (markers between two
  content units) and units (code points, escapes, {...} tokens); the
  range gets the style, or loses it when all of it has it, and only the
  points whose toggles change are rewritten (asterisks last in a point,
  a lone `~` or `\` next to one escaped). Without a selection: an empty
  pair goes, at a closing marker the cursor steps over it, then the word
  at the cursor, else a marker pair with the cursor inside.
  Also `neo_goto_chapter()` (Ctrl+Alt+Up / Down and Ctrl+PgUp / PgDn
  in a NEO chapter; saves first) and `neo_insert_footnote()`
  (Ctrl+Shift+N).
- `neo_typing.cpp` (`neo_typing.h`): NEO's typing aids, ported from
  `typing-rules.js` on code points: dialogue dashes, sentence capitals
  and English "i", `--` / `...`, French narrow spaces, quotation marks
  by language (`QUOTE_STYLES`, the chapter's own guillemets winning as
  in `bookQuotes()`, but only this chapter's text). No editor calls.
- `neo_lib.cpp` (`neo_lib.h`): the library model, NEO's rules: chapter
  names (`chapter_name()`: kinds, numbering, Roman part numbers),
  new books (ids, files, shelf) and chapters (`<p><br></p>`, file
  first, then `book.json`), kinds, titles, darlings (add with 60
  UTF-16 units of anchor text each side; restore by NEO's
  `findDarlingPosition()` or at the end of the chapter). Opening a book
  adds chapter files with text that `book.json` neither lists nor
  names as removed, a `*.draftling-conflict.html` copy after its
  chapter as an unnumbered entry. No `.bak` files. Every id read from
  JSON is checked (`id_ok()`) before it becomes a path.
The browser (`editor_ui.cpp`, `neo_build_rows()`, `neo_browser_key()`,
`neo_activate()`; `s_neo_view` library / book / Darlings, rows in
`s_neo_rows[]` with `s_browser_count` 0) replaces the project's file
list; nothing can be created before `library.json` arrives. A NEO
project takes no other documents (`new_doc_dir()` refuses it, Alt+M /
Alt+C and the migration leave it out). Ctrl+S saves a chapter in
place; Ctrl+Shift+D (`neo_cut_to_darlings()`) writes the darling, then
cuts and saves; `project_of_path()` accepts deeper paths only in NEO
projects. Host test: `test/neo/run.sh` (conversion, JSON, and the
library on a temporary folder, ASan / UBSan) and `test/neo_edit/run.sh`
(the gestures on the real editor engine and the typing rules); run
both after changing any `neo_*.cpp`.

**New file.** `N` / `Ctrl+N` in either file browser (not in the
editor, where replacing the document would drop unsaved changes) raise
the format picker overlay (`s_newfmt_panel`,
`show_newfmt_prompt()` / `handle_newfmt_prompt_key()`): Markdown,
Fountain screenplay or plain text, chosen with Up/Down + Enter or the
M / F / T accelerators. A `newdoc_target_t` remembers where it was
raised (full-screen browser or split-mode in-pane selector)
so `newfmt_prompt_activate()` creates the untitled document in the
right place and then applies the format.

**Rename.** `F2` or `Alt+R` in either file browser opens the save-as name
overlay in rename mode (`show_rename_prompt()`, `SAVE_MODE_RENAME`; in
the list of projects it renames the project instead).
The overlay (like the format picker) is re-parented with
`lv_obj_set_parent()` onto the active screen each time it is shown,
since the browser and the editor are different LVGL screens.
`editor_rename_file()` renames the file and its `.<name>.meta`
sidecar, refuses to overwrite an existing file (a case-only change is
allowed), and re-points any open document with the old path at the
new one (taking the new extension's format). The UI rejects names
without a document extension, since the file would vanish from the
browser.

**Long file lists.** `s_browser_entries[]` holds the rows of the list
(already filtered; `s_browser_sel` indexes it), but only
`BROWSER_WINDOW` of them (100, 400 on resizable builds) exist as LVGL
buttons, from entry `s_browser_first` on: one button per file took
tens of seconds with 10,000 files and set off the task watchdog.
`browser_window_follow()` renames the buttons and scrolls by as much
when the selection or a finger comes near an end. So never map a list
child to an entry without `s_browser_first`, count rows with
`browser_row_count()`, and move the highlight with
`browser_highlight()`. NEO rows (`s_browser_count` 0) all exist.
`sd_card_list_dir()` packs the names into one block, `name` is a pointer
into it, valid until `sd_card_free_list()`. At most
`CONFIG_DRAFTLING_PROJECT_MAX_FILES` (1024) documents of a project are
listed, the first by name, plus its books; `file_limit_notice()` warns
once per opening of a larger one, and N, Alt+M and Alt+C refuse to add
to a full one. Saving an untitled document never is refused (the text
would be lost), and Git sync is not limited. Returning to the browser
shows the rows it already has (`browser_list_reuse()`) while
`sd_card_names_generation()`, which every `sd_card_*()` function that
adds, removes or renames a visible file changes, is the same. Code that
changes files by other means (Git sync, the web file server, Kermit, USB)
must set `s_browser_made_list = NULL` when it is done.

**Folder searches are slow.** FatFs looks a name up by reading the
folder from its start: with 3900 files 0.27 s, 0.86 s without the
read-ahead (see components/sd_card/). Replacing a file through a
temporary one next to it (two renames, two removals) does it about 13
times, so documents are saved through a journal instead. Small "key=value" files (the `.meta` sidecars,
`.project.meta`, `.projects.meta`) are therefore written in place with
`sd_card_update_file()`, and the sidecar only when it differs from what
the card holds (`editor_doc_t::meta_saved`). In a folder of 3896 files on
the FNK0104S a save went from 10.5 s to 0.4 s this way.

**File search.** `/` inside a project (`file_search_is_slash()`: the key
in the Latin layout the prompt types in) opens a search prompt in either
file browser (`s_fsearch_open`, `file_search_key()`, first in both
browser key handlers). The prompt is the browser's status text
(`browser_status_hint()`), so the list stays visible; each typed
character selects the first match from the row the search started at,
around the end of the list (`file_search_find()`,
`doc_name_contains()` in `doc_names.cpp`, ignoring case). Ctrl / Alt
combinations, F-keys, PgUp / PgDn and Home / End close the prompt and
then act on the selected file. Whatever leaves the browser must call `file_search_close()`, which
gives the keyboard layout back. Not in the list of projects or a NEO
library.

**Names from the text.** With F1 -> Settings -> Editor -> "New file name
based on content" (`s_content_name`, NVS `contentname`, off by default)
`show_save_prompt()` proposes `content_name()` for an untitled document:
`doc_name_from_text()` (`doc_names.cpp`: four words joined with `_`, at
most `DOC_NAME_FROM_TEXT_MAX` characters, from the first 16 KB) made
free with `project_free_file_name()`; without a usable word, and in
`editor_ui_save_all_docs()`, the name is `generate_default_name()`'s.
Host test: `test/doc_names/run.sh`; run it after changing
`doc_names.cpp`.

**Delete.** `Del` or `Alt+D` in either file browser deletes the
selected file (in the list of projects: the project, see Projects
above), but only when `git_sync_file_status()` reports
`GIT_SYNC_FILE_PUSHED`: the file's current content hashes to the same
blob as its entry in the last commit known to be on the server
(`refs/remotes/origin/<branch>` under the `path=` sub-tree). Any other
status (Git sync not configured, a sync running, file new or modified
since the last push) only puts the reason in the status bar, so a
deleted file can always be recovered from the repository history. A
safe file gets a Delete / Cancel overlay (`s_del_panel`,
`show_delete_prompt()` / `handle_delete_prompt_key()`, Cancel
preselected, re-parented onto the active screen like the rename
overlay); `editor_delete_file()` then removes the file and its
`.meta` sidecar, refusing while the file is open in a pane. The next
sync commits the deletion.

**Format SD card.** The F1 -> System & Storage row
`MENU_ITEM_FORMAT_SD` (letter `F`) opens a
picker rendered into `s_menu_list` like the "SD card via USB" one, with
the question in the menu header (`s_lbl_menu_hdr`, reset to
`MENU_HDR_TEXT` on close). Steps (`fmt_step_t`): `FMT_STEP_WIFI` keep /
erase the WiFi settings (skipped when none are configured; the
credentials are read here, before the card is wiped), then two
confirmations with Cancel preselected. `fmt_start()` refuses while SD
via USB is active, no card is mounted, or a Git sync is running; it
calls `editor_discard_all_changes()` so no auto-save writes the old
documents back, shows the busy message pop-up and runs `fmt_task()`:
`sd_card_format()`, then `wifi_manager_save_to_file()` (keep) or
`wifi_manager_forget()` (erase), then `esp_restart()` so nothing keeps
pointing at the deleted files (open documents, Git repository,
`git.cfg`).

**Save before a restart or a card hand-off.** Everything that restarts
the device or hands the card to someone else -- SD card via USB
(`commit_usb_msc_pending_mode()`), Sync via browser
(`kermit_start()`), the web file server
(`wifi_file_server_start_ui()`), a firmware update (`fwu_start()`),
"Restart now" after Settings changes (`restart_to_apply()`), factory
reset (`factory_reset_now()`) and Ctrl+Alt+D
(`switch_display_type()`) -- first calls `save_before(label, fn,
cancel)`. It returns true when no document is unsaved
(`unsaved_doc_cb()`: modified, not a book, an untitled one not empty)
or the card is already handed off; with auto-save on
(`s_autosave_s`) it saves every document (`editor_ui_save_all_docs()`,
untitled ones as drafts) and returns true. Otherwise it shows the
leave prompt with `EXIT_PURPOSE_ACTION` (two rows, `label` such as
"Save and restart", and Cancel) and returns false: the caller stops.
Save saves every document and calls `fn` again, which now goes
through; Cancel or a failed save calls `cancel` (SD card via USB
resets its pending mode). Format SD card is not gated: it discards the
changes, the files are about to go.

**Sync via browser.** The F1 -> Sync row `MENU_ITEM_KERMIT` (letter `B`,
only on boards with `CONFIG_DRAFTLING_HAS_KERMIT`; its label names
`context_project()`, "Sync via browser: <project>...", like the Git Sync
row) opens a
Start / Cancel picker rendered into `s_menu_list`, with the question in
the menu header (`s_kermit_picker_open`, `refresh_kermit_picker_items()`,
`kermit_picker_activate()`). `kermit_start()`
refuses while the card is handed off (`sd_handed_off_msg()`), no card is
mounted or a Git sync runs; then `save_before()` (see "Save before a
restart or a card hand-off" below), collapses a split, closes
every titled document (`editor_close_file()` on each, so stale buffers
cannot be written back over files the client replaces), forces the file
browser and calls `kermit_server_start()` (see `components/kermit/`)
with the folder of `context_project()` as the root (refused without a
project), so the client sees one project's documents and `git.cfg`.
On success it shows the message pop-up with `s_msg_kermit` set and
starts `s_kermit_usb_timer` (`kermit_usb_poll_cb()`, every 500 ms),
which follows `kermit_server_usb_connected()` through
`kermit_usb_state_t`: `KUSB_STARTING` (a 3 s grace for the computer to
enumerate the new USB serial port), `KUSB_WAITING` ("connect a USB
cable"), `KUSB_CONNECTED` (`KERMIT_BRIDGE_TEXT`, which points the user
at https://bridge.draftling.art/ -- github.com/clackups/draftbridge)
and `KUSB_LOST` (connection lost). `kermit_set_usb_state()` calls
`standby_set_inhibit()` with "state is CONNECTED", so the device sleeps
normally while no computer is connected. While `s_msg_kermit` is set
the pop-up is modal for the whole session: `show_msg_popup()` refuses
to replace it, and Enter, Esc or a tap calls `kermit_finish()`, which
deletes the timer, closes the pop-up, calls `kermit_server_stop()`,
clears the standby inhibit and refreshes the file list. `kermit_status_cb()` runs on the server task: it takes the
LVGL lock with a 200 ms timeout (Finished waits for that task while
holding the lock) and appends the progress line to the dialog text
(only in `KUSB_CONNECTED`).
All of it is compiled out without `CONFIG_DRAFTLING_HAS_KERMIT`.
`sd_handed_off_msg()` is the single guard for "the SD card belongs to
someone else" (SD via USB or the Kermit server) used by the editor, both
file browsers, Git sync, Draftbox and Format SD card.

**Hardware information.** The F1 -> System & Storage row
`MENU_ITEM_HWINFO` (letter `I`)
shows `build_hwinfo_text()` on the help screen (`show_hwinfo()`, which
shares `show_help_page()` and the key / touch handling with the help
page): the board name main.cpp passes in through
`editor_ui_set_board_name(BOARD_NAME)`, the chip (`esp_chip_info()`),
the radio co-processor where there is one (`editor_ui_set_coprocessor()`:
on the Tab5, m5stack_tab5.cpp passes the ESP32-C6's esp-hosted version read at
boot),
internal RAM and PSRAM heap totals / free space (`heap_caps_*`), the
PSRAM size (`esp_psram_get_size()`), the flash size
(`esp_flash_get_physical_size()`), `display_controller_name()`
(every display backend implements it; the Xteink and reTerminal Sticky
backends return the controller detected at boot), the touch controller
from the `DRAFTLING_TOUCH_*` flags, the panel resolution and text
area, the font set (Hack with `CONFIG_DRAFTLING_DISPLAY_HIDPI`, else
Greybeard), the SD card from `sd_card_get_handle()` and
`sd_card_get_fs_space()`, the connected keyboards (with the BLE
keyboard's address from `ble_keyboard_get_device_addr()`), the USB
device functions (`usb_msc_get_mode()` / `kermit_server_is_running()`,
"not available" without `CONFIG_DRAFTLING_HAS_USB_MSC` /
`CONFIG_DRAFTLING_HAS_KERMIT`) and the WiFi /
Bluetooth MAC addresses (`esp_read_mac()`).

**File information.** `Alt+I` in the editor (`show_editor_fileinfo()`,
the focused pane's buffer, unsaved changes included) or in either file
browser (`show_browser_fileinfo()`, the selected file read from the SD
card) shows `build_fileinfo_text()` on the help screen, like the
hardware information page: name, format, size in bytes, word /
paragraph / line / character counts (`counts_feed()`: a word needs a
letter or digit, a paragraph is a blank-line-separated block with a
word) and the Git status from `git_sync_file_diff()`, followed by the
project information (`build_projectinfo_text()`: name, document count,
total size, server / repository (`git_sync_get_remote()`: the
`repo_url` path without `.git`) / branch and `git_sync_project_status()`). In the
list of projects it shows only the project information.

**F1 menu levels.** The F1 menu is a tree (`menu_level_t`):

```
Settings...
Keyboard: <layout>        (only when more than one layout is active)
Sync...                   Synchronize: <project> / Connect a Draftbox
                          repository... / Sync via browser: <project>...
Connectivity...           WiFi... (Status, Connect to <SSID> | Disconnect,
                          Choose network...)
                          Bluetooth... (Status, Scan for keyboard; not
                          with CONFIG_DRAFTLING_NO_BLUETOOTH)
                          Web file server... (Start on WiFi <SSID>,
                          Start an access point "Draftling", Password:
                          <pw> | user-defined, Generate a new password,
                          Set your own password...; only with
                          CONFIG_DRAFTLING_HAS_WIFI_FILE_SERVER)
System & Storage...       Hardware information / SD card via USB /
                          Format SD card... / Files outside projects...
                          (only while documents lie in the root) /
                          Update firmware from SD card... / Update
                          firmware over WiFi... (only with a spare OTA
                          slot, letters `W` / `V`)
Open a book...            (the book browser, while a card is mounted)
Sleep now
Quit Draftling            (only with CONFIG_DRAFTLING_HAS_QUIT)
Help (F10)
Close menu (Esc / F1)
```

`refresh_menu_items()` builds the rows of `s_menu_level` into
`s_menu_items[]` (a `menu_item_t` per row, rows a board or the current
state does not offer left out), so code must map a row through
`s_menu_items[]`, never assume a fixed index. Every sub-level ends with
"Back (Esc)"; `menu_enter_level()` / `menu_go_back()` keep the parent's
selection on `s_menu_sel_stack[]`. Esc goes up one level (closing the
menu on the top level), F1 closes it from any level; "Close menu" is the top
level's counterpart of the sub-levels' "Back (Esc)" row.
Ctrl+G and Sync -> Synchronize (`start_project_sync()`) connect WiFi
first when it is down (`wifi_connect_async()`, as Ctrl+W does) and
leaves the project in `s_sync_after_wifi`; `sync_wifi_done()`, called
from `wifi_state_cb()` / `wifi_connect_task()`, starts the sync on
CONNECTED and drops it on failure. A connection started this way is
`s_sync_wifi_owned`: `sync_wifi_settle()` disconnects it once no sync
waits (WiFi, the save prompt) or runs -- from `sync_wifi_done()`, the
sync save prompt and `git_sync_cb()`'s final state (via
`lv_async_call()`) -- and `s_sync_wifi_quiet_off` keeps the Git summary
in the status bar; Ctrl+W, the WiFi menu, Draftbox, the firmware
update and the web file server call `sync_wifi_disown()`, which leaves
the connection up. `sync_project()` never saves
silently: while a document of the project has unsaved changes
(`project_unsaved_docs()`, both panes; untitled documents and other
projects' are not synced and do not count) it raises the leave prompt
with `EXIT_PURPOSE_SYNC` (`show_sync_save_prompt()`, the project in
`s_sync_prompt_project`): two rows, "Save and sync" / "Save both and
sync" and "Cancel (do not sync)" (the "without saving" row hidden, the
panel moved onto the active screen, since Ctrl+G also works in the
browser and the menu). Save saves those documents and calls
`sync_project()` again; the check runs before the WiFi connection and
again when it is up. The header
(`s_lbl_menu_hdr`) names the level's path (`menu_level_header()`).
Pickers rendered into `s_menu_list` (WiFi scan, SD card via USB, Sync
via browser, Format SD card) return to the level they were opened from.
`show_menu()` always starts on the top level.

**F1 menu letter keys.** `menu_item_hotkey()` in `editor_ui.cpp` gives
the letter (resolved with `kb_layout_shortcut_char()`, no Ctrl / Alt /
Win) that picks a row on its level; `handle_menu_key()` activates the
row (`K` only moves the highlight to the keyboard-layout row).
`list_mark_hotkey()` paints the first occurrence of the letter (either
case) in the row's label: there is no bold font, so
`menu_hotkey_draw_cb()` (`LV_EVENT_DRAW_MAIN_END` on the row label)
redraws the letter 1 px to the right, following the circular-scroll
offset of an overflowing `lv_list` label (read from
`lv_label_private.h`). Make sure the letter still occurs in the label
when a label changes.

**Settings** is the first item in the F1 menu. It is a tree like the
F1 menu (`settings_level_t`, rows `settings_item_t` in
`s_settings_items[]`, `settings_enter_level()` / `settings_go_back()`,
header `s_lbl_settings_hdr`):

```
Editor...     Base font size, Append-only editing, Suggest character
              names, Capitalize scene headings (Fountain, NVS
              `scenecaps`, off by default: `handle_editor_key()`
              translates a key with Caps Lock forced on while the
              format's `caps_at_cursor` hook -- `ftn_caps_at_cursor()`,
              the cursor line classified with a letter inserted at the
              cursor -- says it would land in a Scene Heading), Use
              keyboard.json (HAS_MATRIX_KBD, NVS `kbdjson`, see
              components/matrix_kbd/), Typewriter scroll (off / 30 /
              50 / 70 % / bottom, NVS `typewriter`, see below), Cursor
              on opening (where left / where last saved /
              end of document, NVS `openpos`, `editor_set_open_position()`:
              the sidecar's `cursor=` / `saved_cursor=`, written on every
              save; a reload of the file a document shows keeps its
              cursor), Remember keyboard layout per file (NVS
              `filelayout`, off by default; see components/kb_layout/),
              New file name based on content (NVS `contentname`, off by
              default, see "Names from the text"),
              Auto-save when typing pauses (off / 2 / 10 /
              30 / 60 s, NVS `autosave`, off by default: every key,
              `process_key_event()` -> `autosave_note_input()`,
              restarts `s_autosave_timer`; when it fires,
              `autosave_timer_cb()` saves every modified titled
              document (`editor_doc_save()`, no status message) and
              pauses; it waits another period while the card is
              handed off, a Git sync runs or the leave / sleep prompt
              is open), Hide status bars while typing, Show status
              bars after idle (15 / 30 / 60 / 120 s, only while hiding)
Display...    Backlight, Resolution (DRAFTLING_DISPLAY_RESOLUTIONS,
              restart to apply), Color theme, Anti-aliased text (color
              builds, NVS `fontaa`, on by default on HIDPI builds, off
              on the others, applied at once:
              `glyph_aa_set_enabled()`), Orientation, Rotate 180
              (with DRAFTLING_DISPLAY_HOST_ROTATE: as the screen /
              landscape / portrait and Rotate 180, applied at once by
              the host), Invert display, 2x scale, Rounded screen
              corners (at once on color builds, else restart to
              apply), Refresh (standard / fast, restart to apply,
              DRAFTLING_DISPLAY_FAST_REFRESH_OPTION boards whose
              panel has it, `display_fast_refresh_supported()`),
              Screen margins... (Left, Right, Top, Bottom)
Keyboard...   Active layouts
System...     Standby timeout, Factory reset
```

**Writing timer and word goal.** `Ctrl+T` in the editor or either
file browser opens the picker (`s_pt_panel`, `show_ptimer_prompt()` /
`handle_ptimer_prompt_key()`): 15 / 25 / 50 minutes, or "Word goal: N
words" (`PTIMER_ROW_WORDS`; digit keys, matched by HID usage so they
work on every layout, edit the figure from any row, the first one
replacing it; Backspace deletes), plus "Stop the timer" / "Stop the
word goal" while one runs. The last pick is preselected (NVS `ptimer`
= minutes, default 25; `wgoal` = goal, u32, default 1000; `ptkind` =
which of the two). Only one runs at a time (`s_pt_kind`).
`ptimer_start()` sets `s_ptimer_strip` (2 px, 4 px with
`CONFIG_DRAFTLING_DISPLAY_HIDPI`, divided by the 2x scale), and the
editor and browser screens lay out in `CONTENT_W` (`SCR_W` minus the
strip); `ptimer_relayout()` re-applies it to the bars, the file list
and the panes. The line (`s_pt_bar`) is on `lv_layer_top()`, so it
shows on every screen; `ptimer_timer_cb()` grows it from the top (on
e-paper in 30 s / 2 % steps, each followed by `lv_refr_now()` with the
typing clip reset), blinks it for 5 s when the time is up or the goal
is reached, then `ptimer_stop()` gives the strip back.
`standby_set_idle_inhibit()` is held while it runs. Word goal progress
(`wg_scan()`, `wg_progress()`) is the net number of words added to the
open documents since the start: each document (keyed by
`editor_doc_t *` and `editor_doc_epoch()`, which changes when the text
is replaced as a whole) gets a baseline word count when first seen,
the Alt+I definition (`counts_feed()` over `editor_doc_text_parts()`,
without moving the gap); a document closed or replaced keeps its words
in `s_wg_frozen`. A document whose `editor_doc_generation()` changed
is recounted from the 1 s tick once typing pauses for 2 s, and every
15 s during continuous typing on documents up to 512 KB. The same
count runs during a timer. The picker's header is "Start a writing
sprint" while none runs, and its "Show word count" checkbox
(`PTIMER_ROW_WCOUNT`, `s_pt_show_words`, NVS `ptwcount`; Enter or
Space toggles it, the picker stays open) makes `update_title_bar()`
show the sprint's count after the layout tag (`sprint_title_words()`,
-1 = none; `ptimer_update_title()` from the tick) and keeps the bars
from hiding while typing (`bars_may_hide()`). Code that sizes editor
or browser widgets must use `CONTENT_W`, not `SCR_W`.

**Typewriter scroll** (`s_typewriter_pct`): `refresh_active_pane()`
puts the cursor's visual row at `typewriter_target()` (centred on that
share of the pane, or with `TYPEWRITER_BOTTOM` its lowest whole row;
measured on the pane as it is with the status bars shown, so it stays put
when they hide) through `pane_set_view()`: `pane_t::top_px` within the
scroll line, `lead_px` as blank space above line 0. When the pass did
not lay out enough lines above the cursor it runs further passes from
higher up to measure them. `ensure_cursor_visible()` does nothing
while `typewriter_active()` (not in books). A touch drag pans by pixels
(`typewriter_pan()`) and holds the view (`pane_t::tw_hold`) until the
cursor moves or a key reaches the editor.

**Hide status bars while typing** (`s_hide_bars`, NVS `hidebars`, on
by default; idle seconds `s_bars_idle_s`, NVS `barsidle`, default 30):
`handle_editor_key()` hides the editor screen's title / status bar
widgets after each key (`bars_typing_begin()` / `bars_typing_end()`,
made transparent with style opa, since other code toggles their
HIDDEN flag) and restarts `s_bars_timer`; the timer and every
`set_status_with_timeout()` call bring them back (`bars_show()`).
`bars_may_hide()` keeps them while the sprint word count is shown and
while any active layout's input method types through the status bar
(`status_ime_layout()`: `ime_uses_status()` -- kana, pinyin,
Taravinyas, Telugu RTS -- of `kb_layout_ime_of()` for each active
layout; the Settings row then reads "on (not with <tag>)", and
turning such a layout on in Active layouts shows hidden bars).
`EDITOR_Y` / `EDITOR_H` follow `s_bars_hidden` (full screen while
hidden). `bars_relayout()` re-runs `layout_panes()` and shifts each
pane's view by the distance its top edge moved, in pixels
(`bars_shift_view()`), so the text stays where it is: lines above the
scroll line come in (their heights measured by rendering from them,
`bars_measure_line()`, with `s_no_autoscroll`) or rows go out above
the top, via `pane_t::top_px` with `top_px_free` set (not a whole
number of rows, so `refresh_active_pane()` keeps it). At the top of
the document the remaining gap is `pane_t::lead_px`, blank pixels
above the first line. Both reset with the next line scroll. A cursor
row that would fall below a shrinking body is scrolled into view. On e-paper a key that hides the bars drops the typing
fast-path clip so the whole changed area is refreshed.

**Backlight** (NN%) is only on boards with
`CONFIG_DRAFTLING_DISPLAY_HAS_BACKLIGHT` (the value is persisted in NVS
under the `editor` namespace and applied at boot via
`display_set_backlight()`; default 50%), color theme only on
`CONFIG_DRAFTLING_DISPLAY_COLOR`, invert only on
`CONFIG_DRAFTLING_DISPLAY_CAN_INVERT`. **Rotate 180** is the live
toggle on `CONFIG_DRAFTLING_DISPLAY_CAN_ROTATE` boards
(`SET_ITEM_ROTATE`) and the restart-to-apply "Display upside down"
setting elsewhere (`SET_ITEM_UPSIDE_DOWN`, see the "Display upside
down" section below). The orientation, restart-to-apply rotate, 2x
scale and margin rows (see the "Screen margins" / "Display
orientation" sections) are persisted immediately but only take effect
after a restart, hence the "(restart to apply)" suffix on their
labels; leaving the Display level with any of them changed
(`s_restart_needed`) raises the "Restart now to apply changes" prompt
(`s_restart_confirm_open`); "Keep editing" goes back to the Settings
top level without asking again. The maximum document size, a
read-only value, is shown on the Hardware information page.
Picking a new color theme does NOT reboot the device:
`rebuild_screens_for_theme()` deletes every screen / overlay /
screen-bound timer, re-runs `init_styles()` under the new palette,
calls `build_screens()` again and restores the screen the user was
on (in Settings: the level, selection and pending restart). The
persistent state (open document, NVS-backed font size / theme /
backlight / standby timeout) survives the rebuild.

Host test: `test/host/run.sh` builds `projects.cpp` natively (stub
ESP-IDF headers, the SD card a temporary folder) and checks the root
documents, the ignore list and the migration; run it after changing
`projects.cpp`.

Public API: `editor_init()`, `editor_open_file()`, `editor_save_file()`,
`editor_rename_file()`, `editor_get_format()` / `editor_set_format()`,
`editor_ui_init()`, `editor_ui_handle_key()`, `editor_find()`,
`editor_replace_range()`, `md_parse_line()`, and many
cursor/selection/clipboard helpers.

**WYSIWYG rendering.** Body lines are displayed with their Markdown
applied, not as raw text. `build_line_view()` in `editor_ui.cpp` turns
each raw line into the label's display text plus a `line_view_t`:
heading / blockquote / code-fence markers, the markers around inline
spans and a `---` rule are hidden, the bullet marker is replaced by a
drawn dot (filled circle / hollow circle / square by nesting level),
a hard line break (an unescaped trailing `\`, or the last of two or
more trailing spaces, on a paragraph / blockquote / list line) is
replaced by a drawn return arrow (`DECO_BREAK`, also on the cursor
line, 1:1 like the bullet), and tabs expand to four spaces. The line holding the focused pane's
cursor is built with `reveal = true`: its markers stay visible so they
can be edited (live preview), but its styling is still drawn. The
per-line `lv_label` is kept -- its letter-position / hit-test and
native text-selection APIs drive the cursor, selection and touch code
-- and the styling is painted over it by `line_deco_draw_cb()`
(`LV_EVENT_DRAW_MAIN_END`) from row segments computed by
`layout_line_decorations()` once per re-render. There are no bold or
italic font assets: bold redraws each glyph 1 px to the right (2 px on
fonts with a line height >= 40), italic blanks the glyph cell and
redraws it as 4-row horizontal bands shifted progressively right above
the baseline (clipped via the layer's `_clip_area`), strikethrough is a
bar at x-height, inline code a 1 px box, and headings are also bold.
Because the display text can differ from the raw line,
`line_view_t::d2r` maps each display character to its raw byte offset;
cursor placement, partial selection and `ui_point_to_offset()` go
through `view_raw_to_disp()` / `view_disp_to_raw()`, never through
character counts on the raw line. The render cache compares the view's
styling flags as well as the display text, since hidden markers can
make two differently-styled lines display the same text. The e-paper
typing fast path (`capture_typing_pre_state()`) only applies to lines
with no styling at all (the format's `line_is_plain` hook), because typing a
closing marker restyles characters left of the cursor.

The editor stores text as **UTF-8** internally. `editor_open_file()`
inspects the leading bytes of each file for a Unicode BOM and
transcodes on the fly so that files saved from desktop editors render
correctly:

| BOM bytes          | Encoding   | Handling                          |
|--------------------|------------|-----------------------------------|
| `EF BB BF`         | UTF-8      | BOM stripped, rest stored as-is   |
| `FF FE`            | UTF-16 LE  | `transcode_utf16_file()`          |
| `FE FF`            | UTF-16 BE  | `transcode_utf16_file()`          |
| (none)             | UTF-8      | Stored as-is                      |

Without this conversion a UTF-16 file (Windows Notepad still defaults
to "Unicode" = UTF-16 LE for many scripts) would arrive as alternating
text bytes and `0x00`/`0x05` filler, and Hebrew / Cyrillic / CJK runs
would render as random Latin-1 glyphs. The transcoder decodes UTF-16
surrogate pairs into single supplementary-plane codepoints, replaces
unpaired surrogates with U+FFFD, and silently drops the CR (U+000D)
half of Windows CRLF line endings.

**Help.** `F10` in the editor, either file browser, or the F1 menu's
"Help" item opens a scrollable help screen (`s_scr_help`,
`show_help()` / `handle_help_key()` / `close_help()`). A
`help_origin_t` records whether it was opened from the editor, the
full-screen browser or the split-mode in-pane selector, which picks
the shortcut list and where Esc / Enter return to. In the editor the
page also lists the focused document's formatting syntax, taken from
its `editor_format_t` (`help_title` and the `{ NULL, NULL }`-terminated
`help` rows), so each format keeps its cheat sheet in its own file.
Rows are word-wrapped by hand (`help_row()`) with a hanging indent so
the descriptions stay in their column on narrow panels.

**Double-tap** (touch boards) selects the word under the finger
(`editor_touch_event_cb()`): a click counts as the second tap when its
press began within `TOUCH_DOUBLE_TAP_MS` (400 ms) of the previous
click's release and within `TOUCH_DOUBLE_TAP_PX` of it (12 px, 24 px on
`CONFIG_DRAFTLING_DISPLAY_HIDPI` boards). Timing from press, not
release, keeps the finger's dwell time out of the window.

Editor shortcuts include `Ctrl+F` (Find) and `Ctrl+H` (Find +
Replace). Both open a modal overlay; in Find+Replace mode, `Tab`
switches between the Find and Replace fields, `Enter` jumps to the
next match (wrapping at end-of-document), and `Ctrl+Enter` replaces
the current match and advances to the next.

The keyboard layout is cycled with `Ctrl+L` or, equivalently, with
`Win+Space` (the GUI modifier plus HID keycode 0x2C); both call
`kb_layout_next()` from `handle_editor_key()`.

`Ctrl+P` (and the F1 menu's "Sleep now" item) enters deep sleep via
`standby_enter_sleep()` through `leave_or_ask()`, "Quit Draftling"
`standby_quit()` the same way: when any open document has unsaved
changes (`unsaved_doc_count()`, both panes and a document left open by
Ctrl+1) the exit/sleep overlay comes first (`show_leave_all_prompt()`;
the LVGL objects of the Esc prompt, relabelled, saying when it is not
only the focused document). "Save" (`leave_save_all()`) saves every
titled document; an untitled one in a pane gets the focus and the name
prompt, and the user repeats the action; one no pane shows becomes a
draft. When a save fails nothing is left. "Without saving" calls
`editor_discard_all_changes()`, so the pre-sleep auto-save has nothing
to persist. From the F1 menu the item first `close_menu()`s so the
overlay is drawn on the screen below. `Ctrl+P` works the same in the
full-screen file browser. The Power button (`editor_ui_request_sleep()`)
asks only in the editor: elsewhere there may be no keyboard to answer
with, and the pre-sleep auto-save covers the documents.

The editor UI supports a two-pane **split screen** built
on the multi-document engine. `editor_ui.cpp` wraps the per-pane UI
state (container, cursor, logo, line-label / selection-rect arrays,
render caches, bound `editor_doc_t`, and pane geometry x / w / y / h)
in a `pane_t` struct held in a fixed `s_panes[EDITOR_MAX_PANES]`
(EDITOR_MAX_PANES = 2) pool, mirroring the `editor_doc_t` aliasing
pattern in `editor.cpp`: macros alias the historical widget globals
(`s_cont_edit`, `s_cursor`, ...) to `s_rp->...` where `s_rp` is the
currently rendered pane. `pane_bind()` / `pane_bind_focus()` point
`s_rp` and the engine's active document at a pane before drawing or
handling a key. `editor_ui_refresh()` loops the active panes
(unfocused first, focused last) calling `refresh_active_pane()` for
each, then updates the title / battery once. The split layout is
driven by `split_mode_t` (SPLIT_NONE, SPLIT_HALF, SPLIT_LEFT_2_3,
SPLIT_LEFT_1_3 -- read "LEFT" as "first pane"); `recalc_pane_geometry()`
splits along the display's long axis: left/right (vary x / width, full
height) in landscape, top/bottom (vary y / height, full width) in
portrait (`display_orientation_is_portrait()`), with `s_pane_divider`
the 1 px rule between them. Shortcuts: `Ctrl+1` single pane
(`SPLIT_NONE`), `Ctrl+2` equal split (`SPLIT_HALF`), `Ctrl+3`
first-pane-2/3 then toggling to 1/3 (`editor_ui_cycle_wide_split()`),
`Ctrl+4` swap the two panes' documents (`editor_ui_swap_panes()`:
exchanges `doc`, the saved view, `top_px` / `lead_px` and the scan caches
between `s_panes[0]` and `[1]`, keeps the geometry, clears both render
caches and moves `s_focus` with the document, binding it directly since
`pane_bind()` would capture the live view into the wrong pane),
`Ctrl+Tab` move focus between panes (`editor_ui_focus_other_pane()`). Digit HID keycodes (1 = 0x1E,
2 = 0x1F, 3 = 0x20, 4 = 0x21) and `KB_KEY_TAB` are matched before the a..z Ctrl
switch in `handle_editor_key()`. `Ctrl+1/2/3/4` also work from both file
browsers: `handle_browser_key()` (full-screen) applies the mode and, if
that enables a split, switches straight to the editor so the layout is
visible immediately (`Ctrl+O` in a pane then picks its file);
`handle_inpane_browser_key()` (the split-mode overlay) closes the
overlay and re-applies the mode via `editor_ui_apply_split_mode()`,
which repaints and hands key routing back to `handle_editor_key()` --
`Ctrl+1` from there is how the user collapses a split entered by
mistake (a split editor shows this overlay, not the full-screen
browser, on Esc). While split, the file browser
(`Ctrl+O`) targets the focused pane via `open_into_pane()`, so each
panel opens a file for itself (focus a pane, then `Ctrl+O`); opening
the same path in both panes shares one refcounted buffer (two views of
one document). Enabling a split acquires a fresh untitled document
into pane 1; collapsing keeps it open in the background. The split
mode persists in NVS (`editor` namespace, key `split`) via
`save_split_to_nvs()` / `load_split_from_nvs()` and is restored at the
end of `editor_ui_init()` (only the layout is restored, not the open
documents, matching the existing boot-to-file-browser behavior).
Auto-save, the standby pre-sleep callback, and `Ctrl+G` git-sync all
iterate every open document via `editor_doc_foreach()`.

`Esc` in the editor leaves to the file browser. When the document has
unsaved changes it instead opens a small modal overlay (`s_exit_panel`,
handled by `handle_exit_prompt_key()`) offering three choices --
"Save and exit", "Exit without saving" and "Cancel (keep editing)" --
navigated with `Up`/`Down` and confirmed with `Enter`; `Esc` inside
the dialog cancels. For an untitled document, "Save and exit" first
opens the save-as prompt so the user can name the file.

The title bar shows `L %d/%d` (current line / total lines) on every
build; on non-EPD targets the column counter is appended as well.

The bottom status bar of both the editor and the file browser
displays a small Wi-Fi icon (`components/editor/wifi_icon.c`) in the
right corner whenever `wifi_manager_is_connected()` is true. The base
Greybeard fonts cover U+0020-U+00FF plus a few currency / numero
glyphs, which excludes the U+1F6DC "wireless" pictograph, so the
icon is rendered from a small embedded LVGL `LV_COLOR_FORMAT_I1`
image instead of as a font glyph. Two pre-baked descriptors are
exposed (black-on-transparent for the default theme and
white-on-transparent for `CONFIG_DRAFTLING_EPD_BLACK_BACKGROUND`).

A second pair of descriptors (`wifi6_icon_black`/`wifi6_icon_white`)
stacks a small "6" digit above the same Wi-Fi glyph. `update_wifi_icons()`
in `editor_ui.cpp` switches to that variant -- and re-centers the icon
vertically, since it is taller -- whenever `wifi_manager_has_global_ipv6()`
is true, i.e. the WiFi network is IPv4/IPv6 dual-stack. See
`components/wifi_manager/` above for how that flag is derived.

### components/fonts/

Custom LVGL bitmap fonts in two sets, named by the screens they are
for rather than by typeface, since each set also carries glyphs from
other fonts (Noto Sans Mono, the CJK pixel fonts, Noto Sans Tamil):

- the **low-res** set, `lowres_NN.c` / `lowres_<script>_NN.c`,
  `lowres.c`, `include/lowres.h`, `lowres_init()`: standard-density
  boards, Latin and the European scripts from the **Greybeard**
  typeface;
- the **hi-res** set, `hires_NN.c` / `hires_<script>_NN.c`,
  `hires.c`, `include/hires.h`, `hires_init()`: high-density boards
  (`CONFIG_DRAFTLING_DISPLAY_HIDPI`), Latin and the European scripts
  from the **Hack** typeface at larger native sizes instead of
  upscaling the framebuffer.

The Tamil blobs follow the same names (`tamil/tamil_lowres_NN.bin`,
`tamil/tamil_hires_NN.bin`). These files were called `greybeard_*` and
`hack_*` until the font sets gained other typefaces. See the dedicated
section below for the full creation process.

### components/git_sync/

A minimal but real **native Git client**. It keeps a genuine commit
history under `<sdcard>/.git` and exchanges objects with the remote over
the standard smart HTTP protocol (`gitprotocol-http`): `info/refs`,
`git-upload-pack` (fetch) and `git-receive-pack` (push), pkt-line
framing, packfile v2 transfer. No host-specific REST API is used, so any
standard Git HTTP host works. Configuration (`repo_url`, `branch`,
`token`, `username`, `path`, `author_name`, `author_email`) is read from
`<project>/git.cfg`: every project folder is synced on its own (its
history in `<project>/.git`), and every public call takes the project
folder (`git_sync_start(project_dir, dir)`, `git_sync_is_configured()`,
`git_sync_file_status()`, `git_sync_file_diff()`,
`git_sync_draftbox_connect()`). `git_sync_start()` loads the project's
config into `s_cfg`, which the sync task reads; the other calls load a
heap copy (`load_config()`), so they never disturb a running sync.
`git_sync_project_status()` checks a whole project in one pass, and
`git_sync_get_project_dir()` names the project of the running / last
sync. User-facing docs: `docs/git-sync.md`.

Source layout (all in-tree, no managed components):

- `git_sync.cpp` -- config parsing, the sync task, the working-tree
  file filter (`is_doc()`: `*.md`, `*.fountain` and `*.txt`), and the orchestration
  (advertise -> clone -> local commit -> fetch -> fast-forward/rebase ->
  three-way merge -> checkout -> push). Keeps the historical public API.
- `git_util.c` -- oids, growable `git_buf`, SHA-1 (Mbed TLS / PSA),
  streaming zlib via the ROM miniz (`tinfl_*` / `tdefl_*` from
  `esp_rom/include/miniz.h`): `git_zreader` inflates from a FILE
  through a 32 KB window, `git_zwriter` deflates into a FILE, and
  `git_reader` is a pull source (memory, FILE, object stream).
  `git_zreader_finish()` positions the FILE right after the stream:
  tinfl's bit buffer may have read whole bytes past its end, which are
  given back from `m_num_bits` (miniz 1.x does not do that itself; the
  host test of a real pack failed without it).
- `git_odb.c` -- repo layout, loose object store, refs, tree/commit
  parse+build, subtree splicing, merge-base and reachability walks.
  Object payloads are streamed: `git_odb_stream_*` (read),
  `git_odb_writer_*` (write; hashed and deflated into `.git/tmp`, then
  renamed into place), `git_odb_hash_file()`, `git_odb_write_file()`
  and `git_odb_read_to_file()` (atomic, via a hidden `.dtmp`).
  `git_odb_read()` / `git_odb_write()` hold an object in RAM and are
  only for trees and commits. `git_repo_clean_tmp()` empties
  `.git/tmp` at the start of each sync.
- `git_pack.c` -- packfile v2 reader (incl. OFS_DELTA / REF_DELTA and
  delta application) and a non-delta packfile writer, both streaming.
  A delta's base is kept in RAM up to 256 KB (`DELTA_BASE_RAM_MAX`),
  else in a scratch file that copy instructions seek into; the result
  goes straight into an object writer.
- `git_net.c` -- pkt-line framing and the `esp_http_client`-based
  transport (`info/refs`, `git-upload-pack`, `git-receive-pack`), HTTP
  Basic auth. The upload-pack response is written to a scratch file
  (`<pack>.resp`) and the packfile demultiplexed out of it into
  another, so no part of it is held in RAM. Every request goes through `http_open()`, which prefers
  the server's `AAAA` record (`esp_http_client_config_t::addr_type =
  HTTP_ADDR_TYPE_INET6`) whenever `wifi_manager_has_global_ipv6()` is
  true, and transparently retries with default (`A`-or-whatever)
  resolution if that connection attempt fails -- esp-tls's address
  family hint is a hard filter, not a preference, so there is no
  automatic fallback lower in the stack.
- `git_merge.c` -- flat three-way tree merge with a diff3 line merge;
  overlapping edits are written with `<<<<<<< / ======= />>>>>>>`
  markers and **committed as-is** (never discarded). The three versions
  of a conflicting file and the merged result are scratch files in
  `.git/tmp`. `common_ends()` streams the files to skip the bytes all
  three share at the start and at the end (whole lines; the tail keeps
  a `SUFFIX_MARGIN` of 64 lines); only the middle gets a line table: a
  64-bit hash and an offset per line, all that is kept in RAM. Lines
  are aligned by Myers' O(ND) diff in linear space (`diag()`, after
  gnulib's diffseq.h, with GNU's "too expensive" cut-off,
  `DIFF_TOO_EXPENSIVE`), then `compact()` puts the alignment in git's
  canonical form (xdl_change_compact(): a block of changed lines slides
  along equal lines to the lowest spot facing a change in the other
  text, else to the bottom). Without that step the two sides could
  describe one edit differently and conflict for nothing; with it,
  host tests against `git merge-file` agree on every random case.
  There is no line limit; if the tables do not fit in memory the file
  becomes a whole-file conflict. `git_diff_line_counts()` (Alt+I) uses
  the same diff on hashes of the whole texts.

Host test: `test/host/run.sh` builds this component for the host
(stub ESP-IDF headers, the SD card as a folder, `esp_http_client`
replaced by `git http-backend` against a real bare repository) and
runs whole syncs; run it after changing anything here.

Convention: a `const git_oid *` parameter that represents an optional
commit/tree ("no parent", "no base", "not cloned yet") is passed as a
literal `NULL`, not a pointer to a zero-filled `git_oid`. Every function
taking such a parameter must guard with `!oid || git_oid_is_zero(oid)`
(`git_oid_is_zero()` itself does not null-check its argument). Missing
that guard in `commit_tree_oid()` crashed a first-ever sync of an empty
repo with no local files -- `have_head` was false on both sides, so
`subtree_for_commit(NULL, ...)` was reached in the normal course of
things, not just on a malformed repo.

Behaviour:

- The working tree is the flat set of `*.md`, `*.fountain` and `*.txt` files
  in the project folder. An
  optional `path=` maps that set onto a sub-tree of the repository (the
  rest of the repo tree is preserved across commits).
- First sync clones full history; later syncs send `have` lines so the
  server returns a minimal pack.
- Divergent histories are rebased commit-by-commit onto the remote tip.
  Conflicts are committed with markers; the commit message gets a
  `[draftling] N conflict(s)` note. On `GIT_SYNC_SUCCESS` the editor
  UI reloads every open document of the project (`editor_reload_path()`,
  both panes) -- except one edited while the sync ran, which keeps its
  text (reloading threw that typing away) and is named in the summary.
- Push is a fast-forward ref update; a race (remote moved mid-sync) is
  reported and the user re-syncs. When the remote branch does not
  exist yet (brand-new / empty repo), the push's "old oid" baseline is
  the all-zero oid, matching git's smart-HTTP convention for creating
  a ref; `do_sync()`'s push-trigger condition compares `local_head`
  against that same baseline (`remote_baseline`), not against
  `remote_sha` unconditionally -- comparing against `&local_head`
  itself in the no-branch-yet case, as an earlier version did, is
  trivially always "equal" and silently skips every push to an empty
  remote.
- Wall-clock for commit timestamps comes from a best-effort SNTP query
  (`esp_netif_sntp` against `2.pool.ntp.org`) attempted exactly once per
  boot (`ensure_time()`, bounded to a 6 s wait), floored at 2025-01-01
  if `time(NULL)` still reads earlier than that when a commit is made.
  This must run unconditionally every boot rather than being skipped
  whenever `time(NULL)` already looks "plausible" (> 2025-01-01):
  ESP-IDF's system clock is backed by the RTC timer domain, which
  keeps ticking through deep sleep (using the internal RC oscillator
  on boards with no external 32kHz crystal, which drifts), so on wake
  it already reads a plausible-looking but possibly drifted time --
  skipping the sync in that case means SNTP would never actually
  correct it after the device's very first boot.

**Full-tree projects** (`git_sync_set_full_tree_cb()`, `s_cfg.full_tree`;
the editor's NEO projects): the working tree is every file in every
folder of the project (`full_list_worktree()`, depth
`FULL_TREE_DEPTH`), except `git.cfg` at the top and names starting with
a dot at any depth (`full_path_ignored()`). Trees are flattened to path
lists (`git_tree_flatten()` / `git_tree_from_paths()` in `git_odb.c`)
and merged per path (`git_merge_path_lists()` in `git_merge.c`): a file
changed on both sides is not line-merged; the server's version keeps the
path and the local one is added as `<stem>.draftling-conflict.<ext>`
(`FULL_TREE_COPY_TAG`); a file deleted on one side and changed on the
other keeps the changed version. Checkout (`full_checkout()`) creates and prunes folders.
Host test case 15 covers it.

Scope limits: one branch, no tags/submodules/signing, no shallow clone,
flat `*.md` / `*.fountain` / `*.txt` working tree only (but for
full-tree projects), HTTP Basic auth only (no SSH).

Public API: `git_sync_init()`, `git_sync_start()`,
`git_sync_get_state()`, `git_sync_is_configured()`,
`git_sync_get_last_error()`,
`git_sync_file_status()` (local-only check whether a file's current
content is in the last commit known to be on the server; used by the
file browser's delete command), `git_sync_file_diff()` (the same
check on given content -- an editor buffer -- plus the lines added /
deleted against the server's copy via `git_diff_line_counts()` in
`git_merge.c`; used by the Alt+I file information page),
`git_sync_draftbox_connect()`.

The long steps count in the status text (`notify_count()`, at most every
2 s): storing the worktree's files, writing and unpacking a pack, and
the checkout.
`git_odb_write_file()` opens the document once for hashing and storing,
and `git_odb_writer_finish()` tries the rename first and looks for the
object or makes its folder only when that fails: every path lookup on
the card costs time.

Status and error messages name the server by the host part of
`repo_url` (`remote_host()`: "Contacting github.com...", "Pushing to
github.com..."), never the word "remote".

**Draftbox.** `draftbox.c` is a client for the token-exchange API of
Draftbox (github.com/clackups/draftbox): `POST
https://<site>/api/v1/token-exchange` with `{"password":"<8 digits>"}`
returns `token`, `name`, `access`, `user`, `repository`, `cloneUrl`,
`branch` and `expiresAt` (404 `invalid_password`, 429
`rate_limited`). A null `cloneUrl` or `branch` means a global token
(not bound to one repository); it is rejected with "global token, use a
repository-specific one". A *missing* `branch` key (a server that
predates the field) is accepted and just writes no `branch=` line. It carries its own tiny
flat-object JSON reader -- ESP-IDF v6 no longer bundles cJSON.
`git_sync_draftbox_connect()` (blocking; the editor calls it from a
worker task) validates the input, makes the request, and only on
success rewrites the project's `git.cfg`: `repo_url`, `token`, `username`
and `branch` come from `cloneUrl`, `token`, `user` and `branch`
(`username=` / `branch=` are written only when the server sends a
non-null value -- `branch` is a newer field that older servers omit);
any old `path` line is dropped; every other line is kept; values with
control characters are rejected so they cannot inject extra keys; and
the config is re-parsed in memory. When the repository URL
changes it also deletes `refs/remotes/origin/<branch>`, which
described the previous server, so `git_sync_file_status()` does not
report files as safely pushed to the new one. `git_sync_start()`
refuses to run while a connect is in progress. The UI is the F1 menu
row F1 -> Sync -> "Connect a Draftbox repository..."
(`MENU_ITEM_DRAFTBOX`, letter
`C`): a prompt on the menu screen (`s_dbx_panel`): the server choice
(`DBX_STEP_SERVER`, `draftbox.art` or "connect to a different server...",
`s_dbx_custom`; the panel grows to two rows via `dbx_panel_fit()`),
for a custom server its name (`DBX_STEP_SITE`), then the digits-only
password; Esc goes back one step. When WiFi is down it first shows
`DBX_STEP_WIFI` and starts `wifi_connect_async()` (unless an attempt is
already running); `wifi_state_cb()` calls `dbx_wifi_done()`, which
advances to the server choice on CONNECTED and on ERROR (or when
`wifi_connect_task()` finds no credentials / is busy) closes the prompt
and explains the failure in the message pop-up. The Draftbox progress
("Connecting to <site>...") and result are shown in the generic
message pop-up (`s_msg_panel`, `show_msg_popup()` /
`close_msg_popup()`): a modal moved onto the active screen, first in
the key routing chain; while `s_msg_busy` it ignores all keys, and the
worker task replaces the text with the result (taking the LVGL lock
without a timeout so the pop-up can never stay stuck), otherwise Enter
/ Esc (or a tap) closes it.
The prompt shares the line-editing helper `text_field_key()` with the
WiFi password prompt.

### components/io_expander/

WCH CH422G I2C IO-expander driver. Compiled in only when
`CONFIG_DRAFTLING_HAS_CH422G` is set (currently only the Waveshare
ESP32-S3-Touch-LCD-7); on every other board `ch422g_init()` /
`ch422g_set_pin()` are no-op stubs, matching the `power` component's
stub pattern.

The CH422G has no single "register address" the way a TCA9554 or
PCA9535 does -- each internal register is a distinct 7-bit I2C slave
address that accepts exactly one data byte. This driver implements
only the two registers Draftling needs: the system/mode register
(address 0x24, used once at init to switch all 8 EXIO pins to
push-pull outputs) and the EXIO0-7 output-level register (address
0x38). The chip has no read-modify-write, so the output byte is
shadowed in RAM and re-sent in full on every `ch422g_set_pin()` call.

`main/boards/waveshare_touch_lcd_7.cpp` calls `ch422g_init()` on the
shared I2C bus (also carrying
the GT911 touch controller on this board) before `display_init()`
runs, since the RGB display backend
(`components/display/display_rgb.cpp`) pulses the LCD reset line and
drives the backlight through CH422G EXIO pins as part of its own
init. It also uses `ch422g_set_pin()` directly to pulse the
touch-reset line (with INT held low so the GT911 latches its primary
I2C address) and to assert the SD card chip-select line once at boot
(the SD card is the only device on its SPI bus, so the CS line never
needs to toggle again -- see `sd_card_init_spi()`'s handling of
`cs = -1` / `GPIO_NUM_NC`). See
[docs/waveshare-esp32-s3-touch-lcd-7.md](docs/waveshare-esp32-s3-touch-lcd-7.md)
for the full EXIO pin map.

Public API: `ch422g_init()`, `ch422g_set_pin()`.

The component also carries an M5Stack M5IOE1 driver
(`io_expander_m5ioe1.cpp`), compiled in only when
`CONFIG_DRAFTLING_HAS_M5IOE1` is set (currently only the M5Stack
PaperMono) and stubbed out otherwise. The M5IOE1 (fixed address 0x4F)
is a register-addressed 14-pin expander: each GPIO setting is a
16-bit little-endian register pair, one bit per pin (PYG1 = bit 0).
Only digital outputs are implemented: `m5ioe1_set_pin(pin, level)`
makes PYG<pin> a push-pull output without pulls and drives it.
`m5ioe1_init()` probes the chip (which wakes it from I2C idle sleep)
and disables its idle sleep (register 0x23). On the PaperMono,
`m5stack_papermono.cpp` uses it before `display_init()` to power the
e-paper panel,
the FT6336G touch controller and the MicroSD card and to pulse the
panel and touch reset lines, and the pre-sleep hook switches those
supplies off again.

Public API: `m5ioe1_init()`, `m5ioe1_set_pin()`.

A third driver, NXP PCA9557 (`io_expander_pca9557.cpp`), is compiled
in only with `CONFIG_DRAFTLING_HAS_PCA9557` (the Elecrow CrowPanel
ESP32 HMI 5.0") and stubbed otherwise. One byte per register (output
0x01, configuration 0x03, 1 = input; IO0 is open-drain).
`pca9557_init(bus, addr)` returns `ESP_ERR_NOT_FOUND` when nothing
answers, as on CrowPanel 5.0" revisions before v3.0; the board code then
skips the touch reset and the touchscreen component probes both GT911
addresses. On v3.0 it pulses GT911 RST (IO0) with INT (IO1)
held low, then releases INT, so the GT911 answers at 0x5D.

Public API: `pca9557_init()`, `pca9557_is_present()`,
`pca9557_set_pin()`, `pca9557_release_pin()`.

A fourth driver, Waveshare's "IO EXTENSION" (`io_expander_ws_ioext.cpp`,
a microcontroller Waveshare programs, at 0x24), is compiled in only
with `CONFIG_DRAFTLING_HAS_WS_IOEXT` (the Waveshare
ESP32-S3-Touch-LCD-7B) and stubbed otherwise. Each write is a
register number and one data byte: 0x02 mode (1 = output), 0x03
outputs, 0x05 PWM (backlight dimming, 0 = full brightness), and 0x06
reads the ADC (16-bit little-endian, 10-bit value); from Waveshare's
`io_extension.c`. The output byte is kept in RAM and sent whole, under
a mutex. `ws_ioext_init(bus, levels)` writes the levels, then makes
every EXIO an output. On the 7B: EXIO1 touch reset, EXIO2 backlight
enable, EXIO3 LCD reset, EXIO4 MicroSD CS / D3 (held high: SDMMC
1-bit), EXIO5 USB (low) / CAN select, EXIO6 LCD VDD. The board code brings
it up before `display_init()`, resets the GT911 with INT held LOW
(address 0x5D), and passes the backlight to the RGB backend as
`display_rgb_config_t::bl_set` (`ws7b_set_backlight()`; Waveshare
never dims past 97 %, nor does it).

Public API: `ws_ioext_init()`, `ws_ioext_set_pin()`,
`ws_ioext_set_pwm()`, `ws_ioext_read_adc()`.

### components/kb_layout/

Translates HID keycodes and modifier flags into UTF-8 character strings
for the active keyboard layout. Supports US-English (QWERTY), Ukrainian
(Cyrillic), German (QWERTZ), French (AZERTY), Hebrew (SI 1452, RTL
via LVGL's bidi engine), Swiss German / Swiss French (QWERTZ), Italian,
Portuguese (Portugal), Portuguese (Brazil, ABNT2: `BR`, as XKB
`br(abnt2)`; its extra key left of Right Shift is HID 0x87), Spanish
(Spain), United Kingdom, Swedish /
Finnish, Norwegian, Danish, Polish (programmers), Czech, Slovak,
Hungarian, Romanian (standard), Croatian / Slovenian, Turkish Q,
Canadian French (traditional), Crimean Tatar Latin (`CRH`, Ave Team's
Crimean Tatar Roman layout, and its variant B `CRH-B` with the two i
keys swapped; from the CC0 `CRH.klc` / `CRHB.klc` of
gitlab.com/aveteam/crimean-tatar-keyboard-layout-sources), Korean
(Dubeolsik; the letter keys give Hangul Compatibility Jamo), Tamil
InScript (`TA-IN`, as XKB `in(tam)`, AltGr + digit = Tamil digits), the
Devanagari Hindi and Marathi InScript (`HI-IN`, `MR-IN`: m17n
`hi-inscript2` / `mr-inscript2`, Enhanced InScript, with the keys m17n
leaves empty taken from XKB `in(deva)`) and Nepali Traditional /
Romanized (`NE-TR`, `NE-RO`: m17n `ne-trad` / `ne-rom`), the Bengali
InScript, Probhat and National / Jatiya (`BN-IN`, `BN-PR`, `BN-NJ`:
m17n `bn-inscript2` with the keys it leaves empty from XKB
`in(ben_inscript)`, `bn-probhat`, `bn-national-jatiya`; BN-NJ's vowel
keys go through an input method, see `components/ime/`), the Telugu
InScript and Sarala (`TE-IN`, `TE-SA`: m17n `te-inscript2` with the
keys it leaves empty from XKB `in(tel)`; XKB `in(tel-sarala)` with
m17n `te-sarala`'s joiners on AltGr + - / =; both after `BR` at the
end of `kb_layout_id_t`, followed by the three below), US Dvorak
(`DV`, XKB `us(dvorak)` without its AltGr layer), French BEPO (`BEPO`,
XKB `fr(bepo)`: digits on Shift and on Caps Lock via `L_CAPS`, Shift +
Space a no-break space, every AltGr character and dead key of the XKB
layout; both after `TE-AP`), French AZERTY AFNOR (`FR-AF`, XKB
`fr(afnor)`, after `BEPO`: L_CAPS gives the capital accented letters
of the number row, and AltGr + H is the level-5 latch `LV5_LATCH`,
which makes the next key type its `L_LVL5` / `L_LVL6` entry, or its
usual output when it has none; XKB's dead inverted breve, double
grave and macron below are left out), French AZERTY as on Linux
(`FR-LX`, XKB `fr(oss)` + `nbsp(level3n)`, after `FR-AF`: FR's
unmodified and Shift layers plus Shift + the key left of 1 =
superscript 3, every AltGr / AltGr + Shift character and dead key of
XKB, and L_CAPS for the accented letters as libxkbcommon capitalises
them; the arrows, dot operator and division slash are left out, not in
the fonts), Belgian AZERTY (`BE`, the Windows layout, after `FR-LX`:
L_CAPS on the number row and punctuation keys), US Colemak
(`CLM`, appended after `BE`, normal and Shift layers; Caps Lock is
Backspace, see below; host test `test/colemak/run.sh`) and
the US-based Vietnamese, Japanese, Chinese, Tamil 99 / Tamil
Typewriter / Taravinyas (`TA99`, `TA-TW`, `TA-TV`) and Telugu RTS /
Pothana / Apple (`TE-RT`, `TE-PO`, `TE-AP`; the last two with an
AltGr layer, `TE_ONEKEY_EXTRA`: Telugu digits and the US punctuation
their letters displace) layouts.

Each layout (`layout_table_t` in `kb_layout.cpp`) has full normal /
shift tables for keycodes 0x04..0x38 (`static_assert`ed to 53
entries) and a sparse `key_entry_t` list (`extra`) for the AltGr and
Shift+AltGr layers, the Caps Lock layer (`L_CAPS`: keys whose Shift
output is not the letter's capital, e.g. the Czech number row, where
Shift gives digits and Caps Lock the capital accented letter) and keys
past 0x38 -- the ISO `<>` key left of Z is HID 0x64 (`KC_ISO`).
Caps Lock otherwise inverts Shift where the Shift output is a capital
letter (`is_upper_letter()`: Latin-1, Latin Extended-A, Romanian
comma-below, Cyrillic), on the AltGr layers too (Polish AltGr + a).
The tables of SE/FI, NO, DK, PL, CZ, SK, HU, RO, HR/SI and TR were
generated from per-key Unicode lists, with `L_CAPS` entries added for
every lowercase-letter key whose Shift output is not a capital; their
comments name every non-ASCII character. The Turkish dotless-i key
counts as I for Ctrl / Alt shortcuts (`kb_layout_shortcut_char()`).
`kb_layout_has_altgr()` tells the editor that Right Alt is AltGr, so
the editor's Alt+I accepts only Left Alt on such layouts (AltGr + i
types a letter on some of them); the file browser, which has no text
entry, still accepts either Alt. The ISO key left of Enter is 0x32 in the HID spec
but 0x31 on many keyboards, so ISO layouts put it on both. Layouts that
define neither ISO key get them from `key_lookup()`: 0x32 acts as 0x31,
and `KC_ISO` types `\` / `|` (host test `test/iso/run.sh`). New layout
ids go after HE in `kb_layout_id_t`, so the bits of the existing
layouts in the persisted active-layout mask do not move; new ones now
go at the very end (as `BR`), which also keeps the `all` pack's bits.

Dead keys: a table entry starting with `\x01` (`DK_GRAVE`, `DK_ACUTE`,
`DK_CIRC`, `DK_TILDE`, `DK_DIAER`, `DK_CEDIL`, `DK_CARON`, `DK_BREVE`,
`DK_DOT`, `DK_RING`, `DK_OGONEK`, `DK_DACUTE`, `DK_COMMA` = comma
below, whose spacing form is a plain comma; BEPO's `DK_MACRON`,
`DK_STROKE` (spacing `/`), `DK_CURR`, `DK_GREEK` (spacing micro sign)
and `DK_HORN` / `DK_HOOK` / `DK_DOTBEL`, whose spacing forms are
`'` / `?` / `.` because their only Unicode forms are combining marks
the editor cannot show alone) types nothing;
`kb_layout_translate()` remembers it and combines it with the next
ASCII key into a code point below U+10000 (the results follow the X11
Compose table: Latin-1 / Extended-A letters, Greek, the Vietnamese
letters, the dot-below consonants, a few currency signs, stroke + `=`
= not equal; `s_dead_keys`, built with
`DK_TABLE()`, which checks the letter and result lists match), types the accent alone after Space or the same dead
key, or the accent plus the key when they do not combine (a dotless i
combines like i: acute + dotless i = i-acute, as the Crimean Tatar
layout defines it); a key with
no character drops it, and so does a layout change.
Caps Lock inverts Shift on an AltGr layer only when the AltGr output
is a lowercase letter and the AltGr + Shift one its capital
(`is_lower_letter()`), so AFNOR's AltGr + a-grave stays the section
sign. `kb_layout_translate()` is therefore stateful: call it once per key
press. The Draftbox OTP field, which translates a key and then hands
it to `text_field_key()` (which translates again), checks
`kb_layout_dead_key_pending()` first.

Each layout can be independently enabled or disabled
at build time via Kconfig (see `components/kb_layout/Kconfig.projbuild`);
the language pack sets the defaults. `kb_layout_ime()` tells the
editor which input method (`components/ime/`) the active layout uses
(`KB_IME_TELEX`, `_HANGUL`, `_KANA`, `_PINYIN`, `_TAMIL99`,
`_TAMIL_TW`, `_TARAVINYAS`, or `KB_IME_NONE`). The US tables are always
compiled, since VI / JA / ZH and the Tamil input-method layouts type
on them.

Which of the compiled-in layouts `kb_layout_next()` (bound to `Ctrl+L`
and `Win+Space` in the editor) actually cycles through is a separate,
user-configurable "active set" -- see `kb_layout_set_active()` /
`kb_layout_is_active()` / `kb_layout_get_active_mask()` /
`kb_layout_set_active_mask()`. `components/editor/editor_ui.cpp` owns
persisting this set to NVS and exposes it as the "Active layouts" row
in F1 -> Settings -> Keyboard (rows: US first, then by
`kb_layout_long_name()`, `layouts_picker_sort()` / `s_layouts_order[]`
mapping a row to a layout id; long names start with the language, e.g.
"French (Switzerland)", so a language's layouts sort together); it
defaults to US only, plus the
input-method layouts of the jkv pack (VI, KO, JA), the ZH of the
chinese pack, and TA99 / HI-IN of the indic pack. The title bar only
shows the `[XX]` layout tag when `kb_layout_active_count() > 1`.
The current layout itself survives restarts and deep sleep: every
`kb_layout_next()` call (and removing the current layout from the
active set) is followed by `save_current_layout_to_nvs()`, which
stores the layout's short name (`kb_layout_name()`, NVS key
`curlayout`; a name, since ids differ between packs), and
`editor_ui_init()` restores it with `kb_layout_select()` after the
active set is loaded.
With "Remember keyboard layout per file" on, `file_layout_sync()` in
`editor_ui.cpp` runs before and after every key, on
`editor_ui_show_editor()` and around a tap in a pane: when the focused
document (`editor_doc_t *` and `editor_doc_epoch()`) is another one than
at the last call it selects the document's layout, else it notes a
changed layout as the document's (`editor_doc_set_layout()`, a name,
`layout=` in the sidecar, kept as read also when the setting is off or
the layout is not in the build). Automatic switches are not saved to
`curlayout`; books, the name prompt's Latin layout and keyboard.json
are left out. Host test of the sidecar:
`components/editor/test/meta/run.sh`.
While the name prompt (the save-as overlay, every `save_mode_t`) is
open, `save_prompt_force_latin()` switches to a Latin layout with
`kb_layout_force_latin()` (the current one if Latin, else the next
active Latin one, else US even when inactive; layouts with an input
method do not count) and `close_save_prompt()` gives the previous one
back (`kb_layout_restore()`); the switch is not saved to NVS.
`save_name_accept()` limits file names (save as, rename, Alt+M / Alt+C)
to printable ASCII without `/ \ : * ? " < > | & ' $`; project names keep
`project_name_char_ok()`.

Caps Lock (`kb_layout_set_caps_lock()` / `kb_layout_get_caps_lock()`,
HID keycode `KB_KEYCODE_CAPS_LOCK`) is applied inside
`kb_layout_translate()`: it inverts Shift on keys whose Shift output is
an uppercase letter (A-Z, Latin-1, Cyrillic), so digits, symbols and
AltGr are unaffected, and on Hebrew (Shift = Latin capitals) it types
Latin capitals as on Windows. `process_key_event()` in `editor_ui.cpp`
toggles it (Caps Lock is excluded from key repeat), shows "CAPS" in the
title bar and sets the keyboard LEDs through `ble_keyboard_set_leds()`
(LED output report, re-sent 1.5 s after each connect) and
`usb_kbd_set_leds()` (SET_REPORT on the HID event task).
`kb_layout_shortcut_char()` reads the normal layer directly, so
shortcuts do not depend on Caps Lock. On Colemak the key is Backspace
(`kb_layout_caps_is_backspace()`): `process_key_event()` translates it,
it repeats while held (not in a browser, where a Mac reports its
release only with the next press), and selecting the layout turns Caps
Lock off (`caps_lock_check_layout()`).

Ctrl-letter shortcuts (`handle_editor_key()` / `handle_browser_key()`
in `editor_ui.cpp`), `Alt+R`, `Alt+D` and the file browser's unmodified `N`
(new file) accelerator resolve their letter via `kb_layout_shortcut_char()`, not
a raw `kb_layout_translate()` call: under a Latin layout (US/DE/FR) it
follows the national layout, and is not limited to the classic 26-key
US letter block -- so Ctrl+Z lands on the key printed "Z" on a German
keyboard, and Ctrl+M on a French (AZERTY) keyboard is the semicolon
key, since AZERTY moves "m" there (VI / JA / ZH count as Latin: they
are the US layout). Under a non-Latin layout
(Ukrainian/Hebrew/Korean) it falls back to the US physical key position
within that classic block, since there is no national Latin letter to
remap to. Plain document text entry still goes through
`kb_layout_translate()` directly.

Public API: `kb_layout_translate()`, `kb_layout_shortcut_char()`,
`kb_layout_get()`, `kb_layout_name()` (the short tag of the title
bar), `kb_layout_long_name()` (the name the Active layouts picker
shows next to the tag),
`kb_layout_next()`, `kb_layout_is_rtl()`, `kb_layout_is_active()`,
`kb_layout_set_active()`, `kb_layout_active_count()`,
`kb_layout_get_active_mask()`, `kb_layout_set_active_mask()`,
`kb_layout_ime()`.

### components/ime/

Input methods of the Vietnamese, Korean, Japanese, Chinese and Indic
language packs (user docs: `docs/language-packs.md`). Plain C with no
ESP-IDF dependency outside `ime_builtin.c` (the embedded dictionaries),
so the engines can be compiled and tested on a host with a fake
document (`test/host/run.sh` does that for the Tamil, Bengali and
Telugu engines, and checks with the real dictionaries that every
pinyin / kana status line fits the status bar, which the editor hides
when it does not; run it after changing them). Built only when
KB_LAYOUT_ENABLE_VI / _KO / _JA / _ZH / _TA99 / _TA_TW / _TA_TV /
_BN_NJ / _TE_RTS / _TE_PO / _TE_AP is set (an empty
component otherwise; the editor requires it through
`idf_component_optional_requires()`).

The composed text lives in the document right before the cursor. The
editor supplies two callbacks (`ime_host_t`): `peek_before()`
(`editor_peek_before()`, the bytes before the cursor on its line, read
straight from the gap buffer) and `replace_before()`
(`editor_replace_before()`). The core (`ime.c`) remembers what the
engine inserted (`g_comp`) and, before every key, checks it is still
there (`comp_valid()`); if the cursor moved or the text changed, the
composition is dropped and the text kept. Candidates are shown via
`ime_status()`, which `editor_ui.cpp` mirrors into the status bar
(`ime_sync_status()`); pages are cut to `ime_set_status_cells()`.

- `ime_telex.c` -- Vietnamese Telex. Stateless: each letter re-reads
  the word before the cursor (`parse_cp()`), applies the key
  (`apply()`: circumflex / breve / horn / stroke / tones, a repeated
  key undoes), checks the result is a plausible syllable (valid
  initial, at most three vowels, valid final) and writes the word
  back; plain appends return false so the editor types the letter.
  Tone placement (`tone_pos()`): the vowel with a mark (o in u-horn
  o-horn), the last vowel before a final consonant, the middle of
  three, else the first of two (traditional style).
- `ime_hangul.c` -- Korean syllable composition from compatibility
  jamo (initial / medial / final indexes, double finals and compound
  vowels, a final moving to the next syllable before a vowel), with a
  per-syllable history for jamo-wise Backspace.
- `ime_kana.c` -- Japanese. Romaji table (`ROMAJI[]`, sorted, kana as
  UTF-8 escapes) with the nn / n' / n+consonant and doubled-consonant
  rules. Space converts: `best_first_word()` is a unigram Viterbi over
  dictionary costs plus `WORD_PENALTY` per word (4500, tuned on test
  sentences) and `UNKNOWN_COST` per unknown kana; candidates are the
  dictionary entries, then hiragana and katakana.
- `ime_pinyin.c` -- Chinese. `SYLLABLES[]` (from the dictionary);
  `segment()` splits the letters into the fewest syllables, the last
  one possibly incomplete; candidates are the words for the longest
  run of complete syllables, then shorter runs; each candidate's
  `span` is the letters it consumes.

- `ime_tamil99.c` -- Tamil 99 (G.O. Ms. 17 of 1999): vowel after a
  consonant becomes its sign, `f` pulli, automatic pulli between equal
  consonants and nasal + stop pairs (not right after an automatic
  one), `a` confirms the inherent a. The last consonant typed is kept
  as the composition (`g_comp`), so a cursor move resets the rules.
- `ime_tamil_tw.c` -- Tamil Typewriter, after Keyman's MIT-licensed
  `thamizha_new_typewriter` rules. Stateless: the e / ee / ai sign is
  typed before the consonant (it shows on a dotted circle) and moved
  after it when the consonant comes; e/ee sign + `h` -> o/oo sign,
  e sign + `s` -> au sign (split again before a pulli / vowel sign),
  `}` / `:` turn a u sign into uu.
- `ime_taravinyas.c` -- Taravinyas (Bandhan Pramanik's engine,
  AGPL-3.0; reimplemented from its tables, no code copied): `v`
  toggles consonant / vowel mode (kept until toggled), place keys
  `fdsrew`, manner `jklui`; vowel `fdsre`, length `jkl`, `x` sign /
  `c` letter; `a` the extra letters. It reports `composing()` from a
  method key until a letter is typed, so its status line (the choices
  of the next key) stays in the status bar meanwhile.
- `ime_tamil.c` / `ime_tamil.h` -- helpers shared by the three.
- `ime_bengali.c` -- the automatic vowel forming of the Bengali
  National (Jatiya) layout (m17n `bn-national-jatiya`). The layout
  types the vowel signs; the engine replaces a sign with its
  independent vowel when the character before the cursor is not a
  consonant (or nukta), and a hasanta (virama) before the cursor plus
  a vowel key becomes the independent vowel (hasanta + danda = double
  danda). Stateless, never composing.
- `ime_telugu.c` -- the Telugu input methods, after m17n `te-rts`,
  `te-pothana` and `te-apple`, all on the US layout. RTS keeps the
  Latin letters of the word being typed (`s_rom`, shown in the status
  bar) and transliterates the whole word again after every key
  (`rts_translit()`: longest token first; a consonant gets the virama
  until a vowel replaces it with its sign; n / m before a consonant
  other than r / y, and m at the end of a word -- Space, punctuation,
  Enter, Tab -- become the anusvara; `n&` / `m&` keep the letter), so
  Backspace removes a Latin letter. Pothana and Apple share
  `one_key()`: one key per letter, a vowel key after a consonant
  types its sign (`a` / Apple `q` just ends the syllable); Apple's
  halant after consonant + sign moves the sign past the next
  consonant (`S_SIGN_HALANT`). AltGr keys are passed through (the
  layout's `TE_ONEKEY_EXTRA`); Shift + Space types ZWNJ in all three.

Dictionaries (`dict/ja.bin`, `dict/zh.bin`, DIME format: sorted keys
with offsets, a cost and up to 12 candidates per key) are generated by
`tools/gen_ime_dicts.py` -- see "Language packs" below.

Public API: `ime_init()`, `ime_builtin_ja_dict()`,
`ime_builtin_zh_dict()`, `ime_handle_key()`, `ime_commit()`,
`ime_composing()`, `ime_status()`, `ime_set_status_cells()`,
`ime_text_cells()`.

### components/fw_update/

Firmware update from a file on the SD card, F1 -> System & Storage ->
"Update firmware from SD card..." (`MENU_ITEM_FW_UPDATE`, letter `W`),
or downloaded from the web flasher, "Update firmware over WiFi..."
(`MENU_ITEM_FW_UPDATE_NET`, letter `V`; not with
`DRAFTLING_NETWORK_HOST_MANAGED`).
User docs: `docs/firmware-update.md`. Built with the derived
`CONFIG_DRAFTLING_HAS_FW_UPDATE` (every device build; off for Linux and
the web client, which have no `IDF_TARGET`; the online demo has a
stand-in, `online_demo/src/fw_update_demo.c`, whose
`fw_update_supported()` is false). The component's requirements are
unconditional (CONFIG_* is empty in the early requirements pass); only
its source is left out without the flag.

- **Draftling app description**: `fw_update.c` puts
  `draftling_custom_desc` (`draftling_desc_t`: magic "DRFT", `format`,
  `board`, `pack`) into `.rodata_custom_desc`, which ESP-IDF's linker
  script places right after `esp_app_desc_t`, so it is at a fixed file
  offset in every image (image header + first segment header +
  `esp_app_desc_t` = 288 bytes); `-u draftling_custom_desc` keeps it
  from being garbage collected. `board` is `DRAFTLING_BOARD_ID`, the
  name of the build directory (`build/<board>`, `build/<pack>/<board>`:
  the preset name), so presets that share a hardware model
  (`lilygo_t5_47_s3` / `microjournal_rev7`) still differ. Only add
  fields at the end; raise `format` when an older updater must refuse a
  newer image.
- `fw_update_supported()`: `esp_ota_get_next_update_partition()` finds
  a spare slot, i.e. the partition table has otadata + ota_0 / ota_1
  (Rev.7, reTerminal Sticky, X4 Pro, X4 Classic). The menu rows need it
  and the prompted `CONFIG_DRAFTLING_FW_UPDATE_OFFER` (default n, set by
  `sdkconfig.defaults.microjournal_rev7` only): the Sticky and the X4
  boards keep their second slot for Crosspoint (dual boot), which an
  update would overwrite, so they get neither the rows nor rollback.
- `fw_update_find(dir)`: the `draftling*.bin` files in the card's root;
  the first one that passes `check_file()` (image magic, chip id,
  `esp_app_desc_t` magic and project name, Draftling description and
  board, fits the slot) is offered; otherwise the reason of the best
  candidate.
- `fw_update_install()` / `fw_update_net_install()` share
  `install_from()` over a reader (a FILE, or an `esp_http_client`):
  the first chunk is checked again (`check_header()`, the same version
  as offered) before `esp_ota_begin()` (sequential erase) erases
  anything; 4 KB chunks from an internal-RAM buffer; `esp_ota_end()`
  (checksum and SHA-256), `esp_ota_set_boot_partition()`, NVS
  `fwupdate` / `prev` and `new` (the versions before and after). A file
  is then renamed to `<name>.done`. The editor runs it on `fwu_task`
  (internal-RAM stack, 6 KB, 12 KB over WiFi for TLS: flash writes
  switch the PSRAM off) behind the busy message pop-up, with the
  progress every 10 %, and restarts. `fwu_start()` refuses while the
  card is handed off, a Git sync runs or the battery is below 20 % and
  not charging (the card is required only for the SD card source),
  goes through `save_before()` (the picker stays open under the save
  prompt) and holds `standby_set_inhibit()`.
- Over WiFi: `fw_update_net_find()` downloads
  `CONFIG_DRAFTLING_FW_UPDATE_MANIFEST_URL` (prompted, default
  `https://flasher.draftling.art/manifest.json`) into PSRAM and walks it
  with a minimal JSON reader (`js_*`: `boards[]` -> the entry whose `id`
  is the board id -> `releases[0]` -> `parts[]`, or for a non-default
  pack `languagePacks[]` with that `id` -> `parts[]`; the app image is
  the `.bin` part that is not `-bootloader` / `-partition-table` /
  `-otadata`), resolves its path against the manifest's folder and
  fetches the image's first 344 bytes with a `Range` request (the size
  from `Content-Range`) for `check_header()`. So the newest release in
  the flasher's manifest is what devices install: a one-off entry put
  first in a board's `releases` reaches them too. HTTPS uses the
  certificate bundle; no IPv6 preference. The editor connects WiFi
  first (`open_fwu_net()`, `fwu_wifi_done()` from the same places as
  `sync_wifi_done()`), and while it waits for the WiFi or the server
  (`s_fwu_checking`, on a 10 KB internal-stack task `fwu_check_task`)
  the menu header says so and Esc drops the result.
- Rollback: the Rev.7 sets `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE`
  (a bootloader setting, so it takes effect after a USB flash). Not on
  the dual-boot boards: an image installed by another firmware's
  updater (Crosspoint) would boot on probation, never be confirmed, and
  the bootloader would go back to Draftling at the next reset. A new
  image boots in `ESP_OTA_IMG_PENDING_VERIFY`; `main.cpp` calls
  `fw_update_boot_done()` at the end of `app_main()`, which marks it
  valid and reports `FW_UPDATE_BOOT_UPDATED` (running the `new`
  version) or `FW_UPDATE_BOOT_ROLLED_BACK` (running another one: the
  bootloader went back). `editor_ui_firmware_update_notice()` keeps the
  text, and `check_project_setup()` shows it in the message pop-up the
  next time the file browser shows.

Public API: `fw_update_supported()`, `fw_update_board_id()`,
`fw_update_lang_pack()`, `fw_update_find()`, `fw_update_install()`,
`fw_update_net_find()`, `fw_update_net_install()`,
`fw_update_boot_done()`.

### components/kermit/

Kermit file-transfer server on the serial console, behind F1 -> Sync ->
"Sync via browser". User docs: `docs/sync-via-browser.md`.

Only usable on boards whose USB port is wired to the ESP32-S3's native
USB (USB-Serial/JTAG) -- the `DRAFTLING_HAS_USB_MSC` board list. On
boards with a USB-to-UART bridge (Seeed reTerminal E1001 / Sticky,
Elecrow CrowPanel 5.79") the bridge's DTR / RTS lines drive the
auto-reset circuit on EN / GPIO0: on the Sticky, connecting with a Web
Serial client (Draftbridge) left the device unresponsive with no
answer to the I packet, and esptool afterwards found the chip not in
download mode -- consistent with the open port resetting / holding the
chip in reset. So the component is built only with the derived flag
`CONFIG_DRAFTLING_HAS_KERMIT` (default y if `DRAFTLING_HAS_USB_MSC`);
elsewhere it registers as an empty component, and the editor requires
it via `idf_component_optional_requires()` under the same flag. The
server still listens on the console UART as well as USB-Serial/JTAG.

- `kermit_port.c` -- transport. `kport_open()` silences every console
  output path (`esp_log_set_vprintf()` to a no-op, ROM printf channels
  1 and 2 to a no-op putc) and installs the UART driver on the console
  UART (`CONFIG_ESP_CONSOLE_UART_NUM`) and, when the build enables
  TinyUSB CDC (`CONFIG_TINYUSB_CDC_ENABLED`, set in every Kermit board's
  `sdkconfig.defaults.<board>`), a TinyUSB CDC-ACM serial port on the
  S3's USB-OTG controller with its own descriptors (Espressif VID, PID
  0x4001, product "Draftling"). Reads poll both; writes go to the port
  the last input arrived on. The Kermit port deliberately does NOT use
  USB-Serial/JTAG, the console port on these boards: its CDC-ACM
  interface resets the chip in hardware when the host drives RTS = 1
  with DTR = 0, and a browser opening the port through Web Serial did
  that (`rst:0x15 USB_UART_CHIP_RESET` the moment Draftbridge
  connected). The S3 has no way to switch that reset off --
  `RTC_CNTL_USB_RESET_DISABLE` was tried and does not help (only the C6
  and later chips have a working disable bit) -- while USB-OTG has no
  such logic. Installing TinyUSB moves the internal USB PHY to USB-OTG,
  so the computer sees the console port disappear and the "Draftling"
  port appear. `kport_close()` removes the drivers, hands the PHY back
  to USB-Serial/JTAG with `usb_serial_jtag_hal_phy_set_external(NULL,
  false)` (as `components/usb_msc/` does; unlike that component it does
  not restart afterwards) and restores the ROM printf set-up the way
  esp_system's start-up code does. Enabling TinyUSB CDC changes
  esp_tinyusb's default descriptors to a CDC + MSC composite, so
  `usb_msc.cpp` now passes its own MSC-only descriptors (PID 0x4002,
  identical to the previous defaults). `kport_usb_connected()` reports
  whether a host is using the TinyUSB port: `tud_mounted() &&
  !tud_suspended()`. The boards do not sense VBUS, so an unplugged
  cable shows up as a suspended bus, never as an unmount; a sleeping
  computer reads as disconnected too.
- `kermit.c` -- stop-and-wait server (no sliding windows / streaming /
  recovery): long packets (we advertise 9000; the receive check only
  enforces the 9128-byte buffer because C-Kermit's longest packets run a
  few characters past the advertised maximum), block checks 1/2/3 (the
  check length is not in the packet, so a received packet is validated
  with the current type first and then 3, 2, 1), control / 8th-bit /
  repeat prefixing, attribute packets (incoming type "A" = text: CR LF
  is stored as LF; outgoing files carry type B8, size and date). Packet
  bodies may contain unprefixed control characters (C-Kermit's
  "cautious" prefixing leaves TAB etc. bare); only SOH resynchronises.
  Server commands: I, S (upload, written to `<name>.kpart` and renamed
  over the target on Z), R (GET, wildcards), G subcommands C/A/D/E/R/m/
  d/U/T/H/F/L. Short G replies ride in the ACK, long ones go out as an
  S / X / D / Z / B text transfer. Paths are resolved against the root
  and the current directory and may not leave the root. A received name
  without lower-case letters is lower-cased (C-Kermit's "common form").
  Buffers (3 x ~9 KB) and the 12 KB task stack are in PSRAM.

The engine was tested on the host against C-Kermit 10 over a pty
(kermit.c compiled with small FreeRTOS / ESP-IDF stubs and a pty-backed
`kport_*`): uploads / downloads of binary files with every byte value,
block checks 1-3, long and short packets, repeat counts on and off,
8th-bit prefixing (`set parity space`), every REMOTE command, and a stop
in the middle of an upload.

Public API: `kermit_server_start()`, `kermit_server_stop()`,
`kermit_server_is_running()`, `kermit_server_usb_connected()`.

### components/sd_card/

Initializes the MicroSD card over SDMMC 1-bit interface and mounts it as
a FAT filesystem at `/sdcard`. Provides standard file operations (read,
write, append, delete, rename, existence check, size query) and directory
operations (mkdir, list).

`sd_card_format()` re-creates the FAT file system on the mounted card
(`esp_vfs_fat_sdcard_format_cfg()`, same mount settings) and mounts it
again; if that re-mount fails the card is released and the handle
cleared.

A card on SPI gets a permanent one-sector DMA buffer (`s_spi_sector`,
`sdmmc_host_t::dma_aligned_buffer`): the driver otherwise allocates one
for every transfer from or to PSRAM, which fails when internal RAM is
used up.

**Read-ahead** (`sd_read_ahead.cpp`, `DRAFTLING_SD_READ_AHEAD` sectors
of internal RAM: 16, 8 on the ESP32-C5, 0 = not compiled on the C61 and
in the Linux / web / demo builds): a FatFs disk driver over ESP-IDF's
that answers single-sector reads from a buffer. FatFs reads folders one
sector per command; the second of two consecutive sectors fetches the
next ones too. Sectors read one at a time also stay in a direct-mapped
cache in PSRAM (512 KB, 128 KB on boards with 2 MB, allocated at the
first mount), so opening every file of a folder does not read the folder
from the card each time. Writes go to the card and update or drop what
both hold. Nothing else may write the card while its file system is in
use ("SD card via USB" ends with a restart). Installed
after every mount and format (`read_ahead()`).

**Saving** (`sd_card_write_file_parts()`): on a card, with
`DRAFTLING_SD_SAVE_JOURNAL` (not Linux / web / demo), a file of up to 128
KB whose path has no hidden part is written to
`/sdcard/.draftling-save.journal` (header, path, text; complete before it
gets that name), then overwritten in place, then the journal is deleted:
one search of the document's folder. A journal found at mount is written
to its file again (`journal_recover()`). Growing files get their new end
first, so a full card leaves the old text. Larger files, hidden ones
(Git's) and internal flash take the older way: a temporary file next to
the target and renames (`sd_card_replace_with()`, `recover_dir()`). Host
test: `test/host/run.sh` (stops the program, or fails an operation, at
every file operation of a save and of the recovery; the read-ahead on a
simulated card); run it after changing either.

`sd_card_is_dir()`, `sd_card_copy_file()` (refuses an existing target)
and `sd_card_remove_tree()` (a folder with everything in it, hidden
files included; entries are unlinked while the folder is read) serve
the project operations.

**Flash document storage** (`CONFIG_DRAFTLING_STORAGE_FLASH`,
prompted in `main/Kconfig.projbuild`, board-agnostic, for boards
without a card slot): `sd_card_init_flash(label, mount_point)` mounts a
FAT file system on wear levelling (`esp_vfs_fat_spiflash_mount_rw_wl()`,
4 KB clusters, formatted when blank) from the data/fat partition
`CONFIG_DRAFTLING_STORAGE_FLASH_PARTITION` (default `storage`) at
`/sdcard`, so every caller works unchanged; main.cpp calls it instead
of the card init. `s_card` stays NULL then: code that means "storage
mounted" must ask `sd_card_is_mounted()`, not `sd_card_get_handle()`
(which is only for card-specific things: USB MSC, the card rows of the
hardware page). `sd_card_is_internal_flash()` /
`sd_card_flash_partition_size()` serve the hardware page;
`sd_card_format()` re-creates the volume in place
(`esp_vfs_fat_spiflash_format_cfg_rw_wl()`). In `editor_ui.cpp`,
`STORAGE_NAME` ("SD card" / "internal storage") names it in the Format
and error texts, and "SD card via USB" is disabled. All flash code is
under `#if CONFIG_DRAFTLING_STORAGE_FLASH`, so the Linux, web and demo
builds of `sd_card.cpp` need no new stand-ins. Every flash read or
write turns the cache, and with it the PSRAM, off: a task that touches
the file system must then run on an internal-RAM stack, or ESP-IDF
asserts `esp_task_stack_is_sane_cache_disabled()` (seen on the first
Git sync). The two tasks with PSRAM stacks, the Git sync worker
(`GIT_SYNC_STACK_CAPS`) and the Kermit server (`TASK_STACK_CAPS`),
allocate them from internal RAM with this option; a new task doing
file I/O must not take a PSRAM stack either. Partition tables:
`partitions_storage_4mb.csv` (2.94 MB app / 1 MB storage),
`_8mb.csv` (4.94 / 3 MB), `_16mb.csv` (7.94 / 8 MB), selected with
`sdkconfig.defaults.storage_flash_<size>` appended to a preset (the
`seeed_trmnl_75_og_diy` preset: the TRMNL 7.5" (OG) DIY Kit, 16 MB;
`microjournal_rev8`, `zectrix_note4`). The top-level `CMakeLists.txt` parses the table at
configure time and stops when the partition is missing, not data/fat
or smaller than 1 MB, and refuses the jkv pack on an 8 MB flash with
storage (every pack but default is refused on any 4 MB flash). The editor caps the document size at a
fraction of the volume (see `editor.cpp` under components/editor/).

Public API: `sd_card_init()`, `sd_card_init_flash()`,
`sd_card_read_file()`,
`sd_card_write_file()`, `sd_card_list_dir()`, `sd_card_file_exists()`,
`sd_card_format()`, `sd_card_get_fs_space()`, `sd_card_is_mounted()`,
and others.

### components/standby/

Monitors user inactivity and enters ESP32 deep sleep after a configurable
timeout (default 600 seconds / 10 minutes). The timeout is persisted in
NVS so it survives reboots. `standby_enter_sleep()` is also called
directly for an on-demand sleep -- `Ctrl+P` or the F1 "Sleep now" item
in `editor_ui.cpp`. A pre-sleep callback allows the editor to
auto-save before power-down; a user-initiated "sleep without saving"
discards the edits in `editor_ui.cpp` before calling
`standby_enter_sleep()`, so the callback sees a clean document. The wake
source is an EXT0 trigger on
the per-board RTC-capable GPIO selected by `CONFIG_DRAFTLING_WAKEUP_GPIO`
in `main/Kconfig.projbuild` (defaults: GPIO18 on Waveshare RLCD-4.2,
GPIO0 / BOOT on every other board). The standby code itself is
board-agnostic and never tests `DRAFTLING_MODEL_*` directly. On the
M5Stack PaperS3, GPIO0 is used because earlier revisions tried
GPIO21 (the on-board buzzer pin -- floated low under some
speaker-driver states and woke the device instantly) and GPIO48
(the GT911 touch INT) with a light-sleep + `esp_restart()`
workaround; both woke the device immediately, the latter because
the e-paper backend initialises only the panel (not the touch
controller), so the GT911 is left uninitialised and holds INT low.

A board may name a second active-low wake button,
`CONFIG_DRAFTLING_WAKEUP_GPIO_EXTRA` (-1 = none): it is armed through
EXT1 (any-low) next to EXT0, with the same pull-up and
wait-for-release treatment (a pin still LOW after 10 s is just not
armed). The Waveshare ESP32-S3-ePaper-3.97 sets it to the Function
button (GPIO5), whose 2 s hold is also its sleep trigger.

On targets that have no EXT0 support (the ESP32-P4 / M5Stack Tab5,
where `SOC_PM_SUPPORT_EXT0_WAKEUP` is undefined), the EXT0 arming
is compiled out entirely. The Tab5 has no user button or touch INT
on an LP_IO pin (GPIO 0-15) either. On battery its pre-sleep hook
(`pre_sleep_tab5_deinit()`) stops BLE for good
(`ble_keyboard_shutdown()`, so a USB keyboard losing its 5 V cannot
restart it) and ESP-Hosted (`esp_hosted_deinit()`), then switches
off every rail it can reach
through the two PI4IOE5V6408 expanders (C6, USB-A 5 V, speaker,
camera, EXT5V, touch held in reset; CHG_EN stays on), puts the panel
and INA226 to sleep, then powers the board off with M5Unified's PWROFF_PULSE
sequence (0x44 P4, ten toggles 50 ms apart); the side power button
turns it on. On USB the supply stays up and it deep-sleeps, woken by
RESET. Either way the chip cold-boots and the editor restores from
autosave. See `docs/tab5-esp-hosted.md`.

On the LilyGO T5 E-Paper S3 Pro / Pro Lite, the standby pre-sleep
callback is replaced with `pre_sleep_t5_deinit()`
(`main/boards/lilygo_t5_epd_s3_pro.cpp`),
which chains the standard `pre_sleep_autosave` and then walks every
peripheral that the ESP-IDF default deep-sleep path would leave
powered: GT911 (`touchscreen_sleep()`), SX1262 LoRa (`SetSleep`
opcode over SPI3 on the Pro variant), MicroSD (`sd_card_deinit()`
releases SPI3), the front-light LED on GPIO 11 (driven LOW + RTC IO
hold), unused RTC-IO pins (`rtc_gpio_isolate()`), and finally
`esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH, ESP_PD_OPTION_OFF)`.
Without this hook the board pulled ~30 mA in sleep, draining the
1500 mAh pack in two days; with the hook the figure drops to the
tens of uA. Full peripheral table in `docs/lilygo-t5-power.md`.

Before arming EXT0, `standby_enter_sleep()` enables the chip's
internal RTC pull-up on the wake GPIO and disables any pull-down.
The supported boards (RLCD-4.2 button on GPIO18 and PaperS3 BOOT on
GPIO0 / strapping pin) already have external pull-ups, so this is
harmless: the two pull-ups simply parallel. The internal pull-up is
always enabled so the behaviour is consistent across boards.

`standby_enter_sleep()` called on the `esp_timer` task (both timers,
the button pollers) hands the work to a "sleep" task with an 8 KB
internal stack and returns: the pre-sleep hook's saves overflowed the
`esp_timer` task's 3.5 KB. Other tasks (Ctrl+P, "Sleep now" on the
LVGL task) run it in place.

In addition to the inactivity timer, `standby_init()` also arms a
"no keyboard connected" countdown of `CONFIG_DRAFTLING_NO_KEYBOARD_SLEEP_SEC`
seconds (default 180, 0 = disabled). When the timer fires it polls
`ble_keyboard_is_connected()` and only enters deep sleep if no
Bluetooth keyboard has paired by then. If any pairing activity
happened (`ble_keyboard_last_pairing_activity_us()`), it instead waits
until twice that many seconds after the last pairing event, so a user
retrying a failed passkey entry is not put to sleep mid-attempt. This conserves battery when
the device is powered on accidentally or no paired keyboard is in
range. The countdown is only armed on boards with
`CONFIG_DRAFTLING_HAS_BATTERY` -- the USB-only Guition JC3248W535
skips it, since there is nothing to conserve and unexpectedly
blanking the display during bring-up is more disruptive than helpful.

`CONFIG_DRAFTLING_STANDBY_DISPLAY_OFF` (prompted; default on the WKS
ESP32-S31 CB, Linux and web, which have their own `standby_linux.c`):
`standby_enter_sleep()` runs the pre-sleep hook, calls
`display_sleep()` and returns; the MCU and the editor keep running.
`standby_wake()` (false on deep-sleep builds; also in
`standby_linux.c` and the online demo's stand-in) turns the display on
again (`display_wake()`, inactivity timer re-armed) and returns true
when it was off, and the caller drops that input:
`process_key_event()` in `editor_ui.cpp` (and cancels the key
repeat), and the touchscreen's `indev_read_cb()` through the hook
main.cpp sets, `touchscreen_set_wake_hook(standby_wake)` (touchscreen
cannot require standby, which requires it), which reports the touch
as released until the finger lifts. Both run on the LVGL task.

`standby_set_idle_inhibit(true)` only stops the inactivity and
no-keyboard timers from putting the device to sleep;
`standby_enter_sleep()` still works (Ctrl+P, power buttons). The
editor sets it while the Ctrl+T writing timer or word goal runs.
`standby_set_busy_cb()` (main.cpp: a Git sync is running) makes the same
two timers start over instead while it returns true.

`standby_set_inhibit(true)` keeps the device awake (the editor sets it
for the duration of a "Sync via browser" session, and from the start of
"SD card via USB" until the restart that ends it; `usb_msc.cpp` ends it
by itself after 5 minutes without a computer): the timers then do
nothing and `standby_enter_sleep()` returns at once, so Ctrl+P and the
power / sleep buttons are ignored too. Clearing it restarts the
inactivity timer.

Public API: `standby_init()`, `standby_reset_timer()`,
`standby_set_timeout()`, `standby_set_pre_sleep_cb()`,
`standby_set_inhibit()`, `standby_enter_sleep()`, `standby_quit()`
(only on `CONFIG_DRAFTLING_HAS_QUIT` builds: the Linux program).

### components/power/

Hardware power-latch + PWR-button driver. Compiled in only on
boards with `CONFIG_DRAFTLING_HAS_POWER_LATCH` (currently just the
Waveshare ESP32-S3-Touch-LCD-3.49); on every other board the
public functions are no-op stubs.

The Touch-LCD-3.49 keeps the battery rail alive through a TCA9554
I2C IO-expander pin (IO6 by default): the pin must be driven HIGH
at boot or the rail collapses as soon as the user releases the
boot-time PWR button press, and driving it LOW cuts the rail and
fully powers the board off. The dedicated PWR button on GPIO 16
is monitored by a 50 ms-period `esp_timer`; a hold of
`POWER_LONG_PRESS_MS` (1500 ms) or longer triggers the pre-off
callback (typically the editor auto-save) and then `power_off()`.
A short press is intentionally ignored -- short presses are how
the user *powers on* the board from a fully-off state.

`standby_enter_sleep()` calls `power_off()` before falling back
to `esp_deep_sleep_start()`, so on battery the inactivity timer
cleanly powers the board down (and the LCD goes truly dark
because its supply is downstream of the latch) while on USB the
latch has no effect and the chip just deep-sleeps.

The TCA9554 is reached over a dedicated I2C bus (SDA/SCL pins +
address + latch bit all carried by `power_config_t` so this
component stays board-agnostic). The bus is opened with the
ESP-IDF v5.x `i2c_master_*` API; we issue only two register writes
(Output and Configuration) so this component does not pull in a
heavy `esp_io_expander_tca9554` dependency.

Public API: `power_init()`, `power_set_long_press_cb()`, `power_off()`.

### components/matrix_kbd/

Keyboard matrix wired straight to GPIO pins, built only with the
derived `CONFIG_DRAFTLING_HAS_MATRIX_KBD` (MicroJournal Rev.6 and
Rev.8) and an
empty component otherwise; main, editor and standby pull it in with
`idf_component_optional_requires()`, and its own dependencies are
optional requirements too (see usb_kbd). Board-agnostic: the board
header defines the row / column pins and the keymap, and main.cpp
passes them in a `matrix_kbd_config_t` (only main.cpp includes
`app_config.h`, so the tables can be `static const` there).

A task scans every 5 ms: each column is driven low in turn (open-drain)
and the rows are read with pull-ups (diodes row -> column, QMK
"ROW2COL"); a new key state counts once two scans agree. Keymap actions
(`MKBD_*`, `uint16_t`): `MKBD_KC(hid)`, `MKBD_KC_NOSHIFT(hid)` (Shift
dropped), `MKBD_MOD(mods)` (held), `MKBD_OSM(mods)` (one-shot: adds to
the next key that produces an event, toggled by a second tap, or
applies while held), `MKBD_LAYER(n)` (momentary), `MKBD_TRANS` (falls
through to layer 0) and `MKBD_NONE`. An optional shift table is
consulted first while a Shift modifier key is held. A key's action is
resolved at press and kept until release, so releases always match.
Events are the usual `kb_event_t` stream (HID usage + modifiers,
character 0, no events for modifier / layer keys), so layouts and the
editor handler apply unchanged. `matrix_kbd_prepare_sleep()` stops the
scan, waits up to 3 s for all keys to be up, holds every column low
through deep sleep (`gpio_hold_en()` + `gpio_deep_sleep_hold_en()`),
enables the rows' RTC pull-ups and returns the row mask, which the
board's pre-sleep hook arms as an EXT1 any-low wake (any key wakes);
`matrix_kbd_init()` undoes the holds and the RTC mux. A present matrix
counts as a wired keyboard like the Tab5's: no BLE prompt (both
MicroJournal boards build without Bluetooth, `DRAFTLING_NO_BLUETOOTH`),
the file browser at boot, no no-keyboard sleep, and a "Built-in" row on
the Hardware information page. Host test: `test/host/run.sh`
(stub ESP-IDF headers, the driver's scan loop on a simulated matrix
with the Rev.8 keymap, `kb_layout` against the Linux build's
`sdkconfig.h`; checks the bottom row and Ctrl+Alt+D with either Alt,
either Shift and the modifiers in every order); run it after changing
the driver or a matrix keymap. The same script builds `test_json.cpp`
for the Rev.6 and the Rev.8 header: keyboard.json with the upstream
default keymaps (`rev6_default.json`, `rev8_default.json`, from the
Micro Journal user guides), the Rev.6 example of `docs/microjournal.md`
(`rev6_example.json`, keep the two in step) and the parser's errors.
The scan task's stack is in internal RAM (`xTaskCreate()`), so it
keeps running while flash writes have the cache, and PSRAM, off
(the Rev.8 keeps its documents in flash).

**keyboard.json** (`matrix_kbd_json.cpp`, `include/matrix_kbd_json.h`;
user docs: the keyboard.json section of `docs/microjournal.md`, issue #146): the user's keymap in
the format of the upstream Micro Journal firmware's editor keymap
(layers `main`, `lower`, `raise`, `alt`, `fn`, each with an optional
`-shift` layer; entries are characters, upstream key names, decimal
codes in Windows-1252), plus Draftling names for Ctrl / Alt / GUI and
one-shot modifiers. A small JSON reader (no cJSON in IDF v6) makes
tokens, which become matrix actions: a character of the US layout is
its US key (`MKBD_KC`, or `MKBD_KC_SHIFT`, which adds Shift, for the
shifted ones; `MKBD_KC_NOSHIFT` for an unshifted one in a `-shift`
layer), so Ctrl shortcuts and Caps Lock work; any other character is
a custom character of kb_layout (`kb_layout_set_custom_chars()`: HID
usages `KB_LAYOUT_CUSTOM_KEY_FIRST` 0xA5 .. 0xDF, unused by keyboards,
which `kb_layout_translate()` turns into those characters in every
layout; at most 59). A `-shift` layer's key that differs from the
unshifted layer's is sent without Shift, an identical one keeps it.
The result is installed with `matrix_kbd_set_keymap()`
(`matrix_kbd_keymap_t`: per-layer plain and shift tables; a key
resolves the active layer's shift table, its plain table, then layer
0's, first non-`MKBD_TRANS` wins); the old one is freed after a few
scan periods. `editor_ui.cpp` owns the setting (F1 -> Settings ->
Editor -> "Use keyboard.json", NVS `kbdjson`, off by default, applied
at once): `editor_ui_keyboard_json_init()`, called by main.cpp after
`matrix_kbd_init()` (storage is mounted by then), and the toggle call
`kbd_json_apply()`, which loads `<mount point>/keyboard.json`. While
the setting is on, the active layouts are forced to US in memory
(`kbd_json_force_us()`; the saved mask and current layout are left
alone, `save_active_layouts_to_nvs()` / `save_current_layout_to_nvs()`
skip, the Active layouts picker refuses), also when the file is
missing or broken: then the board's keymap stays and
`s_kbd_json_notice` is shown in the message pop-up (on the toggle, or
by `check_project_setup()` after a boot).

Public API: `matrix_kbd_init()`, `matrix_kbd_is_present()`,
`matrix_kbd_set_callback()`, `matrix_kbd_prepare_sleep()`,
`matrix_kbd_set_keymap()`, `matrix_kbd_key_count()`,
`matrix_kbd_json_apply()`, `matrix_kbd_json_load()`,
`matrix_kbd_json_unload()`.

### components/tab5_kbd/

Driver for the M5Stack Tab5 attachable keyboard, a detachable QWERTY
keyboard that talks to the ESP32-P4 over a dedicated I2C bus
(7-bit address 0x6D, see `TAB5_KBD_I2C_ADDR`; SDA/SCL set by
`CONFIG_DRAFTLING_TAB5_KBD_I2C_SDA_GPIO` /
`CONFIG_DRAFTLING_TAB5_KBD_I2C_SCL_GPIO`, default GPIO 0 / 1) plus a
dedicated interrupt line on GPIO 50 (`CONFIG_DRAFTLING_TAB5_KBD_INT_GPIO`).
Compiled in only when `CONFIG_DRAFTLING_HAS_TAB5_KBD` is set (Tab5
default); main / editor pull it in via
`idf_component_optional_requires()`. m5stack_tab5.cpp creates the dedicated
keyboard I2C master bus (auto-selected port via `i2c_port = -1`, since
the BSP system bus already holds one controller) and hands its handle
to `tab5_kbd_init()`.

`tab5_kbd_init(bus, int_gpio)` probes the keyboard once by reading its
version register (0xFE). If the keyboard is not attached the probe
fails, the I2C device handle is removed, and the component stays
permanently idle this boot -- no further traffic is issued on its
dedicated bus. If the probe
succeeds the keyboard is switched to HID mode (register 0x10 = 1),
the event queue / interrupt latch are cleared, RGB custom mode is
selected (register 0x11 = 1), both indicator LEDs are lit green for
one second and then turned off (a one-shot `esp_timer`), and a
negative-edge GPIO interrupt on the INT line drives a worker task.

On each interrupt the task reads the interrupt-status register
(0x01); if the HID-event bit (0x02) is set it drains the queued
events (count from register 0x02), reading the 2-byte HID report
(modifier + keycode) from register 0x30 for each, then clears the
status register to release the INT line. Because the Tab5 HID report
carries a single keycode slot (keycode 0 means "no key"), each report
is diffed against the previous one to synthesise the same
`kb_event_t` press / release stream the BLE and USB keyboards emit;
the editor key handler is shared verbatim. The Tab5 keyboard coexists
with USB and BLE rather than replacing them: on the Tab5 the built-in
keyboard and a USB keyboard both feed the editor, and when neither a
USB nor BLE keyboard is connected the user can still start a BLE scan
on demand from F1 -> Connectivity -> Bluetooth -> "Scan for keyboard"
(which re-enables BLE
if it was left idle at boot).

Only the registers Draftling needs are implemented here; the full
vendor library (RGB binding modes, string mode, I2C-address
re-flashing, Arduino backend) from
`m5stack/M5Tab5-Keyboard-UserDemo` is intentionally not vendored.

Public API: `tab5_kbd_init()`, `tab5_kbd_is_present()`,
`tab5_kbd_set_callback()`.

### components/wifi_manager/

Manages WiFi in station mode. Reads credentials from NVS or from
`/sdcard/wifi.cfg`. Provides connect, disconnect, and state query
functions with an event callback for connection state changes (idle,
connecting, connected, disconnected, error). Required by `git_sync` for
network access.

`wifi.cfg` (user docs: README.md, "WiFi (`wifi.cfg`)") lists up to
`WIFI_CFG_MAX_NETWORKS` (8) networks as `ssid="..."` / `password="..."` lines,
in the order they are tried; the original two-line file (SSID,
password) is still read as one network. `wifi_cfg.c` /
`include/wifi_cfg.h` parse and write it (`wifi_cfg_parse()`,
`wifi_cfg_format()`, `wifi_cfg_put()`, `wifi_cfg_find()`): plain C
without ESP-IDF calls, compiled by the device, the Linux program
(`linux/draftling.mk`) and the online demo (`online_demo/variant.mk`),
whose stand-ins use it too. Host test: `test/run.sh` (ASan / UBSan);
run it after changing wifi_cfg.c. Every value must be in double quotes
(`set_quoted()`: `\"` a quote, `\\` a backslash, another backslash
kept; a network with an unquoted or badly quoted SSID or password is
skipped); the writer quotes and escapes them (`put_quoted()`), so
spaces at either end are kept and only a line break is refused.

`wifi_manager_get_networks()` reads `/sdcard/wifi.cfg` on *every*
call; only without networks in the file does it fall back to the one
in NVS, the last network connected to (`wifi_manager_connect_to(...,
save = true)`). NVS once came first, and a file edited after the first
connection was never consulted again. `wifi_manager_connect()`
(Ctrl+W) connects straight to a single network (no scan, so a hidden
one works); with several it scans first (`scan_ex()`, hidden APs
counted) and tries those in range in the file's order -- then, if a
hidden AP answered, the others; if the scan failed, all of them; if it
found none of them, it reports `WIFI_STATE_ERROR` with
`wifi_manager_last_failure_none_in_range()`. While another network is
still to be tried, `s_hold_error` keeps a failed attempt from
reporting `WIFI_STATE_ERROR` (the editor would stop waiting for the
connection); `wifi_manager_disconnect()` sets `s_connect_cancel`.
`wifi_manager_save_to_file()` adds or updates one network
(`wifi_cfg_put()`: in place, a new one last, an empty password keeps
the saved one) and rewrites the file; `wifi_manager_save_networks()`
replaces it (Format SD card). `wifi_manager_scan()` marks the
networks the file has a password for `known` ("[saved]" in the
picker), and `wifi_manager_connect_to()` given no password uses the
one in the file.

Connections are started explicitly: `wifi_manager_connect_to()` calls
`esp_wifi_connect()` itself rather than relying on
`WIFI_EVENT_STA_START` (which only fires on a stopped -> started
transition, so a connect after a scan or after an earlier attempt
never reached the AP). It first drops any current association, clears
stale event-group bits, and on failure disables the auto-retry logic
and stops the driver, so the next attempt (e.g. `Ctrl+W` back to the
`wifi.cfg` network after a failed F1 -> Connectivity -> WiFi -> "Choose network...")
starts from a clean state. Connect and `wifi_manager_scan()` are
serialized by a mutex; a second request while one is running returns
`ESP_ERR_INVALID_STATE`.

Retries: a dropped / failed association is retried up to `MAX_RETRY`
times (weak signal, AP not found, beacon timeout, ...), but a
disconnect reason meaning the credentials were rejected
(`is_auth_failure()`: AUTH_FAIL, 4-way / handshake timeout, MIC
failure, 802.1X failure, no AP with compatible security) fails the
attempt at once. `wifi_manager_last_failure_was_auth()` lets the UI
report "wrong password" instead of a generic failure.

IPv4/IPv6 dual stack: on `WIFI_EVENT_STA_CONNECTED` the manager calls
`esp_netif_create_ip6_linklocal()` on the STA netif, which makes lwIP
send router solicitations; if the AP's network advertises a global
prefix (SLAAC, RFC 4862 -- requires `CONFIG_LWIP_IPV6_AUTOCONFIG=y`,
set in `sdkconfig.defaults`) a later `IP_EVENT_GOT_IP6` carries a
global-scope address and `wifi_manager_has_global_ipv6()` starts
returning `true`. That flag drives two things: the editor's WiFi
status icon switches to the "6"-badged variant (see
`components/editor/wifi_icon.c` below), and `git_sync`'s HTTP layer
(`git_net.c`) prefers the Git server's `AAAA` record, falling back to
`A` if the connection attempt fails. The flag resets on disconnect and
at the start of every new connection attempt.

Public API: `wifi_manager_init()`, `wifi_manager_connect()`,
`wifi_manager_disconnect()`, `wifi_manager_is_connected()`,
`wifi_manager_get_ip()`, `wifi_manager_get_ssid()`,
`wifi_manager_has_global_ipv6()`, `wifi_manager_network_up()` (the
network can be reached: on a device the WiFi connection; the Linux
program also counts a cable),
`wifi_manager_get_networks()` (the networks Ctrl+W tries),
`wifi_manager_get_configured()` (the first of them, SSID + password),
`wifi_manager_save_to_file()` / `wifi_manager_save_networks()`,
`wifi_manager_last_failure_none_in_range()`,
`wifi_manager_forget()` (disconnect and erase the `wifi` NVS namespace
plus the WiFi driver's own saved station config: `esp_wifi_restore()`
once the driver is up, otherwise the `nvs.net80211` namespace),
`wifi_manager_start_ap()` / `wifi_manager_stop_ap()` /
`wifi_manager_get_ap_ip()` (the web file server's access point: stops
the station first, back to STA mode afterwards; `s_wifi_started`
tracks whether `esp_wifi_start()` ran, so a connect or scan after it
does not start the driver twice).

### components/wifi_file_server/

The web file server, F1 -> Connectivity -> Web file server
(`MENU_LVL_WIFI_FILE_SERVER`; user docs `docs/wifi-file-server.md`).
Built with the derived `CONFIG_DRAFTLING_HAS_WIFI_FILE_SERVER` (every
device build except the ESP32-C61, whose internal RAM is too small for
the HTTP server next to WiFi and Bluetooth -- it failed to start on the
OnePage Reader; not Linux, the web client or the online demo, whose
Kconfig sets `DRAFTLING_TARGET_ONLINE_DEMO`). Without it the component
registers empty and its mdns dependency is left out
(`target != esp32c61` in its `idf_component.yml`). Based on PR #127 by
languidlost.

- Modes: `WIFI_FILE_SERVER_MODE_STA` joins the network
  `wifi_manager_connect()` uses (a connection that was up before is
  kept at the end, one the server made is dropped);
  `WIFI_FILE_SERVER_MODE_AP` starts the WPA2 access point
  `WIFI_FILE_SERVER_AP_SSID` ("Draftling"), a captive portal: a phone
  keeps mobile data as its default network on an access point without
  internet, so its browser timed out on the AP's address. The DHCP
  server offers the AP's address as DNS (`wifi_manager_start_ap()`),
  `dns_task` answers every A query with it (other types: no records;
  only clients of the AP subnet), and unknown paths (the 404 handler)
  and GETs with a foreign Host get a 302 to `http://<ip>/#pw=<password>`
  (`redirect_to_page()`: every AP client has the password already), so
  the phone offers "Sign in to network" and opens the page in its
  sign-in window. A client with a session (`session_t::client_v4`,
  the IPv4 address it logged in from, `req_peer_v4()`,
  `peer_has_session()`) gets success answers to the known connectivity
  probes (`CAPTIVE_PROBES`: Android / Chrome 204, the exact Apple,
  Windows and Firefox bodies, since anything else counts as a portal)
  instead of
  the redirect, so its sign-in window does not come back; other clients
  are still redirected, and logout ends it. `server_task` (6 KB
  internal stack) brings the network up, mDNS `draftling.local` (always
  on the access point; on an existing network only with
  `wifi_file_server_get_mdns_on_wifi()`, NVS `websrv` / `mdnssta`, F1
  -> ... -> "draftling.local", the row under "Start on WiFi", off by default, since many
  clients there do not resolve `.local`; a failure is only logged,
  `wifi_file_server_has_mdns()` reports whether it runs) and
  `esp_http_server` on port 80
  (12 KB stack), then waits for `wifi_file_server_stop()` or the page's
  `/api/stop`.
- Password: 8 characters of `a-z0-9`, NVS namespace `websrv`, key
  `passwd`, made on first use (`load_password()`), replaced by
  `wifi_file_server_new_password()` (refused while running); or the
  user's own (`wifi_file_server_set_password()`, F1 -> ... -> "Set your
  own password...", the WiFi password prompt with `s_wifi_pw_websrv`):
  8..63 printable ASCII, no space at either end (WPA2 passphrase
  rules; the page trims the field), key `pwuser` = 1. That one never
  leaves the server: `wifi_file_server_get_password()` returns it empty
  with `*user_defined` set, the menu and screen say "user-defined",
  there is no join code, the page's QR code and the captive-portal
  redirect carry no `#pw=`, and the login is not lower-cased. It is the
  page's login and the access point's WPA2 key. `random_below()` uses
  `esp_random()` (a true RNG while WiFi or Bluetooth runs) mixed with
  the cycle counter at the moment of the request, with rejection
  sampling.
- Every URI is registered with `guarded_handler()` and a `route_t` in
  `user_ctx`: security headers (nosniff, frame DENY, no-store,
  no-referrer); the Host header must be `draftling.local` or an IP
  literal (`host_allowed()`, against DNS rebinding); a POST must not
  come from another origin (`origin_allowed()`: `Sec-Fetch-Site` and
  `Origin`); everything but `/` and `/api/login` needs a session.
  Refusals close the connection (`refuse()`) so an upload body is not
  read. Sessions: up to `SESSION_MAX` random 128-bit tokens in an
  `HttpOnly; SameSite=Strict` cookie `dsid`, 12 h idle expiry, all
  dropped when the server stops. Wrong passwords: from the third one a
  2 s wait, from the tenth a minute (`429`).
- `on_open()` (`httpd_config_t::open_fn`) closes connections whose
  peer is not on the active interface's IPv4 subnet, its IPv6 /64
  prefixes or IPv6 link-local (`peer_on_local_net()`).
- Paths are relative to the mount point; `valid_relative_path()` /
  `component_allowed()` refuse empty, `.` / `..`, hidden (leading
  `.`) names, `\` (a FatFs separator, which would reach `.git`), `:`
  and the other characters FAT forbids, control characters and the
  leading / trailing spaces and trailing dots FAT drops. Uploads and
  saves write a hidden temporary file next to the target and rename
  it. ZIP downloads are stored (no compression), at most
  `ZIP_MAX_ENTRIES` entries, `ZIP_MAX_DEPTH` levels.
- The page is `www/index.html` (embedded, no external resources): a
  login view, then the file list; the upload input has an `accept`
  list with `*/*` and document types, since Chrome on Android opens the
  photo picker (images and videos only) without one; it uses `textContent` only, never
  `innerHTML`. There are no network settings on the page; the mode and
  the password are chosen on the device.
- In `editor_ui.cpp`, `wifi_file_server_start_ui()` refuses while the
  card is handed off, no storage is mounted or a Git sync runs, goes
  through `save_before()`, then closes every
  titled document, collapses a split, holds `standby_set_inhibit()` and
  shows `s_scr_wifi_file_server` (address, QR code, password; the QR
  code is `http://draftling.local/#pw=<password>` when mDNS starts,
  else the IP URL; the page reads the password, logs in with it and
  strips it with `history.replaceState()`; the page stores its theme in
  browser storage and in NVS for captive-portal windows that do not
  retain browser preferences; on the access point
  it is first a `WIFI:S:..;T:WPA;P:..;;` join code, `wifi_qr_escape()`,
  until `wifi_file_server_ap_client_count()` -- `wifi_manager_ap_
  station_count()`, `esp_wifi_ap_get_sta_list()` -- sees a client,
  latched in `s_wifi_file_server_client_seen`, then a blank timer
  period (`s_wifi_file_server_pausing`, 500 ms) so the two codes do
  not look alike; the join code sits left of the text, the page's
  code right of it (`wifi_file_server_place_qr()`), and the page
  text says the phone's sign-in page already shows the files; both codes black on
  white with a quiet zone, whatever the theme, since the Android WiFi
  settings scanner reads nothing else; rebuilt
  on every start in the current theme, its button styled like the
  editor's other touch buttons), which
  takes every key (`wifi_file_server_handle_key()`: Esc / Enter / F1
  stop it) until the server has stopped, then returns to F1 ->
  Connectivity -> Web file server (`wifi_file_server_return_to_menu()`),
  however it was stopped.

Public API: `wifi_file_server_start()`, `wifi_file_server_stop()`,
`wifi_file_server_get_state()`, `wifi_file_server_get_active_mode()`,
`wifi_file_server_get_info()`, `wifi_file_server_get_password()`,
`wifi_file_server_new_password()`, `wifi_file_server_set_password()`.

## Font Creation Process

The `components/fonts/` directory contains custom LVGL bitmap fonts.
The low-res set (`lowres_*`) is generated from the **Greybeard**
typeface, a monospaced bitmap font that is a vector port of UW ttyp0
(MIT-licensed, source: https://github.com/flowchartsman/greybeard); the
hi-res set (`hires_*`) from **Hack** (see "Hack fonts" below). The
file names name the set, not the typeface: the sets also carry
glyphs of other fonts (see "Language packs").

### Source Files

Greybeard ships as a set of TTF files, each designed for a single native
pixel size. Because the outlines trace exact pixel boundaries, rendering
at the native size with 1-bit-per-pixel (no antialiasing) produces
pixel-perfect glyphs with no scaling artifacts.

### Generation Tool

The fonts were converted to LVGL C source files using **lv_font_conv**,
the official LVGL font conversion utility. The exact command line is
recorded in the header comment of each generated `.c` file. For example,
the 14 px font was generated with:

```
lv_font_conv \
  --font Greybeard-14px.ttf \
  -r 0x20-0x7F,0xA0-0xFF,0x400-0x4FF,0x20AC,0x20B4,0x2116 \
  --size 14 \
  --bpp 1 \
  --format lvgl \
  --no-compress \
  --lv-font-name lowres_14 \
  -o lowres_14.c
```

### Reproducing the committed fonts

The committed base fonts (`lowres_NN.c`, `hires_NN.c`) regenerate
byte-for-byte -- apart from the fix-ups below -- from the command line
recorded in each file's header comment, using:

- `lv_font_conv` at commit `1f44ab4` of github.com/lvgl/lv_font_conv.
  The npm release 1.5.2 predates `--lv-fallback` / `--lv-font-name`,
  and later commits change the output format (`0x00` instead of `0x0`,
  an extra `__has_include` block, `stride` / `static_bitmap` fields).
- Greybeard v1.0.0 (`Greybeard-v1.0.0-ttf.zip` from the
  flowchartsman/greybeard release) and Hack v3.003
  (`Hack-v3.003-ttf.zip` from the source-foundry/Hack release).

To add a glyph, regenerate with the new code point appended to `-r`,
apply the fix-ups below, and diff against the committed file: only the
new glyph's bitmap, its `glyph_dsc` entry and the cmap tables should
change. This is how U+2026 was added.

### Post-generation Fix-up

`lv_font_conv` emits a boilerplate include block at the top of every
generated `.c` file:

```c
#ifdef LV_LVGL_H_INCLUDE_SIMPLE
#include "lvgl.h"
#else
#include "lvgl/lvgl.h"
#endif
```

Under ESP-IDF the LVGL component is registered as `lvgl__lvgl` and the
public header is exposed simply as `lvgl.h`; the `lvgl/lvgl.h` fallback
path does not exist and breaks the build with
`fatal error: lvgl/lvgl.h: No such file or directory`. After regenerating
any font, replace that whole `#ifdef ... #endif` block with a single line:

```c
#include "lvgl.h"
```

This matches the include style used elsewhere in the component
(`components/fonts/lowres.c`, `components/fonts/include/lowres.h`).

Newer `lv_font_conv` commits wrap that block in an `#ifdef
__has_include` guard; replace the whole construct the same way. Some
committed files also declare the fallback router as `extern lv_font_t
..._ext;` rather than `extern const lv_font_t ..._ext;` (the router is
mutable, see `lowres.c`); keep whichever form the file already has.
The Hack files additionally get the advance-width snapping described
under "Hack fonts" below.

### Unicode Ranges

The base `lowres_NN.c` files cover the always-on core ranges:

| Range | Description |
|-------|-------------|
| U+0020 - U+007F | Basic Latin (ASCII printable characters) |
| U+00A0 - U+00FF | Latin-1 Supplement (accented Latin characters, symbols) |
| U+20AC | Euro sign |
| U+2116 | Numero sign |
| U+2026 | Horizontal ellipsis (the editor title bar ends a shortened file name with it) |

Additional script coverage is split into separate subset font files
that are compiled into the firmware only when the corresponding
keyboard layout is enabled in Kconfig. This keeps the firmware small
for builds that do not need a given script.

| File pattern | Range | Gated on |
|--------------|-------|----------|
| `lowres_cyrillic_NN.c` | U+0400 - U+04FF (Cyrillic) + U+20B4 (Hryvnia) | `CONFIG_KB_LAYOUT_ENABLE_UA` |
| `lowres_hebrew_NN.c`   | U+0590 - U+05FF (Hebrew block) | `CONFIG_KB_LAYOUT_ENABLE_HE` |
| `lowres_latinx_NN.c`   | Vietnamese letters, dong sign, curly quotes, dashes (see "Language packs") | `CONFIG_KB_LAYOUT_ENABLE_VI` or `CONFIG_DRAFTLING_HAS_CJK` |
| `lowres_latina_NN.c`   | Latin Extended-A U+0100-U+017F, Romanian U+0218-U+021B, spacing accents U+02C7 / U+02D8-U+02DB / U+02DD, dashes U+2013-U+2014, quotes U+2019 / U+201D-U+201E | `CONFIG_DRAFTLING_HAS_LATIN_EXT_A` |

The base font is generated with `--lv-fallback lowres_NN_ext` and
the Hebrew subset with `--lv-fallback lowres_NN_he_next`. Both
fallback symbols are tiny runtime-mutable "router" `lv_font_t` structs
defined in `components/fonts/lowres.c`; `lowres_init()` chains
their `.fallback` pointers at boot so that a missed glyph lookup in
the base font walks into Hebrew and/or Cyrillic as appropriate.
Hebrew layouts also require `CONFIG_LV_USE_BIDI=y` so LVGL renders
RTL strings in the correct visual order.

Every `lowres_NN.c`/`lowres_cyrillic_NN.c`/`lowres_hebrew_NN.c`
file for NN in {18, 22} is generated with `--autohint-off`; 11/14/16
are not (see below for why). Without it, freetype's autohinter drops
entire scanlines out of many glyphs -- diagonal strokes in "V"/"X" get
a blank row mid-stroke, "O"/"Q" lose a row out of their ring, "2" loses
the row joining its diagonal to its base, etc. This is a rounding
artifact in how the hinter grid-fits a given outline at a given pixel
size, so it does not affect every size or every glyph uniformly; it was
found by rendering the full glyph set and looking for a fully blank
scanline sandwiched between non-blank ones (excluding known
intentionally-gapped glyphs like "!", ":", ";", "?", "i", "j", and
accented Cyrillic/Hebrew letters, which have a real gap by design).
`--autohint-off` was verified against 11/14/16px too: it produces
byte-identical output there (hinting has no effect at those sizes), so
those three are left as originally generated, without the flag, to
keep the documented command lines minimal.

### Sizes and Metrics

Nine slots are provided. `lowres_11` through `lowres_22` are
Greybeard rendered at their native TTF pixel size. Greybeard has no
source above 22 px, so the four slots `lowres_26`, `lowres_30`,
`lowres_34` and `lowres_41` are the Hack fonts of the hi-res set whose
line heights match: `hires_14`, `hires_16`, `hires_18` and `hires_22`
(see "Hack fonts" below),
with the Hack subsets of the same size and the hi-res Tamil / Indic
blobs, which were made for exactly these metrics. `lowres.c` declares
them as mutable `lv_font_t` copies that `lowres_init()` fills from the
Hack fonts (`slot_chain_t::src`, `SLOT_HK()`), so the editor keeps its
slot names; the chain walks the hi-res routers (`hires_14_ext`, ...),
which `hires.c` defines on HIDPI builds and `lowres.c` on the others,
and `components/fonts/CMakeLists.txt` (`font_slots_gb_hack`) and
`online_demo/variant.mk` (`HKSLOTS`) compile them into non-HIDPI
builds. Until then slot 26 was the 22 px TTF drawn at 1.18x (uneven
strokes) and slots 30 / 34 the 15 / 17 px TTFs pixel-doubled (blocky).
Host test: `components/fonts/test/lowres/run.sh` (the chain, metrics
and a rendering of slots 22-41 in `out/h.pgm`).

| File | Pixel Size | Char Width | Line Height | Notes |
|------|-----------|------------|-------------|-------|
| lowres_11.c | 11 | 6 | 11 | Smallest, used for compact UI elements |
| lowres_14.c | 14 | 7 | 13 | Default body text |
| lowres_16.c | 16 | 8 | 15 | |
| lowres_18.c | 18 | 9 | 17 | Also a base font size choice |
| lowres_22.c | 22 | 11 | 21 | Headings; also a base font size choice |
| (hires_14.c) | Hack 21 | 13 | 26 | Slot 26: headings; also the 26 px base font size |
| (hires_16.c) | Hack 25 | 15 | 30 | Slot 30: H1 for the 18 px base size |
| (hires_18.c) | Hack 28 | 17 | 34 | Slot 34: H1 for the 22 px base size |
| (hires_22.c) | Hack 34 | 21 | 41 | Slot 41: H1 for the 26 px base size |

The base font sizes (`FONT_SIZE_OPTIONS` in
`components/editor/editor_ui.cpp`) are 11, 14, 16, 18, 22 and 26 px;
the 26 px body is slot 26 (Hack) with headings in slots 30 / 34 / 41.
Slots 30, 34 and 41 back headings only. A language pack may offer
fewer sizes (see "Font sizes" under "Language packs"); the build then
leaves out the slots no offered size uses.

All fonts are declared in `components/fonts/include/lowres.h` as
`extern const lv_font_t lowres_NN` (the heading slots as `extern
lv_font_t`) and compiled as an IDF component
that depends on `lvgl__lvgl`.

### Rendering Settings

- **Bits per pixel (bpp):** 1 (pure black and white, no antialiasing).
  This matches the reflective LCD which has no grayscale capability.
- **Compression:** disabled (`--no-compress`) for faster glyph lookup on
  the microcontroller.
- **Format:** `lvgl` (native LVGL font structure).

### Hack fonts (high-density boards, the `hires_*` set)

Boards with `CONFIG_DRAFTLING_DISPLAY_HIDPI` set (the ones that used to
upscale the framebuffer 2x) render the UI 1:1 with the **Hack**
typeface instead of scaling Greybeard. Hack is a monospaced outline
font (MIT, https://github.com/source-foundry/Hack). Ten sizes are
generated with `lv_font_conv`. Most mirror Greybeard slots of the
same number (11 through 30), chosen so each text row is approximately
the height the user saw with Greybeard rendered at the old 2x scale;
slot 9 is Hack-only, with no Greybeard counterpart: an extra-compact
body size below Greybeard's smallest (11), for users who want to fit
more text on a large, dense panel (e.g. the Waveshare Touch-LCD-7's
7" 800x480 panel). Slot 30 provides an H1 heading larger than slot 26
for the HIDPI-only 20 px base font size, and slots 34 / 38 are the
H2 / H1 headings of the 26 px base font size (body slot 26, H3 slot
30). The non-HIDPI set's slots 26 / 30 / 34 / 41 reuse `hires_14` /
`16` / `18` / `22` -- see "Sizes and Metrics" above. The file names
mirror the Greybeard slots (`hires_11` .. `hires_26`) plus the extras
(`hires_9`, `hires_30`, `hires_34`, `hires_38`); the number is the
slot, not the Hack pixel size:

| File | Hack Pixel Size | Cell Width | Line Height | Replaces Greybeard slot |
|------|-----------------|------------|-------------|-------------------------|
| hires_9.c  | 16 | 10 | 19 | (none; Hack-only extra-compact body size) |
| hires_11.c | 19 | 11 | 23 | lowres_11 (x2) |
| hires_14.c | 21 | 13 | 26 | lowres_14 (x2) |
| hires_16.c | 25 | 15 | 30 | lowres_16 (x2) |
| hires_18.c | 28 | 17 | 34 | lowres_18 (x2) |
| hires_22.c | 34 | 21 | 41 | lowres_22 (x2) |
| hires_26.c | 41 | 25 | 50 | lowres_26 (x2) |
| hires_30.c | 47 | 28 | 58 | (none; the low-res slot 30 is hires_16) |
| hires_34.c | 54 | 33 | 66 | (none; H2 of the 26 px base size) |
| hires_38.c | 61 | 37 | 73 | (none; H1 of the 26 px base size) |

Slot 9's heading fonts (h1/h2/h3) reuse the existing slot 11/14/16
fonts rather than needing new dedicated assets -- the heading scale
just shifts down by one slot compared to the body-11 tier (body 9 ->
h3 11, h2 14, h1 16; see `body_font()` / `h1_font()` / `h2_font()` /
`h3_font()` in `components/editor/editor_ui.cpp`).

The generated advance widths are fractional (Hack is not a native
pixel font), so after generation every full-width glyph's `adv_w` is
snapped to an integer number of 1/16-px units (the cell width above)
so the editor's monospace cursor grid stays aligned; zero-advance
combining marks are left untouched.

Script coverage mirrors Greybeard and is gated on the same Kconfig
layout options:

| File pattern | Range | Source | Gated on |
|--------------|-------|--------|----------|
| `hires_NN.c` | Latin, Latin-1, U+20AC, U+2116, U+2026 | Hack-Regular.ttf | `DRAFTLING_DISPLAY_HIDPI` |
| `hires_cyrillic_NN.c` | U+0400-U+04FF + U+20B4 | Hack-Regular.ttf | `KB_LAYOUT_ENABLE_UA` |
| `hires_hebrew_NN.c` | U+0590-U+05FF | Greybeard TTFs, pixel-doubled | `KB_LAYOUT_ENABLE_HE` |
| `hires_latina_NN.c` | same as `lowres_latina_NN.c` | Hack-Regular.ttf; schwa, capital sharp s and the dot-below consonants from Noto Sans Mono | `DRAFTLING_HAS_LATIN_EXT_A` |

Hack has no Hebrew glyphs, so the Hebrew subset is rendered from the
Greybeard TTFs. For slots 11-38, that's at twice the slot number,
from the Greybeard source of that size (`Greybeard-22px.ttf` above
22, e.g. 76 px for slot 38) -- for slots up to 22 twice the
corresponding Greybeard slot's native pixel size (a clean 2x pixel-double that
matches what the old scaled path produced). Slot 9 has no Greybeard
source of its own to double (Greybeard's smallest is 11px), so
`hires_hebrew_9.c` is instead rendered directly from
`Greybeard-11px.ttf` (the smallest available source) at 18px --
close to, but not an exact 2x multiple of, the source's native size;
freetype rasterizes any target size cleanly from the vector outline
regardless, so this is a minor deviation from the other slots'
"clean double" convention, not a technical limitation. The base fonts
are generated with `--lv-fallback hires_NN_ext` and the Hebrew subset
with `--lv-fallback hires_NN_he_next`; the router structs live in
`components/fonts/hires.c` and are chained at boot by `hires_init()`,
exactly like `lowres_init()`. The same post-generation include
fix-up applies (replace the `#ifdef LV_LVGL_H_INCLUDE_SIMPLE ... #endif`
block with `#include "lvgl.h"`). All Hack sources are compiled only
when `CONFIG_DRAFTLING_DISPLAY_HIDPI` is set, so standard-density
builds do not pay for them.

The editor (`components/editor/editor_ui.cpp`) selects the family with
a compile-time `#ifdef CONFIG_DRAFTLING_DISPLAY_HIDPI`: the `FONT_11`
.. `FONT_30` / `FONT_34` macros (plus the HIDPI-only `FONT_9` and
`FONT_38` and the non-HIDPI-only `FONT_41`),
`char_width_for_font()` and the boot-time init call all switch between
Greybeard and Hack. Everything else in the editor is family-agnostic
because it works through those slots. `FONT_9` is HIDPI-only, backing
the HIDPI-only 9 px base font size, and has no Greybeard equivalent.
`FONT_30` is defined on both sides but for unrelated fonts: on HIDPI
boards it is `&hires_30`, backing the H1 heading of the HIDPI-only
20 px base font size; on non-HIDPI boards it is `&lowres_30` (a copy
of `hires_16`), backing the H1 heading of the non-HIDPI 18 px base font
size. `FONT_34` is likewise two fonts: `&hires_34` (HIDPI, H2 of the
26 px base font size) and `&lowres_34` (a copy of `hires_18`, H1 of
the non-HIDPI 22 px base font size, H2 of its 26 px one). The 26 px
base font size, offered on both, uses `FONT_26` for the body and
`FONT_30` / `FONT_34` / `FONT_38` (HIDPI) or `FONT_41` (non-HIDPI,
`&lowres_41`, a copy of `hires_22`) for H3 / H2 / H1.

## Language packs

A language pack is the set of layouts, input methods and font subsets
of one firmware image: `default` (US, UA, DE, FR, HE, DE-CH, FR-CH,
IT, PT, ES, GB, SE/FI, NO, DK, PL, CZ, SK, HU, RO, HR/SI, TR,
FR-CA, CRH, CRH-B, BR, DV, BEPO, FR-AF, FR-LX, BE),
`jkv`
(US, VI, KO, JA: Japanese, Korean and Vietnamese in one image, which
replaced the separate `vietnamese`, `korean` and `japanese` packs),
`chinese` (US, ZH) and `indic` (US, HI-IN, MR-IN, NE-TR, NE-RO, BN-IN, BN-PR, BN-NJ,
TE-IN, TE-SA, TE-RT, TE-PO, TE-AP, TA99, TA-TW, TA-IN, TA-TV), plus `all` (every one of them; the Linux
program and the web client only, see "Linux application"). Each is a separate image; the board preset picks the hardware and
the pack is chosen independently.

**Build mechanism.** `firmware/idf_ext.py` is a project idf.py
extension adding the global option `--lang-pack` (default `default`;
environment variable `DRAFTLING_LANG_PACK`). Its global callback runs
after idf.py has resolved the preset's `binaryDir`, and for a
non-default pack moves the build directory from `build/<board>` to
`build/<pack>/<board>`, passes `-DSDKCONFIG=<that dir>/sdkconfig` and
`-DSDKCONFIG_DEFAULTS=<preset defaults>;sdkconfig.defaults.lang_<pack>`
(command-line `-D` overrides the preset's `cacheVariables`). It always
passes `-DDRAFTLING_LANG_PACK=<pack>`; the top-level `CMakeLists.txt`
stops with "Language pack mismatch" when that differs from
`CONFIG_DRAFTLING_LANG_PACK_NAME`, and with "The <pack> language pack
does not fit boards with ..." when any pack but default meets a 4 MB
(or 2 MB) flash (`CONFIG_ESPTOOLPY_FLASHSIZE_4MB`), at configure time;
`build_release.sh` builds only the default pack on such boards
(`flash_4mb()` reads `sdkconfig.defaults.<board>`). The default pack keeps
`build/<board>` (release steps and the web flasher rely on it). idf.py
does no macro expansion in `CMakePresets.json` and does not support
preset inheritance, which is why this is an extension rather than
extra presets. To add a pack: a `DRAFTLING_LANG_PACK_*` choice option
and `DRAFTLING_LANG_PACK_NAME` default in
`components/kb_layout/Kconfig.projbuild`, its layout defaults, a
`sdkconfig.defaults.lang_<pack>` setting every layout explicitly, the
name in `LANG_PACKS` in `idf_ext.py`, its base font sizes (see "Font
sizes" below), and an NVS key for the active layouts in
`editor_ui.cpp` (`NVS_KEY_ACTIVE_LAYOUTS`).

**Font sizes.** Each pack names the base font sizes F1 -> Settings ->
Editor -> "Base font size" offers, in two non-prompted strings in
`components/kb_layout/Kconfig.projbuild`, one `default` line per pack:
`DRAFTLING_FONT_SIZES_HIRES` (high-density boards; sizes 9 11 14 16
20 26 exist) and `DRAFTLING_FONT_SIZES_LOWRES` (the others; 11 14 16
18 22 26). The default and all packs offer all of them; jkv and
chinese offer 16 20 26 hi-res, jkv 14 16 18 22 26 and chinese 16 18
22 26 low-res; indic 11 16 20 26 hi-res and 14 16 18 22 26 low-res.
`components/fonts/tools/font_slots.py` holds the table of each size's
body / H3 / H2 / H1 slot (see "Sizes and Metrics"), adds the slots the
editor's own screens use (11, 14, 16, 18), and writes `font_slots.h`:
`DRAFTLING_{HIRES,LOWRES}_FONT_SIZES(X)` (X(px, body, h3, h2, h1), the
editor's `FONT_SIZE_DEFS`, from which `body_font()` / `h1_font()` ...
read), `DRAFTLING_HIRES_SLOTS(X)`, `DRAFTLING_LOWRES_SLOTS(X)`,
`DRAFTLING_LOWRES_HK_SLOTS(X)` (X(slot, hires source)) and
`DRAFTLING_{HIRES,LOWRES}_SLOT_<n>`. `hires.c`, `lowres.c`,
`tamil_font.c` and `indic_font.c` build their slot tables and blob
lists from it, and `editor_ui.cpp` defines `FONT_NN` only for the
slots compiled in. `components/fonts/CMakeLists.txt` runs the script
at configure time (header in the component's build directory, `gen/`)
and compiles only those fonts and embeds only their Tamil / Indic
blobs; `linux/draftling.mk`, `web_client/client.mk` and
`online_demo/variant.mk` call it the same way (header in their pack
directory). A new base font size or slot goes into the script's
tables, `editor_ui.cpp`'s `FONT_NN` / `char_width_for_font()`, and the
routers in `hires.c` / `lowres.c`. The fonts host tests generate the
header with every size.

Image sizes: default 2.7 MB (Guition JC4827W543C), jkv 5.3 MB
(Freenove FNK0104B; a Japanese-only image was already 4.45 MB, over the
3.88 MB app partition of the 4 MB-flash boards), chinese 3.9 MB on the
RLCD-4.2 (3.8 MB on the Xteink X4 Pro), indic 3.6 MB (measured on the
Freenove FNK0104A; 4.8 MB on the hi-res Seeed reTerminal Sticky). Only
the default pack fits a 4 MB flash; all fit the 7.5 MB app partition
of the 8 MB CrowPanel and the 8.1 MB OTA slots.

**Font chain.** `lowres_init()` / `hires_init()` chain, per slot:
base -> `_ext` router -> Hebrew -> `_he_next` router -> Latin
Extended-A (`*_latina_NN`) -> `_la_next` router -> Latin extension
(`*_latinx_NN`) -> `_lx_next` router -> CJK runtime font -> Tamil
runtime font -> Indic (Devanagari / Bengali / Telugu) runtime font -> Cyrillic (generated without
a fallback, so always last). Missing subsets are
skipped (`slot_chain_t` table).

**Latin Extended-A** (`lowres_latina_NN.c`, `hires_latina_NN.c`,
compiled with `DRAFTLING_HAS_LATIN_EXT_A`, i.e. any of the PL, CZ, SK,
HU, RO, HR/SI, TR, CRH, CRH-B, BEPO, FR-AF, FR-LX layouts): the whole Latin Extended-A
block, the Romanian s / t with comma below, the spacing accents the
dead keys type alone, the low / high double quotes and the en / em
dashes and right single quote of the Crimean Tatar AltGr layer, and
what BEPO's AltGr layers and dead keys type: schwa, Greek
(U+0391..U+03C9), the consonants with a dot below, capital sharp s,
the opening curly quotes, daggers, narrow no-break space, per mille,
primes, trade mark, minus, not equal, less / greater or equal; and
for AZERTY AFNOR: ezh, the non-breaking hyphen, the low single quote,
the single guillemets, square root, infinity and asymptotically
equal. Generated by `components/fonts/tools/gen_latina.sh` with the pinned
lv_font_conv, Greybeard v1.0.0, Hack v3.003 and Noto Sans Mono v2.014
(Greybeard covers all of it; Hack lacks the schwa, ezh, the capital
sharp s and the dot-below consonants, which come from Noto as in the Latin
extension; same sizes, `--autohint-off` slots and Hack advance
snapping as the Latin extension below).

**Latin extension** (`lowres_latinx_NN.c`, `hires_latinx_NN.c`,
compiled with the derived `DRAFTLING_HAS_LATIN_EXT_X`: VI, a CJK
layout or BEPO, whose dead hook / horn / dot below type the
Vietnamese letters): the
Vietnamese letters (U+0102/0103, U+0110/0111, U+0128/0129,
U+0168/0169, U+01A0/01A1, U+01AF/01B0, U+1EA0..U+1EF9), the dong sign
and curly quotes, dashes, bullet, per mille. Generated by
`components/fonts/tools/gen_latinx.sh` with the pinned lv_font_conv:
Greybeard has all of it; for Hack the punctuation comes from Hack and
the letters from Noto Sans Mono v2.014 (hinted TTF, SIL OFL 1.1) --
DejaVu Sans Mono, Hack's parent, lacks the 46 letters with stacked
marks. Hack advances are snapped to the cell width like the other Hack
fonts.

**CJK fonts** (`components/fonts/cjk_font.c`, `cjk/<set>/cjk{10,12,16}.bin`,
licenses in `cjk/LICENSE.txt`): Fusion Pixel Font 10 / 12 px
monospaced BDF (release 2026.10.25; ja / zh_hans / ko styles) and GNU
Unifont 18.0.01 16 px BDF (unifont_jp for the ja set), all used under
the SIL OFL 1.1. `components/fonts/tools/gen_cjk_fonts.py <set> ...`
keeps only full-width glyphs of the set's repertoire (ja: kana, JIS X
0208 kanji via the euc_jp codec, every character of `ja.bin`; zh:
bopomofo, GB 2312 hanzi via the gb2312 codec, every character of
`zh.bin`; ko: all Hangul syllables and compatibility jamo; all:
U+3000..U+303F and fullwidth forms) and writes "DCJK" blobs (u16 code
points + fixed N x N 1 bpp cells), embedded with `EMBED_FILES`. A pack
with more than one CJK language gets a merged set from
`components/fonts/tools/merge_cjk_fonts.py <cjk dir> <out> [sets]`
(kana from ja, bopomofo from zh, Hangul from ko, other code points
from ja, then zh, then ko): `jako` (ja ko, the jkv pack), merged by
`components/fonts/CMakeLists.txt` at configure time into the build
directory (and by `linux/draftling.mk` / `online_demo/variant.mk`),
and `all` (Linux / web). Neither is committed. The
driver creates one `lv_font_t` per slot (`cjk_font_create()`, called
from the chain init with the base font's line height, baseline and
cell width): advance = two cells, the native glyph scaled by a whole
number, centred in the line box. `plan_choices()` takes the largest
`N * k` that fits min(two cells, line height) (10 px only unscaled),
then smaller sizes for glyphs missing there, then oversize ones as a
last resort. LVGL's word wrap breaks between CJK characters
(`lv_text_is_a_word()`).

**Tamil fonts** (`components/fonts/tamil_font.c`,
`tamil/tamil_{lowres,hires}_NN.bin`, `tamil/tamil_cells.h`, license
in `tamil/LICENSE.txt`): LVGL does no shaping, but it passes the next
code point to `get_glyph_dsc()` (in the label draw, width and letter-
position paths; only with `kerning` NORMAL, the default). So a base
(consonant or U+25CC) followed by a mark (vowel sign, pulli, U+0BD7,
anusvara) is drawn as one pre-shaped glyph and the mark is an empty,
zero-width glyph. `tools/gen_tamil_font.py` shapes every base + mark
pair, the vowels, digits and symbols with HarfBuzz and renders them
1 bpp with FreeType (hinted Noto Sans Tamil v2.004; the regular cut, not the UI one: fitted to the same line height its letters come out about a pixel taller) into one "DTAM"
blob per slot, at the largest pixel size whose clusters fit the slot's
line height (raised a pixel or two off the Latin baseline where the
descenders need it). A glyph entry's advance and box width are u8
with a high byte in the entry's padding (bytes 13 / 14): the widest
clusters of hires_34 / 38 pass 255 px, and the smaller slots' blobs
stay byte-identical. That line is about 30 % taller than the base
font's: Tamil syllables need roughly twice their body height for loops
and hooks, and in a Greybeard-height line the body of the 14 / 16 px
sizes was 5-7 px tall. With Tamil, Devanagari, Bengali or Telugu compiled in
(`DRAFTLING_TALL_LINES`), `lowres_init()` / `hires_init()` make mutable
copies of the base fonts (`<font>_NN_tall`, `TALL_LINE_EXTRA()` more
line height, `TALL_BASE_EXTRA()` of it below the baseline, see
`include/tall_lines.h`; `user_data` pointing at the base font) and the
editor's `FONT_NN` macros (`SLOT_FONT()`) use them; the generators'
`line_extra()` uses the same formulas. Below a 17 px (tall) line the font's TrueType hints
are used, from there up the FreeType auto-hinter (the TrueType
hints mix one- and two-pixel strokes there), and the Greybeard slots
from 22 px up, whose Latin letters have two-pixel stems, widen the
outlines by 0.4 px horizontally (`EMBOLDEN_PX`; 0.6 px fills the small
loops). Glyphs keep the font's proportional advance (HarfBuzz's,
widened to leave a blank column right of the hinted ink), so the
syllables of a word join up; a whole-cell grid spaced them apart.
`tamil_cells.h` holds the most cells each glyph takes in any slot, an
upper bound for `tamil_cp_cells()`; the e-paper typing fast path is
off on lines with Tamil (`line_has_proportional_text()`), whose pixel
width the cell count does not give. The k-ssa (U+0B95 U+0BCD U+0BB7)
and sri (U+0BB8 / U+0BB6, U+0BCD U+0BB0 U+0BC0) ligatures span more
code points than the one-letter look-ahead: `tamil_ligature()` finds
them, `build_line_view()` shows each as a private-use code point
(`TAMIL_LIG_KSSA` U+E001, which also takes vowel signs,
`TAMIL_LIG_SRI` U+E002) mapped to the sequence's first byte, and
`cursor_mid_cluster()` steps over them. The
font has no look-behind, so the editor shows a mark without a base on
a dotted circle (`build_line_view()`, which maps it to the mark's
byte); elsewhere (titles, status) such a mark stays invisible.
`lv_draw_character()` (the bold / italic redraw in
`line_deco_draw_cb()`) has no look-ahead either: it draws
`tamil_draw_cp()`, a plane-15 private-use code point standing for the
joined glyph. Left / Right step over a cursor position between a base
and its mark. Blobs are matched to a slot by
line height and cell width, and only the family the board renders with
is embedded.

**Devanagari, Bengali and Telugu fonts and shaping**
(`components/fonts/indic_font.c`, `include/indic_font.h`,
`deva/deva_layout.ttf`, `deva/deva_{lowres,hires}_NN.bin`,
`deva/deva_tables.h`, the same under `beng/` and `telu/`, licenses in
`deva/LICENSE.txt` / `beng/LICENSE.txt` / `telu/LICENSE.txt`; HarfBuzz in
`components/harfbuzz/`; compiled with `DRAFTLING_HAS_INDIC_SHAPING`).
These scripts need real shaping -- conjuncts and half forms, reph, ra-
and ya-phala, Telugu below-base (vattu) forms, vowel signs before or
around their cluster, per-base
mark positions, about 170 GSUB lookups in Noto Sans Devanagari -- so
the editor shapes them on the device: `build_line_view()` hands each
run of one script (`indic_script()`: Devanagari, Bengali, Telugu, or
the joiners and dandas, which go with any) to `indic_shape()`, which
runs HarfBuzz (`HB_TINY`, a few ms per line, the first call ~200 ms
for the shape plan; results of runs up to 512 bytes are kept in a
64-entry cache keyed by script and text) on the script's
`<s>_layout.ttf` -- the font subset to the script's repertoire and its
GSUB closure with outlines and hinting removed (cmap, GDEF, GSUB,
GPOS, head, hhea, hmtx, maxp; 78 KB Devanagari, 37 KB Bengali, 28 KB
Telugu) -- and
turns every output glyph into private-use code points that
`indic_font.c` draws from 1 bpp bitmaps by global glyph id (the
Devanagari glyphs first, then the Bengali ones, then the Telugu ones;
671 + 384 + 731, at most 2048): a
spacing glyph is U+100000 + gid * 32 + advance correction (HarfBuzz's
kerning, 20-unit steps); a mark at the pen is U+FC000 + gid; a mark
with an offset is two code points, U+F8000 | dx << 6 | dy (8- /
10-unit steps) and U+FC800 + gid, and the first draws the mark (LVGL
passes it the next code point) while the second draws nothing.
U+F0000..U+F7FFF belong to the Tamil font. Each code maps (d2r) to
HarfBuzz's cluster, which never decreases. `cursor_mid_cluster()`
steps over positions inside a syllable (`indic_mid_cluster()`),
`indic_cp_cells()` gives an upper bound in cells, and the e-paper
typing fast path is off on Devanagari, Bengali and Telugu lines. Text
outside the editor (titles, file names) is drawn unshaped from the
nominal glyphs (`DEVA_CMAP`, `BENG_CMAP`, `TELU_CMAP`; the dandas from
the first script compiled in). `tools/gen_indic_font.py deva|beng|telu`
writes the data (byte-identical Devanagari output to the former
`gen_deva_font.py`): the pixel size per slot fits the tall line for
all but 0.2 % of a synthetic set of syllables (every consonant with
every vowel sign, modifier and reph, all two-consonant conjuncts with
the below-base signs -- for Telugu, the vowel signs above the stack;
the rare vocalic rr / l signs are left out),
with the same hinting thresholds as the Tamil fonts. HarfBuzz uses
about 1.3 KB of stack per call; the LVGL task has 12 KB
(`lvgl_port.cpp`). Host test:
`components/fonts/test/host/run.sh` (builds indic_font.c and HarfBuzz
natively, shapes and draws Devanagari, Bengali and Telugu sample lines into a
PGM image, checks every glyph, the cache and the character classes);
run it after changing the shaping code or data.

**Editor integration** (`editor_ui.cpp`, `DRAFTLING_HAS_IME`):
`handle_editor_key()` hands typed keys -- and Space / Enter /
Backspace / arrows / Esc while composing -- to `ime_handle_key()`
after the Ctrl block and before the special-key switch; Ctrl / Alt /
Win combinations and F-keys call `ime_finish()` first. Width estimates
(`utf8_cells_in_bytes()`: status bar fitting, title truncation, the
e-paper typing fast path) count CJK characters as two cells
(`cjk_cp_is_wide()` in `kb_layout/include/cjk_width.h`, shared with
the CJK font driver and the input methods), Tamil by
`tamil_cp_cells()` and Devanagari / Bengali / Telugu by `indic_cp_cells()`
(`cp_cells()`,
which needs the code points around). The small text
fields (search, file names, WiFi) are not wired to the input methods.

**Dictionaries** (`components/ime/tools/gen_ime_dicts.py`, licenses in
`components/ime/dict/LICENSE.txt`):
- `ja.bin` from the Mozc OSS dictionary (`src/data/dictionary_oss`,
  `dictionary0*.txt` + `id.def`, BSD-3 / IPAdic notice): content words
  with cost <= 4500, proper nouns <= 3500, all particles and auxiliary
  verbs; hiragana spellings only when cost <= 2000 and ranked +500
  (so the kanji comes first, except for particles); katakana spellings
  only for nouns with cost <= 4000. About 30,800 readings, 1.1 MB.
- `zh.bin` from AOSP PinyinIME `rawdict_utf16_65105_freq.txt` (Apache
  2.0), grouped by pinyin, cost = 8000 - 500 ln(freq + 1). About
  39,000 keys, 1.1 MB.
After changing a dictionary, regenerate the ja / zh font sets too
(their repertoire includes the dictionary's characters).

## Feature packs

A feature pack is an optional feature that the released images (the
web flasher, the Linux packages, the deployed web client) leave out;
users who want it build the firmware themselves (user docs:
`BUILDING.md`, "Feature packs"). The only one so far is `neo` (NEO
projects, `CONFIG_DRAFTLING_FEATURE_NEO`), kept out of the flasher
because setting up its synchronisation needs a good knowledge of Git
(a repository shared with NEO, its token in `git.cfg`, the conflict
copies).

- Kconfig: one `DRAFTLING_FEATURE_<NAME>` bool per pack, default n, in
  the "DRAFTLING Feature Packs" menu of
  `components/editor/Kconfig.projbuild`, turned on by
  `firmware/sdkconfig.defaults.feature_<name>`.
- `idf.py --feature-pack <name>[,<name>...]` (`firmware/idf_ext.py`,
  environment variable `DRAFTLING_FEATURE_PACKS`), combinable with
  `--lang-pack`: the build directory becomes `build/<variant>/<board>`,
  `<variant>` being the language pack (unless default) and the sorted
  feature packs joined with `+` (`build/neo/<board>`,
  `build/jkv+neo/<board>`); `sdkconfig.defaults.feature_<name>` is
  appended to `SDKCONFIG_DEFAULTS` after the language pack's. The board
  id in the image (`DRAFTLING_BOARD_ID`, the build directory's last
  part) stays the preset name.
- `idf_ext.py` always passes `-DDRAFTLING_FEATURE_PACKS=<list>` (empty
  for none), and the top-level `CMakeLists.txt` stops with "Feature pack
  mismatch" when any known pack (`FEATURE_PACKS` there) is on in the
  sdkconfig without being asked for, or the reverse -- so a pack turned
  on in menuconfig in `build/<board>` never reaches a release image.
- `build_release.sh` unsets `DRAFTLING_FEATURE_PACKS`; the flasher gets
  no feature-pack images.
- Linux and web: the `FEATURES` make variable (`linux/draftling.mk`,
  `web_client/client.mk`, `KNOWN_FEATURES`); the online demo has none.

To add a feature pack: the Kconfig bool, `sdkconfig.defaults.feature_<name>`,
the name in `FEATURE_PACKS` of `idf_ext.py` and `CMakeLists.txt` and in
`KNOWN_FEATURES` of the two makefiles, source selection in the
component `CMakeLists.txt` and the makefiles (including
`online_demo/variant.mk`), `#if` gates in shared code, and the table in
`BUILDING.md`.

## Hardware Definitions in Kconfig.projbuild

There are three Kconfig.projbuild files that expose project-specific
menuconfig options: the two below, and `components/editor/
Kconfig.projbuild` (the key queue, and the "DRAFTLING Feature Packs"
menu, see "Feature packs").

### main/Kconfig.projbuild -- Hardware Configuration

This file defines the **DRAFTLING Configuration** menu with the following
options:

#### Hardware Model (DRAFTLING_HARDWARE_MODEL)

A `choice` that selects the target board. Both options are
ESP32-S3-only (`depends on IDF_TARGET_ESP32S3`):

- **DRAFTLING_MODEL_WAVESHARE_RLCD42** -- Waveshare ESP32-S3-RLCD-4.2
  with a 400x300 reflective LCD and GPIO18 deep-sleep wakeup button.
  Every chip on the board is on the always-on 3.3 V rail, so its board file
  quiets the unused ones once per boot (`rlcd42_quiet_peripherals()`,
  on a temporary I2C bus: SHTC3 sleep command, ES7210 / ES8311
  power-down sequences from esp_codec_dev, PCF85063 CLKOUT off,
  speaker amplifier GPIO46 low). `pre_sleep_rlcd42_deinit()` releases
  the SD card, calls `display_deep_sleep_prepare()` (ST7305 DISPOFF +
  SLPIN, panel control lines parked and held) and holds the amplifier
  and I2S lines low; `rlcd42_release_held_pins()` undoes the holds at
  the next boot before `display_init()`. *Requires ESP32-S3.*
- **DRAFTLING_MODEL_M5STACK_PAPERS3** -- M5Stack PaperS3 with a
  4.7" 540x960 ED047TC1 e-paper driven by the `vroland/epdiy`
  library (with the in-tree `epd_board_papers3` board definition),
  on-board MicroSD on SPI3, BOOT button on GPIO0 used as
  the EXT0 deep-sleep wake source (the only RTC-capable user-input
  GPIO on the board). *Requires ESP32-S3.*
- **DRAFTLING_MODEL_ELECROW_CROWPANEL_50** -- Elecrow CrowPanel ESP32
  HMI 5.0" (DIS07050H, `main/boards/elecrow_crowpanel_50.h`):
  ESP32-S3-WROOM-1-N4R8 (4 MB flash, `partitions_4mb.csv`), 5" 800x480
  RGB parallel panel (`display_rgb.cpp`, Sunton 8048S043C data lines,
  PCLK on GPIO0, 16 MHz as in Elecrow's ESP-IDF example; 12 MHz flickered), Hack fonts (HIDPI), GT911 touch on I2C
  SDA=19/SCL=20 polled without INT (RST/INT on a PCA9557 at 0x18 on
  v3.0), MicroSD on SPI (CS=10, MOSI=11, SCK=12, MISO=13), LEDC
  backlight on GPIO2 at 15 kHz (`DRAFTLING_BACKLIGHT_PWM_HZ`, a
  prompted int for every direct-GPIO RGB board and the Tab5 (25 kHz:
  the BSP's 5 kHz flickered; `display_mipi_dsi.cpp` sets it after
  `bsp_display_new_with_handles()`), 1 kHz elsewhere: the
  MT9201 LED driver whined at 1 kHz and flickered at 25 kHz), CH340 USB-UART (no USB MSC / Kermit), no battery
  monitor. No GPIO wake (`DRAFTLING_WAKEUP_GPIO` -1, wake by RESET):
  BOOT (GPIO0) is wired through a 0 ohm link to the LCD's pixel clock
  input with no pull-up resistor, the panel supply follows the chip's
  EN line (so it stays on in deep sleep), and on hardware the panel
  held GPIO0 LOW after the scan-out was stopped, so standby could
  never arm EXT0 on it. `pre_sleep_crowpanel_50_deinit()` stops the
  panel and latches the backlight off. Pins and timings from Elecrow's
  v3.0 PlatformIO example. *Requires ESP32-S3.*
- **DRAFTLING_MODEL_VIEWE_UEDX80480043** -- VIEWE UEDX80480043E-WB-A
  / -WB-B (one build for both; VIEWE states there is no software
  difference, `main/boards/viewe_uedx80480043.h`): ESP32-S3 N16R8,
  4.3" 800x480 ST7262 RGB panel (`display_rgb.cpp`,
  `DRAFTLING_RGB_BOARD_UEDX80480043`) on the Sunton ESP32-8048S043C
  pin map, with the timings of VIEWE's ESP-IDF BSP
  (`viewesmart/bsp_uedx80480043_wb_a` 1.0.0: 16 MHz, hsync 4/40/20,
  vsync 4/16/16, PCLK active-negative), Hack fonts (HIDPI). GT911
  touch on I2C SDA=19/SCL=20, RST=GPIO38, polled (INT reaches GPIO18
  but the BSP leaves it unused; the touchscreen component probes both
  addresses). MicroSD on SPI (CS=10, MOSI=11, SCK=12, MISO=13), LEDC
  backlight on GPIO2 at 15 kHz (`DRAFTLING_BACKLIGHT_PWM_HZ`; the BSP's
  5 kHz whined audibly), BOOT (GPIO0) wake,
  CH340C USB-UART (no USB MSC / Kermit), USB-powered with no battery
  input. `pre_sleep_viewe_uedx80480043_deinit()` puts the GT911 to sleep,
  releases the SD card, stops the panel and latches the backlight
  off (standby about 30 mA).
  *Requires ESP32-S3.*
- **DRAFTLING_MODEL_WAVESHARE_TOUCH_LCD_7B** -- Waveshare
  ESP32-S3-Touch-LCD-7B (`main/boards/waveshare_touch_lcd_7b.h`; not
  the 800x480 Touch-LCD-7): ESP32-S3-WROOM-1-N16R8, 7" 1024x600 RGB
  panel (`display_rgb.cpp` with `DRAFTLING_RGB_BOARD_CONFIGURED`,
  `ws7b_display_init()`: data B3-B7 = 14, 38, 18, 17, 10, G2-G7 = 39,
  0, 45, 48, 47, 21, R3-R7 = 1, 2, 42, 41, 40; PCLK=7, DE=5, HSYNC=46,
  VSYNC=3; 30 MHz, hsync 162/152/48, vsync 45/13/3, PCLK active
  negative, from Waveshare's `rgb_lcd_port.h`), Hack fonts (HIDPI).
  GT911 touch on I2C SDA=8 / SCL=9, INT=4, RST on the IO EXTENSION
  expander (see `components/io_expander/`), which also switches and
  dims the backlight and reads the battery (`battery_init_external()`,
  1:3 divider). MicroSD on SDMMC 1-bit (CLK=12, CMD=11, D0=13; D3 /
  CS on EXIO4, held high). The USB-C port on the native USB (EXIO5
  low selects USB over CAN): SD card via USB and Sync via browser; the
  second USB-C port is a UART bridge (console). CS8501 charger, no
  charging state. No GPIO wake (`DRAFTLING_WAKEUP_GPIO` -1): GPIO0
  (BOOT) is the panel's G3 line; the device wakes by RESET.
  `pre_sleep_ws7b_deinit()` puts the GT911 to sleep, releases the SD
  card, stops the panel (backlight off, RGB lines held LOW) and
  switches the LCD supply (EXIO6) off; `ws_ioext_init()` switches it
  on again at boot. *Requires ESP32-S3.*
- **DRAFTLING_MODEL_GUITION_JC4827W543C** -- Guition JC4827W543C
  (`main/boards/guition_jc4827w543c.h`): ESP32-S3-WROOM-1-N4R8 (4 MB
  flash, `partitions_4mb.csv`), 4.3" 480x272 NV3041A QSPI panel
  (`display_nv3041a.cpp`; CS=45, SCK=47, D0-D3=21/48/40/39, same QSPI
  pins as the JC3248W535), LEDC backlight on GPIO1 at 5 kHz, GT911
  touch on I2C SDA=8/SCL=4, INT=3, RST=38 (native 480x272 frame, no
  swap / mirror), MicroSD on SPI3 (CS=10, MOSI=11, SCK=12, MISO=13),
  BOOT (GPIO0) wake, no battery level indication (IP5306 charger only,
  no battery voltage meter wired to the ESP32-S3). The
  unused NS4168 I2S amplifier (LRCLK=2, BCLK=42, DIN=41; no enable
  GPIO) has its lines driven LOW at boot (`jc4827w543c_quiet_speaker()`
  in its board file) and held LOW through deep sleep.
  `pre_sleep_jc4827w543c_deinit()` puts the GT911 to sleep, releases
  the SD card, holds the amplifier lines and calls
  `display_deep_sleep_prepare()`. No USB MSC / Kermit (native USB vs.
  bridge not confirmed).
  *Requires ESP32-S3.*
- **DRAFTLING_MODEL_FREENOVE_FNK0104A** -- Freenove FNK0104A: 2.8"
  ILI9341 color SPI LCD, 320x240, no touch, on-board MicroSD on
  SDMMC, BOOT button on GPIO0 as the wake source. *Requires ESP32-S3.*
- **DRAFTLING_MODEL_FREENOVE_FNK0104B** -- same 2.8" ILI9341 panel
  and SPI wiring as FNK0104A, plus an on-board FT6336U I2C
  capacitive touch controller. *Requires ESP32-S3.*
- **DRAFTLING_MODEL_FREENOVE_FNK0104S** -- Freenove FNK0104S: 4.0"
  ST7796 color SPI LCD, 480x320, with an on-board FT6336U I2C touch
  controller. The same build runs the Hosyond ES3C40P (lcdwiki.com
  "4.0inch ESP32-S3 Display"), a copy of the board with another
  ST7796S IPS panel. `st7796_init_sequence()` in `display_ili9341.cpp`
  is the ES3C40P vendor's sequence (with a landscape MADCTL), which
  shows a correct picture on both panels; with the earlier sequence
  from Freenove's TFT_eSPI setup the ES3C40P's picture sat shifted
  right, with uninitialised RAM at the right edge (probably the
  vendor's 0xE4 0x31, a command the ST7796S datasheet does not
  document, makes the difference). *Requires ESP32-S3.*
- **DRAFTLING_MODEL_FREENOVE_FNK0104N** -- Freenove FNK0104N: 3.5"
  320x480 ST77922 QSPI color LCD (`display_st77922.cpp`), rendered
  landscape at 480x320 via a 90-degree base rotation. MicroSD on
  SDMMC 1-bit (CLK=5, CMD=4, D0=6), battery on GPIO8 (1:2 divider),
  BOOT (GPIO0) wake. Touch is the ST77922's own touch interface
  (`DRAFTLING_TOUCH_ST77922`, I2C 0x55 on SDA=38/SCL=39, INT=47,
  RST=48), reported in the panel's native frame (no swap/mirror). The
  unused on-board WS2812 LED (GPIO40,
  `BOARD_WS2812_PIN`) is switched off at boot by `ws2812_off()` in
  main.cpp. *Requires ESP32-S3.*
- **DRAFTLING_MODEL_MICROJOURNAL_REV5** -- MicroJournal Rev 5.0 and
  5.1 (github.com/unkyulee/micro-journal `rev.5/5.0`, `rev.5/5.1`;
  one build, `main/boards/microjournal_rev5.h`) writerdeck: ESP32-S3
  N16R8, 2.8" color LCD (320x240 landscape) -- an ILI9341 on 5.0, an
  ST7789 on 5.1 (same wiring, new enclosure), detected at boot over
  the panel's SDO line (`DRAFTLING_DISPLAY_SPI_TFT_AUTODETECT`, see
  `display_ili9341.cpp` above),
  shared-SPI MicroSD reader and native USB host keyboard; Bluetooth is
  disabled in this build. GPIO0 is reserved for hardware power control,
  not a wake button (`DRAFTLING_WAKEUP_GPIO` is -1, so standby arms no
  EXT0 wake and main.cpp skips the wakeup-button poller; after deep
  sleep the device wakes only by reset or power cycle). The console
  is on UART because USB-OTG host and USB-Serial/JTAG share the
  internal PHY; `usb_kbd_init()` installs the USB Host library itself
  (no BSP). Backlight control is disabled. *Requires ESP32-S3.*
- **DRAFTLING_MODEL_MICROJOURNAL_REV6** -- MicroJournal Rev.6
  (github.com/unkyulee/micro-journal `rev.6/6.0`,
  `main/boards/microjournal_rev6.h`): ESP32-S3 DevKitC N16R8 (preset
  `microjournal_rev6`) or N8R2 (preset `microjournal_rev6_n8r2`, which
  adds `sdkconfig.defaults.microjournal_rev6_n8r2`: quad PSRAM, 8 MB
  flash, `partitions_8mb.csv`; an image for the other module stops at
  boot), the Rev
  5 display and MicroSD wiring (the display module's slot, CS=GPIO9;
  ILI9341 or ST7789 detected at boot, rotate 180) and a 48-key
  keyboard: a 4 x 12 matrix, rows GPIO15-18, columns
  1, 2, 42, 41, 40, 39, 45, 48, 47, 21, 20, 19 (upstream
  micro-journal-mcu `keypad_48.cpp`), read by `components/matrix_kbd`.
  The keymap is the Rev.6's key positions plus what Draftling needs:
  top-left (the Rev.6 menu key) = Esc, Lower + it = F1, Lower + `-` /
  `=` = one-shot Ctrl / Alt, Lower + `[` = Tab, Lower + arrows = Home /
  PgDn / PgUp / End, Shift + Backspace = Delete; HARDWARE.md has the
  user's table (keep the two in step). GPIO19 / GPIO20 (native USB)
  are columns, so `DRAFTLING_NATIVE_USB_PINS_TAKEN`, no USB MSC /
  Kermit, console on UART0 only (`CONFIG_ESP_CONSOLE_SECONDARY_NONE`),
  flashing through the DevKitC's UART port. No Bluetooth
  (`DRAFTLING_NO_BLUETOOTH`, `CONFIG_BT_ENABLED=n`, no
  `sdkconfig.defaults.bluetooth` in the preset). No wake GPIO: the
  pre-sleep hook arms an EXT1 any-low wake on the rows
  (`matrix_kbd_prepare_sleep()`). No battery monitor or backlight
  control. The stock firmware 2.x keeps documents in internal flash;
  Draftling uses the MicroSD slot.
  *Requires ESP32-S3.*
- **DRAFTLING_MODEL_MICROJOURNAL_REV8** -- MicroJournal Rev.8
  "Melodica" (github.com/unkyulee/micro-journal `rev.8/8.0`,
  `main/boards/microjournal_rev8.h`): ESP32-S3-DevKitC-1 N16R8, 4.2"
  400x300 Osptek YDP420H001-V3 reflective LCD (ST7306) on SPI3
  (MOSI=11, SCK=12, CS=10, DC=46, RST=3; `display_rlcd.cpp` with
  `DRAFTLING_RLCD_PANEL_YDP420`; the older "type 1" module,
  `DRAFTLING_RLCD_REV8_TYPE1`, in the same image: display type 2 by
  default, Ctrl+Alt+D switches, `DRAFTLING_DISPLAY_SWITCHABLE`), and a 69-key ISO keyboard as an
  8 x 9 diode matrix (rows 8,18,17,16,15,7,6,5; columns
  1,2,42,41,40,39,45,48,47; `components/matrix_kbd`, keymap
  `KBD_LAYERS[2]`: base and Fn = `MKBD_LAYER(1)`, no Shift layer). Key numbers,
  pins and the bottom row's modifiers follow the upstream firmware
  (micro-journal-mcu `Keypad_68.cpp`, the RLCD `KeyboardScreen.cpp`
  BLE map); the ISO key left of Z sends 0x35 (keycap ` ~), the key
  left of Enter 0x31; Fn + number row = F1..F12, Fn + arrows = Page
  Up / Down, Home / End; key 69 (optional encoder push) = F1. No
  MicroSD slot: the preset appends `sdkconfig.defaults.storage_flash_16mb`
  (8 MB storage). No Bluetooth (`DRAFTLING_NO_BLUETOOTH`,
  `CONFIG_BT_ENABLED=n`), no battery monitor, no wake button
  (`DRAFTLING_WAKEUP_GPIO` -1): `pre_sleep_rev8_deinit()` parks the
  panel (`display_deep_sleep_prepare()`) and arms EXT1 any-low on the
  row mask `matrix_kbd_prepare_sleep()` returns, so any key wakes it;
  `rev8_release_held_pins()` releases the panel holds at boot. The
  DevKitC-1's "USB" port is the native USB (`DRAFTLING_HAS_USB_MSC`,
  so Sync via browser; "SD card via USB" is off with flash storage),
  its "UART" port the console. *Requires ESP32-S3.*
- **DRAFTLING_MODEL_LILYGO_T5_47_S3** -- LilyGO T5 4.7" e-paper, ESP32-S3
  version (V2.3; `main/boards/lilygo_t5_47_s3.h`), not the T5 E-Paper
  S3 Pro: 960x540 ED047TC1 whose output enable, mode, STV, panel
  supplies and row latch sit behind a 74HC4094 shift register (DATA=13,
  CLK=12, STR=0 -- the BOOT net), so epdiy's S3 LCD path (LE and STV
  as GPIOs) cannot drive it. `DRAFTLING_DISPLAY_T5_47_EPD` compiles
  `display_h752.cpp`, which it shares with the original H752, against
  the vendored FastEPD's `BB_PANEL_LILYGO_T5_47_S3`, a Draftling
  addition to `components/fastepd` (D0-D7 = 8,1,2,3,4,5,6,7 -- LilyGO's
  S3 driver permutes them only to reuse the ESP32 I2S LUTs; CKV=38,
  STH=40 as the i80 CS, CKH=41, dummy D/C GPIO39; LilyGO shift-register
  callbacks as for BB_PANEL_LILYGO_T5PRO). Every refresh uses FastEPD's
  `partialUpdate()` (`EPD47_PARTIAL_ONLY`; the H752 keeps its flashing
  `fullUpdate()`): a "full" refresh (requested, most of the screen
  dirty, or every `DRAFTLING_EPD_FULL_REFRESH_INTERVAL` partials, 8 on
  this board) loads the previous plane with the inverse of the new
  frame and drives all rows, so every pixel is re-driven, like the
  SSD1677 full refresh of `display_ws_epd397.cpp`. For this panel only,
  FastEPD drives the 74HC4094 through the GPIO registers
  (`bbepSendShiftDataFast()`), uses 8 partial passes
  (`EPD47_PARTIAL_PASSES`) of at least 15 ms each
  (`EPD47_PARTIAL_PASS_MIN_US`, `setPartialPassTime()`: a pixel keeps
  its drive until its row is written again, so the time between passes
  is drive time), and ends each frame as LilyGO's `epd_end_frame()`
  (OE and MODE off, two CKV pulses) before power-off. Measured on
  hardware: every update that changes pixels darkens the whole screen
  evenly, also the rows it does not drive, while updates without
  changes do not. `touchup_cb()` corrects it once typing pauses for
  `EPD47_TOUCHUP_IDLE_MS` (1 s): one pass with the previous plane all
  black, so every white pixel is lightened and the black ones are left
  alone; after every keystroke it flickered. FastEPD can also step the
  gate driver through rows outside the update without sending them
  (`T547_SKIP_ROWS`, off: several times faster, but more darkening).
  That is the standard method; the fast one, the default
  (`DRAFTLING_EPD_T5_47_PULSE`), is the pulse engine `epd_pulse.cpp`
  with one scan of the panel as an activation: `FASTEPD::maskScan()`
  (a Draftling addition) sends the engine's drive mask, starting the LCD
  peripheral and its DMA channel by itself between two transactions of
  esp_lcd's i80 driver, whose queue and interrupt handler cost about
  45 us per row (34 ms for the whole panel, 11 ms this way). A pixel keeps its
  drive until the next scan, so scans start
  `DRAFTLING_EPD_T5_47_PULSE_US` (16 ms) apart, on core 1 above the LVGL
  task's priority (`own_core`), and a neutral scan ends each burst
  before the rails go off. A changed pixel gets
  `DRAFTLING_EPD_T5_47_PULSE_DRIVES` (12) drives; with many pixels
  changing, one activation counts as several drives (`pulse_units()`),
  since updating their budgets takes longer than a scan. Found with
  a camera: every scan darkens the white pixels of all rows it opens,
  driven or not (28 neutral scans of the whole panel: 27 %; the neutral
  level is not VCOM), which showed as ghosts of old text and, with
  lightening scans against it, as flicker. So `maskScan()` opens only
  the changed rows: it steps over the rows above with CKV pulses of
  about 0.1 us (`T547_SKIP_HIGH`; much shorter ones are not counted),
  and ends the scan by switching the gate driver's MODE off, which also
  resets its row counter. The short pulses still darken a little near
  the gate drivers, so each scan opens every `T547_REFRESH_ROWS`-th (8th)
  of those rows in full, lightens its white pixels and sets it back to
  neutral in the next scan. Within the changed rows each scan lightens
  the white pixels of a fifth of them (`PULSE_WHITE_ROWS`), and the
  touch-up (`settle`) those of all rows used, for 5 drives, once typing
  has paused for 1 s;
  the clean refresh is the standard method's "full" one with 12 passes
  instead of 8, which left dark traces.
  With `clean_large` every change of more than 1/6 of the frame is shown
  with it (about 450 ms): driving only the changed pixels left ghosts of the
  old text when a full screen was erased. Hack fonts (HIDPI), MicroSD
  on SPI3 (CS=42, MOSI=15, SCK=11, MISO=16), user button IO21 as the
  wake source; no touch, front-light or battery level yet (touch on
  I2C 18/17 INT 47; the GPIO14 battery divider is reported to be live
  only while the panel supply is on). `pre_sleep_t5_47_deinit()` saves,
  releases the card and powers the panel down. Presets:
  `lilygo_t5_47_s3` (USB-C as USB device: MSC + Kermit) and
  `microjournal_rev7` (github.com/unkyulee/micro-journal `rev.7/7.0`:
  the same board with `DRAFTLING_USB_HOST_NATIVE` and no Bluetooth, its built-in QMK
  keyboard on a Pico plugged into the USB-C port; VBUS comes from the
  device's battery boost module, the T5 does not source it). The stock
  Rev.7 firmware keeps documents in internal flash; Draftling uses the
  T5's MicroSD slot, which is reachable in the Rev.7 enclosure. *Requires ESP32-S3.*
- **DRAFTLING_MODEL_XTEINK_X4_PRO** -- Xteink X4 Pro: 4.26" 800x480
  e-paper panel over SPI, one of three controllers (SSD1677, UC8179,
  UC8279) auto-detected at boot by
  `components/display/display_xteink_epd.cpp`. GT911 touch and a
  CW2017 fuel gauge on a shared I2C bus, dual-channel PWM front-light,
  on-board MicroSD on SDMMC. Left/Right buttons inject Page Up / Page
  Down; Power is the wake source, and also puts the device to sleep on
  a short press (there is no hardware power-off latch on this board)
  or forgets BLE keyboards on a 2 s hold. The short press goes through
  `editor_ui_request_sleep()`, so unsaved changes get the Ctrl+P
  Save / Discard / Cancel prompt first (same on the reTerminal
  Sticky). The enclosure's cover
  overlaps the panel; the user-adjustable screen margins (see below)
  compensate. `app_main()` power-cycles the GT911 (via its active-low
  `TOUCH_POWER_EN_PIN`) very early, *before* the shared I2C bus is
  created, and calls `gpio_deep_sleep_hold_dis()` first: a warm reboot
  (`esp_restart()` from the Settings "restart to apply" prompt, a panic,
  a watchdog) does not reset the I2C peripheral or the GT911, so
  without the power-cycle the controller comes up wedged on the bus and
  touch is dead until the next deep-sleep cycle. See HARDWARE.md.
  *Requires ESP32-S3.*
- **DRAFTLING_MODEL_XTEINK_X4_CLASSIC** -- Xteink X4 Classic (a.k.a.
  "X4 v2"): the buttons-only, no-front-light sibling of the X4 Pro.
  Same ESP32-S3, same 800x480 panel and `display_xteink_epd.cpp`
  controller stack (DC/RST/BUSY on 14/10/18 instead of 18/14/6), same
  CW2017 gauge and SDMMC slot. `CONFIG_DRAFTLING_TOUCHSCREEN` and
  `CONFIG_DRAFTLING_DISPLAY_HAS_BACKLIGHT` are both off. Eight buttons
  (`xteink_x4_classic_btn_init()`) drive the editor with
  no keyboard, the same buttons-only model as the CrowPanel: Power
  (GPIO3) = F1 / forget-keyboards, side keys = Up/Down, bottom keys =
  Left/Right/Enter/Esc. The derived symbol `DRAFTLING_MODEL_XTEINK_X4`
  is set for both this and the X4 Pro and gates the code common to
  the two. See HARDWARE.md. *Requires ESP32-S3.*
- **DRAFTLING_MODEL_ELECROW_CROWPANEL_579** -- Elecrow CrowPanel
  ESP32-S3 5.79" E-Paper HMI Display: 792x272 black/white e-paper
  panel built from two SSD1683 controllers over plain SPI, driven by
  `components/display/display_ssd1683.cpp`. On-board MicroSD on its
  own SPI bus. Menu button (GPIO2) is the deep-sleep wake source and
  doubles as F1 / forget-keyboards; Back button + a 3-way dial
  switch (Up/Down/OK) provide full menu navigation without a
  keyboard. No on-board battery monitor. See HARDWARE.md.
  *Requires ESP32-S3.*
- **DRAFTLING_MODEL_WAVESHARE_EPAPER_397** -- Waveshare
  ESP32-S3-ePaper-3.97: 3.97" 800x480 black/white e-paper panel driven
  over plain SPI by `components/display/display_ws_epd397.cpp`, using
  the same SSD1677-family differential-refresh protocol as the Xteink
  X4 Pro's SSD1677 path. No touch controller; four discrete
  active-low buttons (Up/Function/Down plus BOOT) stand in for it.
  Battery and the e-paper panel's own supply rail are both managed by
  an on-board AXP2101 PMIC on I2C. On-board MicroSD on SDMMC 1-bit.
  *Requires ESP32-S3.*
- **DRAFTLING_MODEL_SEEED_TRMNL_75_OG_DIY** -- Seeed Studio TRMNL
  7.5" (OG) DIY Kit (`main/boards/seeed_trmnl_75_og_diy.h`): a XIAO
  ESP32-S3 Plus (16 MB flash, 8 MB octal PSRAM) on Seeed's XIAO ePaper
  Display Board EE04 with the reTerminal E1001's 7.5" 800x480 UC8179
  panel, driven by `display_seeed_e1001.cpp` with this board's pins
  (SCK=7, MOSI=9, no MISO, CS=44, DC=10, RST=38, BUSY=4, panel supply
  enable GPIO43 HIGH; as in Seeed's TRMNL firmware and Seeed_GFX
  `USE_XIAO_EPAPER_DISPLAY_BOARD_EE04`). The preset was first the
  E1001 build, whose pins this board does not share: the panel showed
  nothing. GPIO43 / GPIO44 are the UART0 pins, so the console is on
  the native USB (`CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG`). No MicroSD
  slot: the preset appends `sdkconfig.defaults.storage_flash_16mb`.
  Battery ADC GPIO1, 1:2 divider enabled by GPIO6. Buttons D1 (GPIO2)
  / D2 (GPIO3) = Page Up / Page Down (`trmnl_btn_init()`), D4 (GPIO5,
  "KEY3") the wake source and 2 s forget-keyboards hold.
  `pre_sleep_seeed_trmnl_75_og_diy_deinit()` sends the panel to deep
  sleep, switches its supply off and arms `gpio_deep_sleep_hold_en()`;
  `app_main()` calls `gpio_deep_sleep_hold_dis()` first thing. No USB
  MSC / Kermit (documents in flash). *Requires ESP32-S3.*
- **DRAFTLING_MODEL_DRAFTEK_EXP001** -- Draftek experiment #001
  (github.com/clackups/draftek `experimental/001`,
  `main/boards/draftek_exp001.h`): a WEMOS LOLIN S3 Pro
  (ESP32-S3-WROOM-1, 16 MB flash, 8 MB octal PSRAM) wired to a
  Waveshare 7.5inch e-Paper HAT (V2), an 800x480 UC8179 panel, driven
  by `display_seeed_e1001.cpp` with the experiment's temporary wiring
  (MOSI=4, SCK=5, CS=6, DC=7, RST=15, BUSY=16, no MISO; the HAT's
  PWR pin on GPIO17 is the panel supply enable, `power_en`). MicroSD on
  the LOLIN's own slot, SPI3 (MOSI=11, MISO=13, SCK=12, CS=46). Battery
  ADC GPIO3, 1:2 divider, connected only once the board's "VBAT"
  solder jumper is closed. BOOT (GPIO0) is the wake source and 2 s
  forget-keyboards hold; WS2812 on GPIO38 switched off at boot
  (`BOARD_WS2812_PIN`). USB-C is the native USB: USB MSC and Kermit.
  `pre_sleep_draftek_deinit()` saves, releases the card, sends
  the panel to deep sleep with its supply off and arms
  `gpio_deep_sleep_hold_en()`; `app_main()` releases it first thing,
  as on the TRMNL kit. *Requires ESP32-S3.*
- **DRAFTLING_MODEL_DRAFTEK_EXP002** -- Draftek experiment #002
  (github.com/clackups/draftek `experimental/002`,
  `main/boards/draftek_exp002.h`): the LOLIN S3 Pro of #001 wired to a
  5.83" 648x480 SPI e-paper module (UC8179, `EPD_PANEL_WIDTH` /
  `EPD_PANEL_HEIGHT`), driven by `display_seeed_e1001.cpp` with the
  module's pins: SCL (SCK)=4, SDA (MOSI)=5, RES=6, DC=7,
  CS=15, BUSY=16, no MISO, no supply switch. MicroSD, battery, BOOT,
  WS2812, USB and the pre-sleep hook (`pre_sleep_draftek_deinit()`)
  as on #001. *Requires ESP32-S3.*
- **DRAFTLING_MODEL_DRAFTEK_EXP003** -- Draftek experiment #003
  (github.com/clackups/draftek `experimental/003`,
  `main/boards/draftek_exp003.h`): the LOLIN S3 Pro of #001 wired to a
  JLX384160G-9805-PN module, a 5.1" 384x160 LCD with 4 grey levels
  (ST7586S), driven by `display_st7586.cpp`: SCL=5, SDA=16, CS=7,
  RS (D/C)=15, RST=6, backlight anode LEDA=4 (PWM, active high; the
  module's LEDs take 64-120 mA, so it needs a transistor switch).
  Greybeard fonts, black on white, no anti-aliased text
  (`DRAFTLING_DISPLAY_GRAY`), backlight down to 0 %
  (`DRAFTLING_BACKLIGHT_MIN_PCT`). At 160 px high it is the lowest screen:
  the web file server screen and the "Files outside projects" pop-up
  have a compact form below 200 px. MicroSD, battery, BOOT, WS2812,
  USB and the pre-sleep hook as on #001. *Requires ESP32-S3.*
- **DRAFTLING_MODEL_DRAFTEK_EXP004** -- Draftek experiment #004
  (github.com/clackups/draftek `experimental/004`,
  `main/boards/draftek_exp004.h`): the LOLIN S3 Pro of #001 wired to
  two YDP420H001-V3 modules (4.2" 400x300 reflective LCDs, ST7306),
  driven by `display_rlcd.cpp` as two displays
  (`DRAFTLING_DISPLAY_DUAL`, see "Two displays"). The modules on the
  board are the Rev.8's "type 1" kind although sold as YDP420H001-V3
  (a type 2 frame came out at half height), so both types are compiled
  in, `DRAFTLING_DISPLAY_SWITCHABLE`, type 1 by default. TE pulses at
  about 18 Hz and follows commands 0x34 / 0x35 per panel, a way to
  check from the firmware that a panel receives commands. Wiring: RES=4, D/C=5,
  SCLK=6, SDI=7 shared, CS=16 and 18, TE=15 and 17. The LCD
  driver uses SPI3, so the MicroSD slot is on SPI2
  (`SD_SPI_HOST_NUM`). Greybeard fonts. Battery, BOOT, WS2812, USB and
  the pre-sleep hook as on #001; `app_main()` releases the panel lines
  `display_deep_sleep_prepare()` holds. *Requires ESP32-S3.*
- **DRAFTLING_MODEL_DRAFTEK_EXP005** -- Draftek experiment #005
  (github.com/clackups/draftek `experimental/005`,
  `main/boards/draftek_exp005.h`): the LOLIN S3 Pro of #001 wired to a
  GoodDisplay GDEH0576T81, a 5.76" 920x680 e-paper panel (SSD2677),
  through a DESPI-C02 adapter (RESE switch P3 at 2.2 ohm), driven by
  `display_ssd2677.cpp`: SDI=4, SCK=5, CS=6, D/C=7, RES=15, BUSY=16, no
  supply switch. Hack fonts (HIDPI). Its defaults file sets 240 MHz and a
  10 ms key timer for faster typing. MicroSD, battery, BOOT, WS2812,
  USB and the pre-sleep hook as on #001. *Requires ESP32-S3.*
- **DRAFTLING_MODEL_DRAFTEK_EXP006** -- Draftek experiment #006
  (github.com/clackups/draftek `experimental/006`,
  `main/boards/draftek_exp006.h`): the LOLIN S3 Pro of #001 wired to a
  Sipeed SPI2HDMI module, driven by `display_spi2hdmi.cpp`: SCK=4, CS=5,
  RST=6, IO0-IO3=7, 15, 16, 17, TE=18, QSPI at 40 MHz. Greybeard fonts,
  color. The module needs 5 V, so the board runs from USB: no battery
  level, no no-keyboard sleep, no light sleep. MicroSD, BOOT, WS2812,
  USB and the pre-sleep hook as on #001. *Requires ESP32-S3.*
- **DRAFTLING_MODEL_ZECTRIX_NOTE4** -- ZECTRIX NOTE4 Developer Kit,
  monochrome PCB v1.0 (`main/boards/zectrix_note4.h`). ESP32-S3 N16R8,
  400x300 SSD2683 with pulse refresh, no touch or MicroSD. Use the 16 MB internal storage
  layout with BLE and native USB browser sync. GPIO17 holds power
  from the start of app_main(). GPIO6 supplies the panel (SDA=13,
  SCK=12, CS=11, DC=10, reset=9, BUSY=8). Battery ADC GPIO4, 2:1
  divider, charging active low on GPIO2. Up / Down / Enter on GPIO39 /
  GPIO18 / GPIO0, holds for Escape / sleep / forget keyboards.
  `pre_sleep_note4_deinit()` waits for the white frame, releases panel
  lines, cuts panel power and drops the latch. Down wakes on USB
  or starts on battery. The NOTE4C uses a different display.
- **DRAFTLING_MODEL_SEEED_RETERMINAL_STICKY** -- Seeed reTerminal
  Sticky: the same 3.97" 800x480 panel class as the Waveshare
  ESP32-S3-ePaper-3.97 above, driven by
  `components/display/display_reterminal_sticky.cpp`, but with the
  on-board MicroSD sharing the panel's SPI bus instead of a dedicated
  one, a GT911 capacitive touchscreen on its own I2C bus, and a
  BQ27220 fuel gauge on a second, separate I2C bus. Two page-turn
  buttons (Up/Down) plus a combined Power/AI button (deep-sleep wake;
  short press = sleep, asking first about unsaved changes; 2 s hold =
  forget BLE keyboards) drive the
  editor without a keyboard. 32 MB flash; dual-OTA partition table
  (`partitions_seeed_reterminal_sticky.csv`) so the third-party
  Crosspoint firmware can still be installed later. Pin assignments are triple-sourced from Seeed's
  own documentation and the FreeInk SDK (MIT licensed), which agree;
  see `main/boards/seeed_reterminal_sticky.h` and HARDWARE.md. The
  panel controller is an SSD1677 or an SSD2677, auto-detected (see
  `display_reterminal_sticky.cpp` above). The USB-C port goes through
  a WCH CH343 USB-to-UART bridge, not the ESP32-S3's native USB, so
  "SD card via USB" is not available. On wake, its board file calls
  `gpio_deep_sleep_hold_dis()` before anything else: the digital-pad
  autohold armed by the pre-sleep hook survives the wake reset and
  would otherwise keep GPIO47 (panel power) frozen. It also
  resets the GT911 itself (INT held LOW across the RST rising edge
  and for 50 ms after it, then `tcfg.rst = -1`), like on the X4 Pro:
  with INT floating the chip came up at 0x14 and never reported a
  touch. Switching off is a real power-off on battery:
  `pre_sleep_reterminal_sticky_deinit()` clears the power latch and
  only on USB does `standby_enter_sleep()` go on to deep sleep. The
  latch is a 74AHC1G79 positive-edge D flip-flop (D = PWR_HOLD=GPIO45,
  clock = PWR_LOCK=GPIO46): set PWR_HOLD first, then raise PWR_LOCK;
  driving both pins LOW changes nothing (until the fix it left the
  board on and deep-sleeping on battery). The Power button keeps the
  rail up while held, so `app_main()` sets the latch in its very
  first lines, and the board's sdkconfig skips the
  PSRAM test to shorten the press. Holding the latch through deep
  sleep, as before, drained the cell; once it was empty the chip
  hung, and only the RESET pinhole brought it back.
  *Requires ESP32-S3.*
- **DRAFTLING_MODEL_M5STACK_PAPERMONO** -- M5Stack PaperMono /
  PaperMono-Lite (one build for both; the full PaperMono's NFC and
  LoRa modules are left unused): 3.97" 800x480 SSD1677 e-paper driven
  by `components/display/display_m5_papermono.cpp`, front-light,
  FT6336G touch, MicroSD on SDMMC 1-bit, all on peripherals switched
  by an M5IOE1 IO expander and an M5PM1 power-management chip on the
  shared I2C bus (SDA=47, SCL=48). Its board file brings both chips up
  before `display_init()`: `battery_init_m5pm1()`, then
  `m5ioe1_init()` + `m5ioe1_set_pin()` to power the panel, touch and
  SD card and pulse the panel/touch reset lines. Touch reports a
  480x800 portrait frame (`TOUCH_NATIVE_W/H` 480/800, swap + mirror
  X). Button A (GPIO2) is the wake source, Page Up on a short press
  and forget-keyboards on a 2 s hold; Button B (GPIO3) is Page Down on
  a short press and sleep on a 2 s hold
  (`CONFIG_DRAFTLING_SLEEP_BUTTON_GPIO`); `papermono_btn_init()`
  suppresses the Page Up/Down on a long hold. See
  HARDWARE.md.
  *Requires ESP32-S3.*
- **DRAFTLING_MODEL_WAVESHARE_LCD_316** -- Waveshare ESP32-S3-LCD-3.16:
  3.16" 320x820 portrait ST7701 color LCD on the 16-bit RGB
  interface (`display_rgb.cpp`, `CONFIG_DRAFTLING_RGB_PANEL_ST7701`),
  rendered landscape at 820x320 via a 270-degree base rotation, Hack
  fonts (HIDPI). MicroSD on SDMMC 1-bit (CLK=1, CMD=2, D0=42; CLK/CMD
  shared with the panel's init bus), battery through a 1:2 divider on
  GPIO4, BOOT (GPIO0) as the wake source. No touch. The unused
  QMI8658 IMU (0x6B) and PCF85063 RTC (0x51) on I2C SDA=15/SCL=7 are
  quieted once per boot by `ws_lcd316_quiet_i2c_peripherals()`
  (IMU CTRL1 sensorDisable = Power-Down; RTC Control_2
  COF = 111 = CLKOUT off), right after `display_init()`.
  *Requires ESP32-S3.*
- **DRAFTLING_MODEL_NICEMCU_C5_28IPS** -- NiceMCU-C5E-DEV_2.8IPS:
  XH-C5E_N16R8 module (ESP32-C5, 16 MB flash, 8 MB quad PSRAM), 2.8"
  240x320 ST7789P3 IPS panel (write-only SPI on DC=4, CS=5, SCK=6,
  MOSI=7, sent through PARLIO -- see "Supported Hardware"), rendered
  landscape at 320x240 by MADCTL (0xA0, Adafruit_ST7789 rotation 1);
  the panel's and the touch controller's RST lines are tied to EN.
  Backlight MOSFET on GPIO25 (PWM, active HIGH). Touch on I2C (SDA=24,
  SCL=23, INT=1): the vendor's example uses a CST816D at 0x15, its
  manual lists an FT6336G at 0x38; both share the FocalTech point
  layout, so the FT6336U driver is used with `TOUCH_I2C_ADDR` 0x15 and
  `TOUCH_I2C_ADDR_ALT` 0x38 (`touchscreen_config_t::i2c_addr_alt`: the
  alternate is taken only if it answers and 0x15 does not, since a
  sleeping CST816D answers neither). MicroSD on SPI2 (MISO=8, SCK=9,
  MOSI=10, CS=13). The schematic draws CS on the USB_D+ net (GPIO14),
  but on hardware the card answers only on GPIO13, as the vendor's
  sketch says. CS must be toggled by sdspi: holding it LOW permanently
  mounted the card and saved files but made formatting fail ("card is
  locked"). GPIO13 is the C5's USB D- pin, so the console is UART0
  through the board's CH340C (`CONFIG_ESP_CONSOLE_SECONDARY_NONE`).
  BOOT / user button on GPIO28 = `DRAFTLING_WAKEUP_GPIO`, polled for
  the 2 s forget-keyboards hold only; the C5 cannot wake on it, so
  standby arms no GPIO wake and RESET wakes the device. WS2812 LED
  (GPIO27) switched off at boot. No battery monitor. Touch reports in
  the panel's native portrait frame turned 180 degrees from the
  vendor's upright portrait: swap + mirror Y (mirror X, as on the
  FNK0104B, put lower-right taps in the upper-left corner).
  *Requires ESP32-C5.*
- **DRAFTLING_MODEL_ONEPAGE_C61** -- OnePage Reader
  (github.com/MoveCall/onepage-reader, `main/boards/onepage_c61.h`):
  ESP32-C61HR2, 16 MB flash, 4.26" 800x480 SSD1677 e-paper (the
  Xteink X4 panel) driven by the generic
  `components/display/display_ssd1677_spi.cpp`
  (`DRAFTLING_DISPLAY_SSD1677_SPI`, pins from the board header via
  `display_ssd1677_spi_config()`), Hack fonts (HIDPI), MicroSD on the
  panel's SPI bus. The panel's RST line (GPIO27) also switches the
  supply of the MicroSD card and the microphone; the pre-sleep hook
  parks the bus lines LOW before cutting it. Battery through a 1:2
  divider on GPIO5, USB detect on GPIO11 (charging indicator). Power
  (GPIO2) wakes through EXT1 (`DRAFTLING_WAKEUP_EXT1`; the C61 has no
  EXT0). Buttons (`onepage_btn_init()`): Power 2 s hold =
  sleep, Up (PREV, GPIO6) 2 s hold = forget keyboards; short presses
  (Power = F1, side keys Up / Down, four front keys Esc / Left / Right
  / Enter on an ADC ladder on GPIO4) act only while a keyboard is
  connected. No USB MSC / Kermit. C61 specifics
  (`sdkconfig.defaults.esp32c61`,
  `sdkconfig.defaults.bluetooth.esp32c61`): BLE 5.0 features are off,
  because Bluedroid otherwise reconnects with LE Extended Create
  Connection after any BLE 5.0 event and the controller refuses it
  after legacy scanning (Cmd Disallowed, reconnect fails with reason
  0x100); internal RAM is the tightest of any target, so WiFi uses 8
  static TX buffers, allocations above 4 KB go to PSRAM and the SPI
  master ISR runs from flash (esp_wifi_init() ran out of memory with
  BLE up); the WiFi sleep code runs from flash and the static data of
  WiFi and LWIP is in PSRAM (31 KB; without that a Git sync with a
  keyboard connected had not even 512 bytes left to read the SD card). *Requires ESP32-C61.*
- **DRAFTLING_MODEL_WKS_S31_CB** -- WKS ESP32-S31 CB V1.1
  (`main/boards/wks_s31_cb.h`; github.com/zhing2006/esp-gbx
  `docs/boards/wks_s31_cb.md`): ESP32-S31-WROOM-3-N16R16V (16 MB flash,
  16 MB octal PSRAM; the ESP32-S31 is a preview target in ESP-IDF 6.1,
  so `idf.py --preview --preset wks_s31_cb build`). A 40-pin RGB
  connector (`display_rgb.cpp` with `DRAFTLING_RGB_BOARD_CONFIGURED`:
  data B3-B7 = 8-12, G2-G7 = 13-18, R3-R7 = 19, 33, 34, 36, 35; PCLK=40,
  DE=43, HSYNC=44, VSYNC=45; MP3302 backlight EN on GPIO38 at 20 kHz)
  for one of four displays the firmware cannot tell apart, so
  `DRAFTLING_DISPLAY_SWITCHABLE` (4 types, first boot type 1, the
  smallest, so the keyboard prompt is readable on all of them):
  `WKS_DISPLAYS[]` in the board header holds each type's size, RGB
  timings and touch controller, and its board file
  (`wks_s31_display_init()`) sets `display_panel_set_size()` and
  `display_rgb_config()` for `display_type_get()` before
  `display_init()`. Touch on I2C SDA=0 / SCL=1 (shared with the unused
  ES8389 codec and camera), INT=55, RST=39: GT1151 (GT911 registers) /
  GT911 at 0x14 on types 1-3 (the board file resets it the Goodix way: INT
  driven high across the RST rising edge, then low for 50 ms before it
  becomes an input; with INT only pulled up the 5" display's GT911
  answered on I2C but reported no touch, as on the reTerminal Sticky),
  FT5446 at 0x38 on type 4 -- both drivers compiled in,
  `touchscreen_config_t::controller` picks one. MicroSD on SDMMC slot 0
  (IOMUX CLK=24, CMD=25, D0=20; 1-bit). USB-A on the chip's USB OTG
  (`DRAFTLING_HAS_USB_HOST`, the host library installed by
  `usb_kbd_init()`; with a USB keyboard present at boot the BLE stack
  is not started, `ble_keyboard_init_idle()`). Console UART0 through a CH343P
  (`CONFIG_ESP_CONSOLE_SECONDARY_NONE`), no USB MSC / Kermit. KEY0
  (GPIO61) is polled for the 2 s forget-keyboards hold only. Standby
  is `DRAFTLING_STANDBY_DISPLAY_OFF` (see components/standby/): the S31
  wakes from deep sleep only on LP IOs (GPIO0-7, EXT1), which neither
  touch INT (GPIO55) nor a keyboard reaches, and deep sleep with every
  reachable chip asleep still drew 27 mA at the USB port (5" display
  and USB keyboard attached; about 18 mA the display, 5 mA the
  keyboard, 4 mA the rest), so the board is documented as not made
  for battery power. Display-off standby draws about 117 mA (0.6 W)
  at the USB port with the same attachments.
  Every rail is always on (3.3 V DC-DC, the codec's LDO, the panel's
  5 V, USB-A VBUS: no switch GPIO), so unused chips are only put to
  sleep: `wks_s31_quiet_peripherals()` at boot parks the outputs in
  `WKS_PARKED[]` (speaker amplifier enable GPIO7 LOW, camera PWDN
  GPIO42 HIGH and RESET GPIO60 LOW, the ES8389's I2S inputs GPIO2-5
  LOW; its output GPIO6 pulled down) and powers the ES8389 (0x10, on
  the touch I2C bus `s_wks_i2c_bus`, which it creates and hands
  to the touchscreen) down with esp_codec_dev's `es8389_suspend()`
  sequence on a task of its own (0.6 s of waits). WS2812 (GPIO37,
  XL-2121RGBC-2812B behind a non-inverting MOSFET level shifter) off:
  `ws2812_off()` (a > 280 us reset, three black frames, line held
  LOW) at boot. The pre-sleep hook is `pre_sleep_autosave()`.
  `display_deep_sleep_prepare()` of `DRAFTLING_RGB_BOARD_CONFIGURED`
  stops the panel and drives its RGB lines LOW and holds them
  (`rgb_park_line()`, released in `display_init()`), though nothing
  calls it with display-off standby. No battery. S31 specifics: `CONFIG_FREERTOS_IN_IRAM`
  (`sdkconfig.defaults.esp32s31`): with FreeRTOS in flash the v0.0 chip
  panicked with "Cache error" on core 1 at the first NVS read of every
  boot, depending only on the code layout (any small change could
  bring it on): core 1 spins in `spi_flash_op_block_func()` while the
  cache is off and its next call, `xTaskResumeAll()`, was in flash; no chip-wide deep-sleep pad hold
  (`SOC_GPIO_SUPPORT_HOLD_SINGLE_IO_IN_DSLP`, `gpio_hold_en()` alone),
  no ADC curve-fitting calibration, BLE 5.0 features off
  (`sdkconfig.defaults.bluetooth.esp32s31`), and its `esp_bt.h` needs
  `-Wno-missing-field-initializers` in `components/ble_keyboard`.
  *Requires ESP32-S31.*
- **DRAFTLING_MODEL_LINUX** -- the native Linux program built in
  `linux/` (see "Linux application"), not by idf.py. Color, HIDPI
  (Hack fonts only), touch = the window's mouse, battery from
  `/sys/class/power_supply`, no Bluetooth, no wake GPIO, and
  `DRAFTLING_DISPLAY_RESIZABLE`: the 1024x640 below is only the
  initial window size. *Requires IDF_TARGET_LINUX.*
- **DRAFTLING_MODEL_WEB** -- the browser application built in
  `web_client/` (see "Web client"), not by idf.py. Color, HIDPI,
  touch = the canvas's mouse / pen / finger, no battery, no
  Bluetooth, no wake GPIO, the host's network
  (`DRAFTLING_NETWORK_HOST_MANAGED`) and `DRAFTLING_DISPLAY_RESIZABLE`:
  the 1024x640 below is only the initial size. *Requires
  IDF_TARGET_WEB.*

The hardware-model selection drives two non-prompted `int` symbols
consumed in `main/app_config.h` as `DISPLAY_WIDTH` / `DISPLAY_HEIGHT`:

- **DRAFTLING_DISPLAY_WIDTH** -- 400 (RLCD, MicroJournal Rev.8, ZECTRIX NOTE4), 960 (PaperS3, LilyGO T5 4.7"), 320
  (FNK0104A/B, FNK0104N, Waveshare LCD-3.16, MicroJournal Rev 5 / Rev.6, NiceMCU C5 2.8IPS), 480 (FNK0104S), 800 (Xteink X4 Pro / X4 Classic,
  Waveshare ePaper-3.97, Seeed reTerminal Sticky, M5Stack PaperMono,
  Elecrow CrowPanel 5.0", VIEWE UEDX80480043E-WB), 792 (Elecrow CrowPanel 5.79"),
  480 (Guition JC4827W543C, WKS ESP32-S31 CB display type 1), 648
  (Draftek experiment #002), 384 (Draftek experiment #003), 400 (Draftek experiment #004, one display), 920 (Draftek experiment #005), 640 (Draftek experiment #006, 640x480 resolution), 1024
  (Waveshare Touch-LCD-7B; Linux and web, initial window). On boards with display modules of
  different sizes the board file replaces it at boot with
  `display_panel_set_size()` (`display_panel.h`), which
  `app_config.h`'s `DISPLAY_WIDTH` / `DISPLAY_HEIGHT` read.
- **DRAFTLING_DISPLAY_HEIGHT** -- 300 (RLCD, MicroJournal Rev.8, ZECTRIX NOTE4), 540 (PaperS3, LilyGO T5 4.7"), 820
  (Waveshare LCD-3.16, FNK0104N), 240
  (FNK0104A/B, MicroJournal Rev 5 / Rev.6, NiceMCU C5 2.8IPS), 320 (FNK0104S), 480 (Xteink X4 Pro / X4 Classic,
  Waveshare ePaper-3.97, Seeed reTerminal Sticky, M5Stack PaperMono,
  Elecrow CrowPanel 5.0", VIEWE UEDX80480043E-WB), 272 (Elecrow CrowPanel 5.79",
  Guition JC4827W543C, WKS ESP32-S31 CB display type 1), 600 (Waveshare
  Touch-LCD-7B), 480 (Draftek experiment #002), 160 (Draftek experiment #003), 300 (Draftek experiment #004, one display), 680 (Draftek experiment #005), 480 (Draftek experiment #006), 640 (Linux and web,
  initial window).

### Screen margins (user-adjustable, not a Kconfig setting)

Pixels of physical panel hidden under an opaque bezel/enclosure cover
on each edge -- e.g. a recessed cutout whose cover overlaps the
glass -- are a **runtime, NVS-persisted** setting, not a per-board
Kconfig default: `components/display/include/display_margins.h` /
`display_margins.cpp` expose `display_margin_left/right/top/bottom()`
(a frozen, session-lifetime value loaded by `display_margins_init()`,
which `main.cpp` calls immediately after `nvs_flash_init()` -- before
`display_init()` / `draftling_lvgl_port_init()` -- so every consumer
sees it from the first frame) and `display_margins_set()` /
`display_margins_get_pending()` (write/read the raw NVS value for the
*next* boot; the editor's F1 -> Settings -> Display -> Screen margins
menu uses these to let the
user cycle each margin 0-40 px in 2 px steps). Zero on every board on
a fresh install.

`main/app_config.h` subtracts the frozen margins from
`DISPLAY_WIDTH/HEIGHT` to get `DISPLAY_LOGICAL_WIDTH/HEIGHT` -- the
area LVGL and the editor (`SCR_W`/`SCR_H` in `editor_ui.cpp`) actually
render into -- and a display backend that needs to compensate (only
`display_xteink_epd.cpp` does today) offsets every write into its
physical framebuffer by the left/top margin so on-screen content
never lands under the cover.

Changing a margin only takes effect after a restart: `display_margin_
*()`'s frozen value (not whatever was most recently saved) is what
every consumer reads for the life of the session, because the LVGL
display resolution is fixed once `draftling_lvgl_port_init()` runs --
re-deriving it live would mean tearing down and rebuilding the entire
LVGL display and widget tree. If `display_margin_*()` returned the
live NVS value instead, `SCR_W`/`SCR_H` would start disagreeing with
LVGL's actual (unchanged) canvas size the moment a setting was saved,
well before the restart meant to apply it -- this is why
`display_margins_set()` deliberately does not touch the in-memory
values `display_margin_*()` return.

Both symbols are non-prompted (no menuconfig entry); to support a
new board with a different resolution, add a model `config` block
inside the `DRAFTLING_HARDWARE_MODEL` choice and extend the
per-model `default` lines on these symbols.

### Display orientation (user-adjustable, not a Kconfig setting)

Landscape (default) or portrait, a **runtime, NVS-persisted** setting
modelled exactly on the screen margins above:
`components/display/display_orientation.{h,cpp}` expose
`display_orientation_is_portrait()` (frozen, session-lifetime, loaded
by `display_orientation_init()` which `main.cpp` calls right after
`display_margins_init()`), plus `display_orientation_set_portrait()` /
`display_orientation_get_pending_portrait()` for the F1 -> Settings ->
Display "Orientation" row. NVS namespace `disporient`, key `portrait`
(u8). Landscape on a fresh install.

Portrait adds a quarter turn to the board's build-time base rotation:
`app_config.h`'s `DISPLAY_ROTATE_EFFECTIVE` is `DISPLAY_ROTATE +
CONFIG_DRAFTLING_DISPLAY_PORTRAIT_EXTRA_ROTATE` (mod 360) in portrait,
and that is what `main.cpp` passes to `draftling_lvgl_port_init()`.
`DRAFTLING_DISPLAY_PORTRAIT_EXTRA_ROTATE` is a non-prompted derived
`int` (Kconfig.projbuild) defaulting to **90**; the **Xteink X4 Pro**
and **X4 Classic** set it to **270** because that board family's
enclosure reads better with portrait turned the opposite way. LVGL
then swaps its own reported
resolution, and `flush_cb` software-rotates each tile back to physical
panel coordinates -- the display backends stay rotation-agnostic.
`DISPLAY_LOGICAL_WIDTH/HEIGHT` and the touchscreen `logical_width/height`
stay in the pre-rotation (panel-native) frame; the touchscreen
component's `user_rotate_deg` stays 0 and LVGL rotates each incoming
indev point itself (`lv_display_rotate_point()` in
`indev_pointer_proc()`).

The subtlety: `flush_cb` in `lvgl_port.cpp` software-rotates pixels
with a rotation sense OPPOSITE to LVGL's own
`lv_display_rotate_area()` / `lv_display_rotate_point()`. So
`lv_display_set_rotation()` is fed the **mirrored** quarter turn --
`lvgl_rotation_for_port_deg()` maps 90<->270 (0 and 180 unchanged).
That keeps the reported-resolution swap the same (90 and 270 both swap)
while making `lv_display_rotate_point()`'s physical->logical map the
exact inverse of `flush_cb`'s logical->physical pixel map, so a tap
lands under the finger in every orientation. (Before this, a 90/270
base-rotation or portrait mode put touch input a quarter turn off.)

In `editor_ui.cpp`, `scr_axes_swapped()` folds the build base and the
portrait flag into one XOR that decides whether `SCR_W`/`SCR_H` use the
panel width or height. `recalc_pane_geometry()` / `layout_panes()`
split top/bottom instead of left/right when portrait (the split always
follows the display's long axis). Frozen for the session for the same
reason as the margins -- the LVGL canvas and widget tree are built once
at boot -- so a change only applies after a restart, offered by
`settings_go_back()` when the user leaves Settings -> Display (shared
with the margin-change prompt via `s_restart_needed` / the "Restart now
to apply changes" list).

### Display upside down (user-adjustable, not a Kconfig setting)

Off (default) or on, a second **runtime, NVS-persisted** setting,
modelled exactly on the "Display orientation" setting above:
`components/display/display_flip.{h,cpp}` expose
`display_flip_is_upside_down()` (frozen, session-lifetime, loaded by
`display_flip_init()`, which `main.cpp` calls right after
`display_orientation_init()`), plus `display_flip_set_upside_down()` /
`display_flip_get_pending_upside_down()` for the F1 -> Settings ->
Display "Rotate 180" row (labelled like the live toggle below, with a
"restart to apply" suffix). NVS namespace `dispflip`, key `updown`
(u8). Off on a fresh install.

When on, it adds a further 180 degrees on top of whatever
`DISPLAY_ROTATE` and the portrait extra-rotate already produce:
`app_config.h`'s `DISPLAY_ROTATE_EFFECTIVE` folds in
`display_flip_is_upside_down() ? 180 : 0` after the portrait
conditional, mod 360. A plain 180 turn never swaps width and height,
so it composes with the portrait quarter turn in either order and does
not affect `scr_axes_swapped()`; it reuses the exact same
`DISPLAY_ROTATE_EFFECTIVE` -> `draftling_lvgl_port_init()` pipeline as
the base rotation and portrait extra-rotate, so the software tile
rotation (`flush_cb` in `lvgl_port.cpp`) and touch-point rotation stay
correct for free. Frozen for the session for the same reason as the
margins and orientation -- the LVGL rotation angle is fixed at
`draftling_lvgl_port_init()` time -- so a change only applies after a
restart, offered by `settings_go_back()` alongside the margin
and orientation prompts.

This setting is replaced in F1 -> Settings -> Display on boards where
`CONFIG_DRAFTLING_DISPLAY_CAN_ROTATE` is set (currently the
parallel-RGB boards -- see "Display Rotation" below): those boards
already expose a "Rotate 180" toggle that does the same 180-degree
turn, applied immediately via `draftling_lvgl_port_set_flip180()`
with no restart needed (a 180 flip never changes the reported
resolution, so the LVGL widget tree does not need rebuilding).
Offering both at once on the same board would be two redundant
controls for the same turn; `editor_ui.cpp` adds `SET_ITEM_ROTATE`
instead of `SET_ITEM_UPSIDE_DOWN` (whose Enter/arrow handling is
compiled out) whenever `CONFIG_DRAFTLING_DISPLAY_CAN_ROTATE` is
defined.

### Two displays (DRAFTLING_DISPLAY_DUAL)

A derived flag for boards with two displays of the same type and size
that share the SPI bus and are told apart by their CS lines. Not with
e-paper, touch or a resizable screen (`#error` in `editor_ui.cpp`).

- Detection, optional: `display_set_te_pins()` before `display_init()`; after the
  init sequences `detect_panels()` (`display_rlcd.cpp`) counts TE
  pulses on both lines (about 18 Hz, two needed, at most 300 ms). A
  panel pulses only once it got its commands, so this covers supply,
  bus and CS. One silent panel: the other becomes display 0 and
  `display_count()` is 1 -- one LVGL display, and `two_displays()` in
  `editor_ui.cpp` is false, so the editor works as on a single-display
  board (never test `CONFIG_DRAFTLING_DISPLAY_DUAL` there for
  behaviour). Both silent: both are used. `display_present()` is what
  the Hardware information page shows. Panels without a feedback line:
  leave the TE pins unset (or a backend without the check: the weak
  `display_count()` / `display_present()` in `lvgl_port.cpp`), and both
  are taken to be there, "cannot be checked" on that page.
- Backend: `display_set_second_cs()` before `display_init()`,
  `display_select(0 / 1)` picks the panel the push / set-pixel calls
  draw into; clear, flush, invert and deep sleep act on both.
  Implemented by `display_rlcd.cpp` (`rlcd_panel_t s_panels[]`,
  `FOR_EACH_PANEL()`); a backend of another type has to add both calls.
- LVGL port: one `lv_display_t` per panel with its own draw buffers;
  the first is LVGL's default display, the second comes from
  `draftling_lvgl_port_second_display()`. Rotation, 2x scale and
  margins apply to each.
- Editor: `s_ed[EDITOR_SCREENS]` (`editor_screen_t`) holds the editor
  screen, title and status bar of each display; pane p lives on
  `pane_screen(p)`. With `two_displays()`: `s_pane_count` is always 2,
  `editor_ui_apply_split_mode()` forces `SPLIT_HALF`, nothing is saved
  to NVS, and `split_layout_key()` swallows Ctrl+1 / 2 / 3. Every other
  screen (menu, help, settings, the BLE prompt) is the first display's,
  so `lv_scr_act()` means that one; the second always shows its pane.
  Dialogs go on `dialog_screen()` (the focused pane's display while the
  editor shows), never `lv_scr_act()`; the in-pane selector is the only
  file browser. Messages go to the focused display's status bar, the
  other one says "Ctrl+Tab: edit here" (`other_display_status()`).
  Whatever takes the card away calls `panes_for_handoff()`, which
  closes the documents and keeps both panes (elsewhere it collapses the
  split).

### 2x scale (user-adjustable, not a Kconfig setting)

Off (default) or on, a third **runtime, NVS-persisted** setting
modelled on "Display upside down":
`components/display/display_scale.{h,cpp}` expose
`display_scale_factor()` (1 or 2, frozen for the session, loaded by
`display_scale_init()`, which `main.cpp` calls right after
`display_flip_init()`), plus `display_scale_set_2x()` /
`display_scale_get_pending_2x()` for the F1 -> Settings -> Display
"2x scale (large view)" row (`SET_ITEM_SCALE2X`, restart to apply via
`s_restart_needed`). NVS namespace `dispscale`, key `x2` (u8).

`app_config.h`'s `DISPLAY_SCALE` is passed as the fourth argument of
`draftling_lvgl_port_init()`, which keeps `s_phys_w/h` at the
(margin-shrunk) panel size but creates the LVGL display at
`width / scale` x `height / scale`. `flush_cb` rotates a tile in that
scaled frame (`map_area_to_physical()` with the halved panel size),
then `upscale_tile_rgb565()` expands each pixel into a 2x2 block in
`s_scale_buf` and the coordinates are doubled; the per-pixel
`display_set_pixel()` fallback walks the final physical buffer. The
display backends never see the scale.
`draftling_lvgl_port_map_to_physical()` applies the same doubling (the
e-paper typing clip). The touchscreen's `logical_width/height` and the
editor's `SCR_W`/`SCR_H` are divided by the scale as well.

#### E-paper full-refresh interval (DRAFTLING_EPD_FULL_REFRESH_INTERVAL)

`int` used by e-paper backends only (gated on
`DRAFTLING_DISPLAY_EPD`). Number of partial refreshes between
full refreshes; default 30. The Seeed reTerminal Sticky backend
ignores it (fast refreshes only, see `display_reterminal_sticky.cpp`).

#### Derived feature flags (no menuconfig prompt)

The hardware-model choice also drives a set of hidden `bool` /
`int` symbols that carry the user's board pick to every component
without anyone needing to test individual `DRAFTLING_MODEL_*` ids
in C / C++ code:

| Symbol | Purpose | Set by |
|--------|---------|--------|
| DRAFTLING_DISPLAY_RLCD            | Selects `display_rlcd.cpp`        | RLCD-4.2, MicroJournal Rev.8, Draftek experiment #004 |
| DRAFTLING_DISPLAY_DUAL            | Two displays of the same type and size on one SPI bus with a CS line each: a permanent split, one pane per display (see "Two displays"). `DRAFTLING_DISPLAY_WIDTH` / `_HEIGHT` are one display's | Draftek experiment #004 |
| DRAFTLING_RLCD_PANEL_YDP420       | `display_rlcd.cpp` uses the Osptek YDP420H001-V3 init sequence instead of the Waveshare panel's | MicroJournal Rev.8, Draftek experiment #004 |
| DRAFTLING_RLCD_REV8_TYPE1         | Compiles the Rev.8 "type 1" module (own init sequence and RAM layout) into `display_rlcd.cpp`, next to the YDP420; display type 1 | MicroJournal Rev.8, Draftek experiment #004 |
| DRAFTLING_RLCD_T1_OSPTEK_DRIVE    | The "type 1" module gets the gate / source voltages and EQ timing of Osptek's ST7306 demo, at 17 Hz, instead of Micro Journal's, with which it flickered (more so at 52 Hz) | Draftek experiment #004 |
| DRAFTLING_DISPLAY_SWITCHABLE      | Several display modules in one image, chosen by the NVS-persisted display type (`display_type.cpp`); Ctrl+Alt+D stores the next type and restarts. `DRAFTLING_DISPLAY_TYPES` (count) and `DRAFTLING_DISPLAY_TYPE_DEFAULT` (first boot's type) go with it | MicroJournal Rev.8 (2 types, default 2), Draftek experiment #004 (2 types, default 1), WKS ESP32-S31 CB (4 types, default 1), Draftek experiment #006 (2 resolutions, default 1) |
| DRAFTLING_MODEL_XTEINK_X4         | Common to the Xteink X4 Pro and X4 Classic (shared `display_xteink_epd.cpp` backend, CW2017 gauge, SDMMC slot, OTA partition table, GPIO1 peripheral-rail latch, GPIO3 Power/wake) | Xteink X4 Pro, Xteink X4 Classic |
| DRAFTLING_DISPLAY_EPD             | Gates EPD-only options (BLACK_BACKGROUND, full-refresh interval) and the editor's no-blink cursor / 120 ms flush debounce | PaperS3, LilyGO T5 E-Paper S3 Pro / Pro Lite, LilyGO T5 4.7" S3, Xteink X4 Pro / X4 Classic, Elecrow CrowPanel 5.79", Waveshare ESP32-S3-ePaper-3.97, Seeed reTerminal E1001, Seeed TRMNL 7.5" (OG) DIY Kit, Draftek experiments #001 / #002 / #005, Seeed reTerminal Sticky, M5Stack PaperMono, ZECTRIX NOTE4 |
| DRAFTLING_DISPLAY_EPDIY           | Selects `display_epdiy.cpp` (with `epd_board_v7` for LilyGO T5 or the in-tree `epd_board_papers3` for PaperS3) and pulls in the `vroland/epdiy` managed component | PaperS3, LilyGO T5 E-Paper S3 Pro / Pro Lite |
| DRAFTLING_DISPLAY_T5_47_EPD       | Compiles `display_h752.cpp` (FastEPD shift-register backend, shared with the original H752) for FastEPD panel `BB_PANEL_LILYGO_T5_47_S3`, without the H752's front-light (GPIO40 is STH here) | LilyGO T5 4.7" S3 |
| DRAFTLING_EPDIY_BOARD_PAPERS3     | Switches `display_epdiy.cpp` to the PaperS3 board definition (no VCOM, no shared I2C) | PaperS3 |
| DRAFTLING_DISPLAY_XTEINK_EPD      | Selects `display_xteink_epd.cpp` (plain SPI, auto-detects SSD1677/UC8179/UC8279 at boot) | Xteink X4 Pro, Xteink X4 Classic |
| DRAFTLING_DISPLAY_SSD1683         | Selects `display_ssd1683.cpp` (dual-controller plain-SPI e-paper backend) | Elecrow CrowPanel 5.79" |
| DRAFTLING_DISPLAY_WS_EPD397       | Selects `display_ws_epd397.cpp` (plain SPI, single SSD1677-family controller, no boot-time detection) | Waveshare ESP32-S3-ePaper-3.97 |
| DRAFTLING_DISPLAY_SSD2683         | Selects `display_ssd2683.cpp` (3-wire SPI, pulse refresh or OTP partial) | ZECTRIX NOTE4 |
| DRAFTLING_DISPLAY_SSD2677         | Selects `display_ssd2677.cpp` (3-wire SPI, pulse refresh or OTP partial) | Draftek experiment #005 |
| DRAFTLING_DISPLAY_RETERMINAL_STICKY | Selects `display_reterminal_sticky.cpp` (plain SPI, SSD1677 or SSD2677 auto-detected by BUSY polarity, MISO wired since the MicroSD card shares this panel's bus) | Seeed reTerminal Sticky |
| DRAFTLING_EPD_SSD1683_PULSE       | Compiles the fast method into `display_ssd1683.cpp`: SolarOS's pulse mode with the Fastwave SSD1683 waveform, on a task of its own | Elecrow CrowPanel 5.79" |
| DRAFTLING_DISPLAY_FAST_REFRESH_OPTION | The e-paper backend has a second, fast refresh method: F1 -> Settings -> Display -> "Refresh: standard / fast" (restart to apply; `display_refresh_mode.{h,cpp}`, NVS namespace `epdrefresh`, key `fast`, read by `display_refresh_mode_init()` before `display_init()`; without a saved choice fast where `DRAFTLING_EPD_FAST_REFRESH_DEFAULT` is set, the `DRAFTLING_EPD_SSD1677_QUICK`, `_SSD1677_PULSE`, `_UC8179_QUICK`, `_SSD1683_PULSE`, `_STICKY_PULSE` and `_T5_47_PULSE` boards, the SSD2683 and the SSD2677, else standard); the backend implements `display_fast_refresh_supported()`, and Ctrl+R calls `display_full_refresh()` in fast mode. Not in the online demo | every DRAFTLING_EPD_SSD1677_QUICK, DRAFTLING_EPD_SSD1677_PULSE, DRAFTLING_EPD_UC8179_QUICK, DRAFTLING_EPD_SSD1683_PULSE, DRAFTLING_EPD_STICKY_PULSE or DRAFTLING_EPD_T5_47_PULSE board (Xteink: SSD1677 and UC8179 units), ZECTRIX NOTE4, Draftek experiment #005 |
| DRAFTLING_EPD_UC8179_QUICK        | Compiles `epd_uc8179_quick.cpp`, XType's UC8179 quick refresh, as the fast method of a UC8179 backend; `DRAFTLING_EPD_UC8179_QUICK_FRAMES` (12) is the typing waveform's length (frames of about 5 ms) | Xteink X4 Pro / X4 Classic (UC8179 units), Seeed reTerminal E1001, Seeed TRMNL 7.5" (OG) DIY Kit, Draftek experiments #001 / #002 |
| DRAFTLING_EPD_SSD1677_QUICK       | Compiles `epd_ssd1677_quick.cpp`, XType's quick refresh, as the fast method of the board's SSD1677 backend; `DRAFTLING_EPD_QUICK_FRAMES` is the typing waveform's length (frames of 20 ms) | OnePage Reader (4), M5Stack PaperMono (8) |
| DRAFTLING_EPD_STICKY_PULSE        | Compiles the fast method of `display_reterminal_sticky.cpp`: SolarOS's pulse mode on the SSD1677 (`DRAFTLING_EPD_SSD1677_PULSE`) and the SSD2677 | Seeed reTerminal Sticky |
| DRAFTLING_EPD_SSD1677_PULSE       | Compiles `epd_ssd1677_pulse.cpp`, SolarOS's SSD1677 pulse mode, as the fast method of the board's SSD1677 backend; `DRAFTLING_EPD_SSD1677_PULSE_DRIVES` is the number of drives a changed pixel gets | Seeed reTerminal Sticky (5), Waveshare ESP32-S3-ePaper-3.97 (5), Xteink X4 Pro / X4 Classic (SSD1677 units, 3) |
| DRAFTLING_EPD_T5_47_PULSE         | Compiles the fast method into `display_h752.cpp`: the pulse engine on a panel the chip scans itself; `DRAFTLING_EPD_T5_47_PULSE_DRIVES` (12) drives of `DRAFTLING_EPD_T5_47_PULSE_US` (16000) microseconds per changed pixel | LilyGO T5 4.7" S3 / MicroJournal Rev.7 |
| DRAFTLING_EPD_PULSE               | Compiles `epd_pulse.cpp`, the pulse engine shared by the three flags above, `DRAFTLING_DISPLAY_SSD2683` and `DRAFTLING_DISPLAY_SSD2677` | LilyGO T5 4.7" S3, Seeed reTerminal Sticky, Waveshare ESP32-S3-ePaper-3.97, Xteink X4 Pro / X4 Classic, ZECTRIX NOTE4, Draftek experiment #005 |
| DRAFTLING_DISPLAY_M5_PAPERMONO    | Selects `display_m5_papermono.cpp` (plain SPI, single SSD1677 controller; panel supply/reset on the M5IOE1, front-light on the M5PM1) | M5Stack PaperMono |
| DRAFTLING_DISPLAY_AXS15231B       | Selects `display_axs15231b.cpp`   | Touch-LCD-3.49, JC3248W535 |
| DRAFTLING_DISPLAY_ILI9341         | Selects `display_ili9341.cpp` (shared ILI9341/ST7796 SPI backend) with the ILI9341 init sequence | Freenove FNK0104A / FNK0104B, MicroJournal Rev 5 / Rev.6 |
| DRAFTLING_ILI9341_INVERSION_OFF   | Ends the ILI9341 init sequence with INVOFF instead of INVON (the Freenove panels need INVON; the MicroJournal Rev 5.0 panel shows inverted colors with it) | MicroJournal Rev 5 / Rev.6 |
| DRAFTLING_DISPLAY_ST7796          | Selects `display_ili9341.cpp` with the ST7796 init sequence | Freenove FNK0104S |
| DRAFTLING_DISPLAY_ST77922         | Selects `display_st77922.cpp` (ST77922 QSPI panel, native portrait, LVGL port rotates) | Freenove FNK0104N |
| DRAFTLING_DISPLAY_NV3041A         | Selects `display_nv3041a.cpp` (NV3041A QSPI panel, native landscape; pins from the board header via `display_nv3041a_config()`) | Guition JC4827W543C |
| DRAFTLING_DISPLAY_ST7586          | Selects `display_st7586.cpp` (ST7586S grey LCD over SPI; pins, voltages and backlight from the board header via `display_st7586_config()`) | Draftek experiment #003 |
| DRAFTLING_DISPLAY_SPI2HDMI        | Selects `display_spi2hdmi.cpp` (Sipeed SPI2HDMI module over QSPI; pins from the board header via `display_spi2hdmi_config()`) | Draftek experiment #006 |
| DRAFTLING_DISPLAY_RESOLUTIONS     | The display types are resolutions of one display: F1 -> Settings -> Display -> "Resolution"; the backend implements `display_resolution_name()`. Needs SWITCHABLE | Draftek experiment #006 |
| DRAFTLING_DISPLAY_GRAY            | An LCD without colour that shows grey levels: PARTIAL render mode, no color themes and no anti-aliased text | Draftek experiment #003 |
| DRAFTLING_DISPLAY_ST7365          | Selects `display_ili9341.cpp` with Viewe's ST7365 init table (pins, incl. RST and the IM0/IM1 interface-mode straps, come from the board header) | Viewe UEDX24320028E-WB-A + UEED035HV |
| DRAFTLING_DISPLAY_ST7789          | Selects `display_ili9341.cpp` with an ST7789 init sequence: Adafruit_ST7789's with RGB-order landscape MADCTL 0xA0 by default | NiceMCU-C5E-DEV_2.8IPS, MicroJournal Rev 5 / Rev.6 |
| DRAFTLING_ST7789_INIT_TFT_ESPI    | Switches the ST7789 to TFT_eSPI's init table (inversion off, landscape MADCTL 0x68 = MX \| MV \| BGR), as in the upstream Micro Journal `rev_5_st7789` build | MicroJournal Rev 5 / Rev.6 |
| DRAFTLING_DISPLAY_SPI_TFT_AUTODETECT | Compiles both the ILI9341 and the ST7789 init sequences into `display_ili9341.cpp` and picks one at boot from a bit-banged controller-ID read (needs the panel's SDO on MISO, or a bidirectional SDA); ILI9341 if nothing answers | MicroJournal Rev 5 / Rev.6 |
| DRAFTLING_LCD_BUS_PARLIO          | `display_ili9341.cpp` sends its SPI traffic through PARLIO TX in 1-bit mode (`esp_lcd_new_panel_io_parl()`) instead of a GP-SPI host, leaving the C5's only GP-SPI controller to the SD card | NiceMCU-C5E-DEV_2.8IPS |
| DRAFTLING_DISPLAY_MIPI_DSI        | Selects `display_mipi_dsi.cpp` (delegates to `espressif/m5stack_tab5` BSP) | M5Stack Tab5 |
| DRAFTLING_DISPLAY_RGB             | Selects `display_rgb.cpp` (parallel RGB565 via `esp_lcd_new_rgb_panel`) | Sunton 8048S070 / 8048S043, Elecrow CrowPanel 5.0", VIEWE UEDX80480043E-WB, Waveshare Touch-LCD-7, Waveshare LCD-3.16, WKS ESP32-S31 CB, Waveshare Touch-LCD-7B |
| DRAFTLING_RGB_PANEL_ST7701        | Switches `display_rgb.cpp` to the ST7701 branch: own pins / timings, direct-GPIO reset, active-low PWM backlight, and the vendor init sequence over a bit-banged 3-wire SPI bus (CS=0/BOOT, SCK=2, SDA=1) that is released afterwards for the BOOT button and the SDMMC slot | Waveshare LCD-3.16 |
| DRAFTLING_HAS_CH422G              | Enables the `io_expander` component (CH422G I2C IO-expander) and switches `display_rgb.cpp` to the CH422G-based backlight / LCD-reset path instead of a direct GPIO | Waveshare Touch-LCD-7 |
| DRAFTLING_RGB_BOARD_CROWPANEL_50  | Switches `display_rgb.cpp` to the CrowPanel 5.0" pin map / timings (PCLK on GPIO0) and stops the panel and latches the backlight off before deep sleep | Elecrow CrowPanel 5.0" |
| DRAFTLING_RGB_BOARD_UEDX80480043 | Switches `display_rgb.cpp` to the VIEWE UEDX80480043E-WB timings (Sunton 8048S043C pin map, 16 MHz) and stops the panel and latches the backlight off before deep sleep | VIEWE UEDX80480043E-WB |
| DRAFTLING_RGB_BOARD_CONFIGURED    | `display_rgb.cpp` takes pins, timings and the controller name from a `display_rgb_config_t` that main.cpp passes to `display_rgb_config()` before `display_init()` (per display type), instead of a build-time pin block; stops the panel and latches the backlight off for deep sleep | WKS ESP32-S31 CB, Waveshare Touch-LCD-7B |
| DRAFTLING_HAS_PCA9557             | Compiles in the PCA9557 IO-expander driver in the `io_expander` component (stubs otherwise); main.cpp resets the GT911 through it | Elecrow CrowPanel 5.0" |
| DRAFTLING_HAS_M5IOE1              | Compiles in the M5IOE1 IO-expander driver in the `io_expander` component (stubs otherwise) | M5Stack PaperMono |
| DRAFTLING_HAS_WS_IOEXT            | Compiles in the Waveshare IO EXTENSION expander driver in the `io_expander` component (stubs otherwise): touch / LCD reset, backlight enable and dimming, SD CS / D3, USB / CAN select, battery ADC | Waveshare Touch-LCD-7B |
| DRAFTLING_DISPLAY_COLOR           | Enables the color-theme picker; PARTIAL render mode in `lvgl_port.cpp` | AXS15231B boards, Tab5, RGB boards (incl. Elecrow CrowPanel 5.0"), Freenove FNK0104 family, MicroJournal Rev 5 / Rev.6, NiceMCU-C5E-DEV_2.8IPS, Guition JC4827W543C, Linux, web client, WKS ESP32-S31 CB, Waveshare Touch-LCD-7B, Draftek experiment #006 |
| DRAFTLING_DISPLAY_RESIZABLE       | The screen is a window that can change size: `editor_ui.cpp` reads `SCR_W` / `SCR_H` from the LVGL display, splits panes along the long axis, hides the orientation / rotate-180 / margin settings and offers `editor_ui_can_relayout()` / `editor_ui_relayout()` (needs COLOR) | Linux, web client |
| DRAFTLING_HAS_QUIT                | Adds F1 -> "Quit Draftling", which calls `standby_quit()` (after the unsaved-changes prompt); the web client saves and the page closes its window (`Module.webQuit`, `window.close()`, else a "Draftling has quit" message) | Linux, web client |
| DRAFTLING_LINUX_FLATPAK           | Prompted (Linux only, set by `linux/sdkconfig.defaults.flatpak`): the Flatpak build; turns off HAS_BACKLIGHT and HAS_BATTERY, sets NETWORK_HOST_MANAGED, Wayland app id `art.draftling.Draftling` | Linux Flatpak |
| DRAFTLING_NETWORK_HOST_MANAGED    | The host owns the network: no WiFi menu / Ctrl+W / Format-SD WiFi step, `wifi_manager_network_up()` always true (`linux/src/wifi_host.c`) | Linux Flatpak, web client |
| DRAFTLING_DISPLAY_ROUND_CORNERS   | Settings -> Display -> "Rounded screen corners" (radius 0 / 4..64, NVS `corners`): `corners_compute()` grows `HEADER_H` / `STATUS_H` over the rounded corners (text area rows lose at most `CORNER_SLACK` px) and insets the bar text (`HDR_IN_*` / `STA_IN_*`); hidden bars leave the bands (`TOP_CLEAR` / `BOT_CLEAR`). All four corners, radius in panel pixels (divided by the 2x scale), unless HOST_CORNERS. Color builds apply a change at once (`corners_apply()` -> `rebuild_screens_for_theme()`, after `editor_ui_can_relayout()` when RESIZABLE); the others save `s_corner_pending` and offer the restart (`s_restart_needed`) | every build |
| DRAFTLING_DISPLAY_HOST_CORNERS    | The host reports which canvas corners are rounded and the canvas pixels per unit of the setting (`editor_ui_set_screen_corners()`; the web client: only in full screen, CSS pixels). Needs RESIZABLE | web client |
| DRAFTLING_DISPLAY_HOST_ROTATE     | Settings -> Display -> "Orientation" (as the screen / landscape / portrait, NVS `horient`) and "Rotate 180" (`hrot180`), applied at once: `editor_host_rotation_changed()` (weak) tells the host, which turns the screen and reports the new size. Needs RESIZABLE | web client |
| DRAFTLING_WEB_PAGE                | The editor runs in a web page: the help page (F10) gets a "Web browser" section listing the page's own keys (F9 Files panel, F11 full screen), the system clipboard, Command as Ctrl and the shortcuts the browser keeps | web client |
| DRAFTLING_DISPLAY_TRANSFLECTIVE   | Selects the separate transflective-panel copy of `COLOR_THEMES` in `editor_ui.cpp` (these panels render colors differently) | Viewe UEDX24320028E-WB-A + UEED035HV |
| DRAFTLING_DISPLAY_HAS_BACKLIGHT   | Adds the "Backlight: NN%" entry to F1 -> Settings -> Display, enables the Ctrl+B cycle shortcut, and calls `display_set_backlight()` at boot from NVS (with no saved level: `display_get_backlight()` if it reports one, else `DRAFTLING_BACKLIGHT_DEFAULT_PCT`, 50 / Linux and web 100) -- unless DRAFTLING_DISPLAY_BACKLIGHT_BINARY is also set (see below). The web client calls it "Brightness" (`BACKLIGHT_LABEL`) | AXS15231B boards, Tab5, LilyGO T5 E-Paper S3 Pro / Pro Lite, RGB boards, Freenove FNK0104 family, Xteink X4 Pro, M5Stack PaperMono, NiceMCU-C5E-DEV_2.8IPS, Guition JC4827W543C, Linux, web client, WKS ESP32-S31 CB, Waveshare Touch-LCD-7B, Draftek experiment #003 |
| DRAFTLING_DISPLAY_BACKLIGHT_BINARY | Suppresses the entire backlight Settings entry / Ctrl+B feature (no PWM dimming is physically possible, so a brightness control would be misleading); the backlight is left at the display backend's own default (on) | Waveshare Touch-LCD-7 (any CH422G board) |
| DRAFTLING_DISPLAY_HIDPI           | Renders the UI 1:1 with the larger Hack font (instead of upscaling the framebuffer); compiles the `hires_*` font sources and selects the Hack family in `editor_ui.cpp` | PaperS3, LilyGO T5 E-Paper S3 Pro / Pro Lite, LilyGO T5 4.7" S3, Tab5, Sunton 8048S070 / 8048S043, Elecrow CrowPanel 5.0", VIEWE UEDX80480043E-WB, Waveshare Touch-LCD-7, Waveshare LCD-3.16, Xteink X4 Pro / X4 Classic, Waveshare ESP32-S3-ePaper-3.97, Seeed reTerminal E1001, Seeed TRMNL 7.5" (OG) DIY Kit, Draftek experiments #001 / #002 / #005, Seeed reTerminal Sticky, M5Stack PaperMono, Linux, web client, WKS ESP32-S31 CB, Waveshare Touch-LCD-7B |
| DRAFTLING_HAS_BATTERY             | Creates the battery-percentage status-bar label and its poll timer | RLCD-4.2, PaperS3, Touch-LCD-3.49, T5 E-Paper S3 Pro / Pro Lite, Freenove FNK0104 family, Waveshare LCD-3.16, Xteink X4 Pro / X4 Classic, Waveshare ESP32-S3-ePaper-3.97, Seeed reTerminal E1001, Seeed TRMNL 7.5" (OG) DIY Kit, Draftek experiments #001 / #002 / #003 / #004 / #005, Seeed reTerminal Sticky, M5Stack PaperMono, Linux, Waveshare Touch-LCD-7B, ZECTRIX NOTE4 |
| DRAFTLING_BATTERY_BQ27220         | Selects the BQ27220 fuel-gauge backend (`battery_init_bq27220(bus)`) instead of the GPIO ADC backend. On the Seeed reTerminal Sticky the bus passed in is a second, dedicated one main.cpp creates just for the gauge, not `shared_i2c_bus` | T5 E-Paper S3 Pro / Pro Lite, Seeed reTerminal Sticky |
| DRAFTLING_BATTERY_BQ27220_GAUGE_SOC | BQ27220 percentage comes from the gauge's StateOfCharge (0x2C) instead of the voltage LUT; only for gauges whose Data Memory is programmed for the pack | Seeed reTerminal Sticky |
| DRAFTLING_BATTERY_CW2017          | Selects the CW2017 fuel-gauge backend (`battery_init_cw2017(shared_i2c_bus)`); no charger IC on the bus, so charging state always reads unknown | Xteink X4 Pro / X4 Classic |
| DRAFTLING_BATTERY_AXP2101         | Selects the AXP2101 PMIC backend (`battery_init_axp2101(shared_i2c_bus)`); real integrated charger, so charging state is reported directly. Same chip's ALDO3 output also powers the e-paper panel -- see `battery_axp2101_enable_display_rail()`, called from the display backend's `display_set_shared_i2c_bus()` before `display_init()` | Waveshare ESP32-S3-ePaper-3.97 |
| DRAFTLING_BATTERY_M5PM1           | Selects the M5PM1 backend (`battery_init_m5pm1(shared_i2c_bus)`, called early in boot since the chip gates the board's rails); voltage-only, "charging" = on USB. Its PWM0 drives the front-light (`battery_m5pm1_set_frontlight()`) | M5Stack PaperMono |
| DRAFTLING_HAS_WIFI_FILE_SERVER    | Builds the web file server into the editor (F1 -> Connectivity -> Web file server, `components/wifi_file_server/`) | every device build except the ESP32-C61 (not Linux, web or the online demo) |
| DRAFTLING_TARGET_ONLINE_DEMO      | Set by `online_demo/tools/Kconfig.demo` only: the online demo, which reuses a device board's defaults, leaves hardware-only features out | online demo |
| DRAFTLING_LIGHT_SLEEP             | Automatic light sleep between key presses and Bluetooth events (see "main/"); selects the ESP-IDF options it needs | RLCD-4.2, PaperS3, PaperMono, LilyGO T5 E-Paper S3 Pro / Pro Lite, LilyGO T5 4.7" S3 (not as MicroJournal Rev.7), Xteink X4 Pro / X4 Classic, Waveshare ESP32-S3-ePaper-3.97, Seeed reTerminal E1001 / Sticky, Seeed TRMNL 7.5" (OG) DIY Kit, ZECTRIX NOTE4, Elecrow CrowPanel 5.79", OnePage Reader, Draftek experiments #001 / #002 / #004 / #005 |
| DRAFTLING_NATIVE_USB_PORT         | The board's USB port is the chip's own, used as a device: a button press pauses light sleep for 10 s so that a computer finds it | every DRAFTLING_HAS_USB_MSC board, Seeed TRMNL 7.5" (OG) DIY Kit, OnePage Reader |
| DRAFTLING_CPU_MIN_FREQ_MHZ        | `int`: the CPU's idle frequency with `CONFIG_PM_ENABLE` | 160 on the ESP32-S31, 80 elsewhere |
| DRAFTLING_HAS_FW_UPDATE           | Builds `components/fw_update/` (the Draftling app description and the updater); F1 -> System & Storage -> "Update firmware from SD card..." / "over WiFi..." show only with a spare OTA slot; `DRAFTLING_FW_UPDATE_MANIFEST_URL` names the manifest the WiFi update reads | every device build (not Linux / web) |
| DRAFTLING_FW_UPDATE_OFFER         | Prompted: F1 -> System & Storage offers "Update firmware from SD card..." / "over WiFi..." (with a spare OTA slot) | MicroJournal Rev.7 (`sdkconfig.defaults.microjournal_rev7`) |
| DRAFTLING_HAS_KERMIT              | Builds `components/kermit/` and shows F1 -> Sync -> "Sync via browser" (Kermit file server on the serial console); only boards whose USB port is the ESP32-S3's native USB -- not boards with a USB-to-UART bridge, whose DTR / RTS auto-reset lines reset the chip when a computer opens the port | Every `DRAFTLING_HAS_USB_MSC` board |
| DRAFTLING_USB_HOST_NATIVE         | Prompted, every ESP32-S3 board except those with `DRAFTLING_NATIVE_USB_PINS_TAKEN`: the native USB port (GPIO19 / GPIO20) is a USB keyboard host instead of a device -- sets DRAFTLING_HAS_USB_HOST, turns off DRAFTLING_HAS_USB_MSC (and so Kermit), selects ESP-IDF's `USB_HOST_HUBS_SUPPORTED` (the `usb` component, only in the build while usb_host_hid is), sets DRAFTLING_NO_BLUETOOTH to save battery: `ble_keyboard.cpp` compiles to its no-op stubs and main.cpp never calls `ble_keyboard_init()`, even with `CONFIG_BT_ENABLED` still on in the board's sdkconfig (the controller is never started; `CONFIG_BT_ENABLED=n`, as in the microjournal presets, only saves flash) | default y on MicroJournal Rev 5; set by the `microjournal_rev7` preset |
| DRAFTLING_NATIVE_USB_PINS_TAKEN   | GPIO19 / GPIO20 serve something else (touch I2C, Rev.6 keyboard columns), so DRAFTLING_USB_HOST_NATIVE is not offered | Sunton 8048S043 / 8048S070, Elecrow CrowPanel 5.0", VIEWE UEDX80480043E-WB, Seeed reTerminal E1001, MicroJournal Rev.6 |
| DRAFTLING_HAS_MATRIX_KBD          | Builds `components/matrix_kbd` (keyboard matrix on GPIO pins, pins and keymap from the board header); main.cpp starts it and counts it as a wired keyboard | MicroJournal Rev.6, Rev.8 |
| DRAFTLING_HAS_USB_HOST            | Enables the `usb_kbd` USB HID keyboard host (boot-time probe; BLE stays idle while a USB keyboard is present) | M5Stack Tab5, any S3 board with DRAFTLING_USB_HOST_NATIVE (MicroJournal Rev 5 / Rev.7), WKS ESP32-S31 CB |
| DRAFTLING_USB_HOST_BSP_MANAGED    | USB PHY, VBUS and the USB Host library task are owned by the board BSP (`bsp_usb_host_start()`); otherwise `usb_kbd_init()` installs the host library and its task itself (ESP32-S3 native USB-OTG) | M5Stack Tab5 |
| DRAFTLING_USB_HOST_DEP            | `int` mirror (0/1) of DRAFTLING_HAS_USB_HOST, tested by the `espressif/usb_host_hid` rule in `components/usb_kbd/idf_component.yml` (the component manager reads `sdkconfig.json`, which omits hidden bool symbols that are n); `components/usb_kbd/` registers as an empty component when DRAFTLING_HAS_USB_HOST is unset, so neither it nor `usb_host_hid` is compiled on other boards | M5Stack Tab5, MicroJournal Rev 5 |
| DRAFTLING_HAS_POWER_LATCH         | Enables the `power` component: TCA9554-latched battery rail + PWR-button long-press = power off; standby cuts the latch before falling back to deep sleep | Touch-LCD-3.49 |
| DRAFTLING_SD_SDMMC                | Routes SD init through the on-chip SDMMC peripheral (1-bit) instead of generic SPI | RLCD-4.2, Freenove FNK0104 family, Waveshare LCD-3.16, Xteink X4 Pro / X4 Classic, Waveshare ESP32-S3-ePaper-3.97, M5Stack PaperMono, WKS ESP32-S31 CB, Waveshare Touch-LCD-7B |
| DRAFTLING_WAKEUP_GPIO             | RTC-capable EXT0 wake-up GPIO; consumed by `components/standby/standby.cpp` | per-model defaults |
| DRAFTLING_TOUCH_ST77922           | Adds the ST77922 TDDI touch poll routine to `components/touchscreen/touchscreen.cpp` (16-bit register addresses, info at 0x0010, point 0 at 0x0014) | Freenove FNK0104N |
| DRAFTLING_TOUCH_FT6336U           | Adds the FT6336U poll routine to `components/touchscreen/touchscreen.cpp` (8-bit register protocol) | Freenove FNK0104B / FNK0104S, M5Stack PaperMono (FT6336G), NiceMCU-C5E-DEV_2.8IPS (CST816D or FT6336G), WKS ESP32-S31 CB (FT5446, display type 4; next to the GT911 driver, `touchscreen_config_t::controller`) |

Components MUST key off these derived symbols; they MUST NOT
test `DRAFTLING_MODEL_*` directly. Adding a new model means
adding new `default` lines to each of the symbols above (plus
the width / height / rotate-default symbols), creating a new per-board
header file under `main/boards/` with the board's `BOARD_NAME`, pin
numbers and `WAKEUP_GPIO_NUM`, adding the corresponding `#elif` include
directive in `main/app_config.h`, updating the matching display init
branch in `main/main.cpp`, and putting code only that board needs into
`main/boards/<board>.cpp` (see "main/" under "Component Details").

#### Display Rotation (DRAFTLING_DISPLAY_ROTATE)

A `choice` that sets the **build-time base** display rotation angle.
Options are 0, 90, 180, and 270 degrees. The default is 0 (no
rotation); the natively-portrait Freenove panels default to 90 and the
Tab5 and the Waveshare LCD-3.16 to 270 so the editor renders landscape. The selected angle is
exposed as the hidden `int` symbol **DRAFTLING_DISPLAY_ROTATE_ANGLE**,
consumed in `app_config.h` as `DISPLAY_ROTATE`.

The runtime **"Display orientation"** setting (F1 -> Settings ->
Display; see the
"Display orientation" section below) adds
`DRAFTLING_DISPLAY_PORTRAIT_EXTRA_ROTATE` degrees on top of this for
portrait -- a second non-prompted derived `int` in this file, default
90, set to 270 on the Xteink X4 Pro / X4 Classic. `app_config.h`'s
`DISPLAY_ROTATE_EFFECTIVE` is what `main.cpp` actually passes to
`draftling_lvgl_port_init()`.

#### High-density font selection (DRAFTLING_DISPLAY_HIDPI)

Non-prompted derived `bool`. When set, the board renders the UI 1:1
(logical resolution == physical panel resolution) using the larger
**Hack** font family instead of upscaling a lower-resolution Greybeard
framebuffer. This is enabled by default on the boards whose panels are
dense enough that native-size Greybeard text would be too small: the
M5Stack PaperS3, both LilyGO T5 E-Paper S3 Pro variants, the M5Stack
Tab5, and the Sunton 8048S070 / 8048S043. See the "Hack fonts" section
under Font Creation Process for the sizes and script coverage. Because
the symbol is non-prompted, the per-model default re-applies
automatically whenever `DRAFTLING_HARDWARE_MODEL` changes -- no need to
delete `sdkconfig`.

This flag replaced the former `DRAFTLING_DISPLAY_SCALE` integer, which
rendered LVGL into a lower-resolution logical buffer and then expanded
each pixel into a SCALE x SCALE block in the display backend. That
approach produced blocky, upscaled glyphs; rendering the Hack font at
its native size at full panel resolution is sharper. The display
backends now always run their 1:1 (SCALE == 1) path.

### components/kb_layout/Kconfig.projbuild -- Language Pack and Keyboard Layouts

This file defines the **DRAFTLING Language Pack and Keyboard Layouts**
menu: the `DRAFTLING_LANG_PACK` choice (`_DEFAULT`, `_JKV`,
`_CHINESE`, `_INDIC`, and the Linux-only
`_ALL`; its name is the string `DRAFTLING_LANG_PACK_NAME`) and one
`bool` per layout, whose default follows the pack (every layout is
`y` in the `all` pack):

| Symbol | Layout | Default |
|--------|--------|---------|
| KB_LAYOUT_ENABLE_US | US-English (QWERTY) | y (every pack) |
| KB_LAYOUT_ENABLE_UA | Ukrainian (Cyrillic) | y in the default pack |
| KB_LAYOUT_ENABLE_DE | German (QWERTZ) | y in the default pack |
| KB_LAYOUT_ENABLE_FR | French (AZERTY) | y in the default pack |
| KB_LAYOUT_ENABLE_HE | Hebrew (SI 1452) | y in the default pack |
| KB_LAYOUT_ENABLE_DE_CH | Swiss German (QWERTZ) | y in the default pack |
| KB_LAYOUT_ENABLE_FR_CH | Swiss French (QWERTZ) | y in the default pack |
| KB_LAYOUT_ENABLE_IT | Italian (QWERTY) | y in the default pack |
| KB_LAYOUT_ENABLE_PT | Portuguese, Portugal (QWERTY) | y in the default pack |
| KB_LAYOUT_ENABLE_BR | Portuguese, Brazil (ABNT2) | y in the default pack |
| KB_LAYOUT_ENABLE_ES | Spanish, Spain (QWERTY) | y in the default pack |
| KB_LAYOUT_ENABLE_GB | United Kingdom (QWERTY) | y in the default pack |
| KB_LAYOUT_ENABLE_SE_FI | Swedish / Finnish (QWERTY) | y in the default pack |
| KB_LAYOUT_ENABLE_NO | Norwegian (QWERTY) | y in the default pack |
| KB_LAYOUT_ENABLE_DK | Danish (QWERTY) | y in the default pack |
| KB_LAYOUT_ENABLE_PL | Polish, programmers (QWERTY) | y in the default pack |
| KB_LAYOUT_ENABLE_CZ | Czech (QWERTZ) | y in the default pack |
| KB_LAYOUT_ENABLE_SK | Slovak (QWERTZ) | y in the default pack |
| KB_LAYOUT_ENABLE_HU | Hungarian (QWERTZ) | y in the default pack |
| KB_LAYOUT_ENABLE_RO | Romanian, standard (QWERTY) | y in the default pack |
| KB_LAYOUT_ENABLE_HR | Croatian / Slovenian (QWERTZ) | y in the default pack |
| KB_LAYOUT_ENABLE_TR | Turkish Q (QWERTY) | y in the default pack |
| KB_LAYOUT_ENABLE_FR_CA | Canadian French, traditional (QWERTY) | y in the default pack |
| KB_LAYOUT_ENABLE_CRH | Crimean Tatar, Latin (QWERTY) | y in the default pack |
| KB_LAYOUT_ENABLE_CRH_B | Crimean Tatar, Latin, variant B (QWERTY) | y in the default pack |
| KB_LAYOUT_ENABLE_VI | Vietnamese (Telex) | y in the jkv pack |
| KB_LAYOUT_ENABLE_KO | Korean (2-set Hangul) | y in the jkv pack |
| KB_LAYOUT_ENABLE_JA | Japanese (romaji, kana-kanji) | y in the jkv pack |
| KB_LAYOUT_ENABLE_ZH | Chinese (pinyin) | y in the chinese pack |
| KB_LAYOUT_ENABLE_TA99 | Tamil 99 | y in the indic pack |
| KB_LAYOUT_ENABLE_TA_TW | Tamil Typewriter | y in the indic pack |
| KB_LAYOUT_ENABLE_TA_IN | Tamil InScript | y in the indic pack |
| KB_LAYOUT_ENABLE_TA_TV | Tamil Taravinyas | y in the indic pack |
| KB_LAYOUT_ENABLE_HI_IN | Hindi InScript (Devanagari) | y in the indic pack |
| KB_LAYOUT_ENABLE_MR_IN | Marathi InScript (Devanagari) | y in the indic pack |
| KB_LAYOUT_ENABLE_NE_TR | Nepali Traditional (Devanagari) | y in the indic pack |
| KB_LAYOUT_ENABLE_NE_RO | Nepali Romanized (Devanagari) | y in the indic pack |
| KB_LAYOUT_ENABLE_BN_IN | Bengali InScript | y in the indic pack |
| KB_LAYOUT_ENABLE_BN_PR | Bengali Probhat | y in the indic pack |
| KB_LAYOUT_ENABLE_BN_NJ | Bengali National (Jatiya) | y in the indic pack |
| KB_LAYOUT_ENABLE_TE_IN | Telugu InScript | y in the indic pack |
| KB_LAYOUT_ENABLE_TE_SA | Telugu Sarala | y in the indic pack |
| KB_LAYOUT_ENABLE_TE_RTS | Telugu RTS (phonetic) | y in the indic pack |
| KB_LAYOUT_ENABLE_TE_PO | Telugu Pothana | y in the indic pack |
| KB_LAYOUT_ENABLE_TE_AP | Telugu Apple | y in the indic pack |
| KB_LAYOUT_ENABLE_DVORAK | English (Dvorak) | y in the default pack |
| KB_LAYOUT_ENABLE_BEPO | French (BEPO) | y in the default pack |
| KB_LAYOUT_ENABLE_FR_AFNOR | French (AZERTY, AFNOR) | y in the default pack |
| KB_LAYOUT_ENABLE_FR_LINUX | French (AZERTY, Linux) | y in the default pack |
| KB_LAYOUT_ENABLE_BE | French (Belgium) | y in the default pack |
| KB_LAYOUT_ENABLE_COLEMAK | English (Colemak) | y in the default pack |

Derived: `DRAFTLING_HAS_LATIN_EXT_A` (PL, CZ, SK, HU, RO, HR, TR,
CRH, CRH-B, BEPO, FR-AF or FR-LX enabled) compiles the Latin Extended-A font subset;
`DRAFTLING_HAS_LATIN_EXT_X` (VI, KO, JA, ZH or BEPO enabled) the Latin
extension subset;
`DRAFTLING_HAS_CJK` (KO, JA or ZH enabled) compiles the CJK
fonts; `DRAFTLING_CJK_FONT_SET` picks the font set under
`components/fonts/cjk/` (`jako`, the merged ja and ko sets, when JA and
KO are both on; else `ja` / `zh` / `ko`, the first enabled of JA, ZH,
KO; `all` in the all pack);
`DRAFTLING_HAS_TAMIL` (any Tamil layout) compiles the Tamil fonts;
`DRAFTLING_HAS_DEVANAGARI` (any Devanagari layout) the Devanagari
fonts, `DRAFTLING_HAS_BENGALI` (any Bengali layout) the Bengali fonts,
`DRAFTLING_HAS_TELUGU` (any Telugu layout) the Telugu fonts,
`DRAFTLING_HAS_INDIC_SHAPING` (any of the three) `indic_font.c` and
HarfBuzz; `DRAFTLING_TALL_LINES` (Tamil, Devanagari, Bengali or Telugu) the
taller lines.

Disabling unused layouts saves flash space because the translation
tables for disabled layouts are excluded from the build. The `kb_layout`
component reads these symbols at compile time to conditionally compile
only the enabled layout tables. Board `sdkconfig.defaults.*` files do
not set layout symbols: every board builds the pack's full layout set,
and users pick theirs with the runtime "Active layouts" setting below.
The `sdkconfig.defaults.lang_<pack>` files set every layout explicitly.

Which of the *compiled-in* layouts actually get cycled through at
runtime is a separate, user-facing "Active layouts" setting (F1 ->
Settings -> Keyboard), independent of this Kconfig menu -- see the `kb_layout`
component writeup above. Its NVS key differs per pack (`actlayouts`,
`actlay_jkv`, `actlay_zh`, `actlay_in`, `actlay_all`; the retired
`actlay_vi` / `actlay_ko` / `actlay_ja` must not be reused), because the bit
order follows the compiled-in layouts. The mask is 64 bits
(`kb_layout_get_active_mask()`); the packs with at most 32 layouts keep
storing it as a `u32` (a `static_assert` in `editor_ui.cpp` stops the
build past 32; the default pack has 31), only `actlay_all` is a `u64`.

**The `all` pack** (`DRAFTLING_LANG_PACK_ALL`, `depends on
IDF_TARGET_LINUX || IDF_TARGET_WEB`, `sdkconfig.defaults.lang_all`, not
in `idf_ext.py`'s `LANG_PACKS`): every layout, input method and font of
the other packs, 51 layouts, for the Linux program and the web
client only -- too large for a device's flash. Its default active set is US only.
`DRAFTLING_CJK_FONT_SET` is `"all"`:
`firmware/components/fonts/tools/merge_cjk_fonts.py` merges the ja, zh
and ko blobs at build time (kana from ja, bopomofo
from zh, Hangul from ko, other code points from ja, then zh, then ko),
so there is no committed `cjk/all/`.

## Building

Requires ESP-IDF v6.1 or later (the top-level `CMakeLists.txt` stops
with a `FATAL_ERROR` on older versions).

Every managed component has an exact version in the `idf_component.yml`
files (no `^` / `~` ranges), including the ones only pulled in by
another component (TinyUSB under esp_tinyusb, `espressif/usb` under
usb_host_hid, the Tab5 BSP's dependencies, listed in
`components/display/idf_component.yml` under the same
`target == esp32p4` rule), and epdiy by commit. `dependencies.lock`
stays out of git: the component manager rewrites it for each target
and board, and with exact manifests it resolves to the same versions
anyway. A range once let a builder keep an older LVGL than the code
needs (`lv_text_get_line_width()` is new in 9.6; `lv_wrap_spaces.c`
and `lv_rtl_line_width.c` now `#error` on an older LVGL). To update a
library: change its pin (and the pins of what it pulls in), delete
`dependencies.lock` and `managed_components/`, reconfigure one board of
each dependency set (ESP32-S3 with and without USB host, P4, C5, C61),
check the resolved versions in `dependencies.lock` against the pins,
and build. Keep the Linux / web / demo LVGL pin (`linux/Makefile`, the
Flatpak manifest) on the same release.

PSRAM is required on every supported board. The editor gap buffer
(sized dynamically at startup from the PSRAM that is free when
`editor_init()` runs -- typically a few hundred KB up to a few MB
depending on the board), the display
framebuffers, the LVGL widget heap (`CONFIG_LV_USE_CUSTOM_MALLOC` routes
through PSRAM), the Git client's ~24 KB task stack, zlib state and
diff3 LCS matrix (object data itself goes through scratch files on the
SD card), and
the Bluedroid host environment (`CONFIG_BT_BLE_DYNAMIC_ENV_MEMORY` plus
`CONFIG_BT_ALLOCATION_FROM_SPIRAM_FIRST`) all assume `MALLOC_CAP_SPIRAM`
is available. The top-level `CMakeLists.txt` aborts the configure step
with a `FATAL_ERROR` if `CONFIG_SPIRAM` is not set. Targets without
on-chip PSRAM support (e.g. ESP32-S2, bare ESP32-C3 modules without
PSRAM) are not supported.

`firmware/` ships a `CMakePresets.json` with one preset per supported
board (`waveshare_rlcd42`, `m5stack_papers3`, `lilygo_t5_epd_s3_pro`,
`lilygo_t5_epd_s3_pro_h752`, `lilygo_t5_47_s3`, `microjournal_rev7`,
`waveshare_touch_lcd_349`, `m5stack_tab5`,
`guition_jc3248w535`, `sunton_8048s070`, `sunton_8048s043`,
`waveshare_touch_lcd_7`, `waveshare_touch_lcd_7b`, `elecrow_crowpanel_50`, `viewe_uedx80480043`, `guition_jc4827w543c`, `waveshare_lcd_316`, `freenove_fnk0104a`, `freenove_fnk0104b`,
`freenove_fnk0104s`, `freenove_fnk0104n`, `microjournal_rev5`,
`microjournal_rev6`, `microjournal_rev6_n8r2`, `microjournal_rev8`,
`viewe_uedx24320028_ueed035hv`, `xteink_x4_pro`, `xteink_x4_classic`,
`elecrow_crowpanel_579`, `waveshare_epaper_397`,
`seeed_reterminal_e1001`, `seeed_trmnl_75_og_diy`, `draftek_exp001`, `draftek_exp002`, `draftek_exp003`, `draftek_exp004`, `draftek_exp005`, `draftek_exp006`, `zectrix_note4`, `seeed_reterminal_sticky`,
`m5stack_papermono`, `nicemcu_c5_28ips`, `onepage_c61`, `wks_s31_cb` --
the ESP32-S31 is a preview target in ESP-IDF 6.1, so that preset needs
`idf.py --preview --preset wks_s31_cb ...`). Each
preset points `SDKCONFIG_DEFAULTS` at `sdkconfig.defaults`,
`sdkconfig.defaults.bluetooth` (left out for boards without Bluetooth,
so no Bluetooth option is set for a disabled stack -- ESP-IDF 6.1
reports such settings) and its own `sdkconfig.defaults.<board>` file (which sets `CONFIG_IDF_TARGET` and
the board's `CONFIG_DRAFTLING_MODEL_*` option), and places `binaryDir` /
`SDKCONFIG` under `build/<board>` so every board's build output stays
isolated. Run these from inside `firmware/`:

```bash
cd firmware
idf.py --preset waveshare_rlcd42 build
idf.py --preset waveshare_rlcd42 -p /dev/ttyACM0 flash monitor
```

A language pack other than the default is selected with `--lang-pack`
(or `DRAFTLING_LANG_PACK`) and builds in `build/<pack>/<board>`; see
"Language packs":

```bash
idf.py --preset waveshare_rlcd42 --lang-pack jkv build
```

Feature packs (see "Feature packs") are selected with `--feature-pack`
(or `DRAFTLING_FEATURE_PACKS`) and build in `build/<variant>/<board>`:

```bash
idf.py --preset waveshare_rlcd42 --feature-pack neo build    # build/neo/...
idf.py --preset waveshare_rlcd42 --lang-pack jkv --feature-pack neo build  # build/jkv+neo/...
```

If you pull new changes that touch `sdkconfig.defaults` or a board's
`sdkconfig.defaults.<board>` file, delete the preset's generated
`sdkconfig` so the defaults are re-applied. After a change to a
preset's `SDKCONFIG_DEFAULTS` list in `CMakePresets.json`, delete the
whole `build/<board>` directory: its CMake cache keeps the old list.
The top-level `CMakeLists.txt` stops a build whose sdkconfig has
Bluetooth off on a board without `CONFIG_DRAFTLING_NO_BLUETOOTH`,
which is what such a stale build directory produces.

```bash
rm -f build/waveshare_rlcd42/sdkconfig    # from inside firmware/
idf.py --preset waveshare_rlcd42 build
```

## Publishing a Release

The project version lives in one place: `set(PROJECT_VER "X.Y.Z")` in
the top-level `CMakeLists.txt`, set before `project(draftling)`. ESP-IDF
embeds it in the app image's `esp_app_desc_t`; `components/editor/editor_ui.cpp`
reads it back at runtime via `esp_app_get_description()->version` and
shows it in the F1 menu's bottom status row. Bump this string as the
first step of every release.

A release also publishes prebuilt binaries for the boards covered by
the web flasher (https://flasher.draftling.art/, the
`draftling-flasher` repository, see below) only -- never as GitHub release assets. The flasher covers
every board of the "Ready-made consumer grade hardware" list in
`README.md` -- `xteink_x4_pro`, `xteink_x4_classic`,
`seeed_reterminal_sticky`, `m5stack_papermono`,
`lilygo_t5_epd_s3_pro`, `lilygo_t5_epd_s3_pro_h752`,
`waveshare_touch_lcd_349`, `seeed_reterminal_e1001`, `m5stack_tab5`,
`onepage_c61`, `m5stack_papers3`, `microjournal_rev5`,
`microjournal_rev6`, `microjournal_rev6_n8r2`, `microjournal_rev7`,
`microjournal_rev8` -- plus the DIY
boards it already offered: `waveshare_rlcd42`, `waveshare_epaper_397`,
`seeed_trmnl_75_og_diy`, `freenove_fnk0104a`, `freenove_fnk0104s`,
`elecrow_crowpanel_579`, `waveshare_touch_lcd_7b`
(`DEP_GROUPS` in `firmware/build_release.sh`; when a board joins the
"Ready-made" list, add it there and to the flasher). Every board gets
every supported language pack (`default`, `jkv`, `chinese`, `indic`)
and no feature pack (see "Feature packs"):
the default pack is the release's `parts`, the others are in its
`languagePacks` array in `manifest.json` (`defaultPackName` names the
default one). Only a board with a 4 MB flash gets just the default
pack, the only one that fits (`build_release.sh` skips the others).
The Linux program is not in `manifest.json`: the flasher's own page
`linux.html` (static, linked from the header of `index.html`) has the
download links and install instructions, with a version for each kind
of package. The Debian packages (`make deb` / `make deb ARCH=arm64` /
`make deb ARCH=armhf` in `linux/`,
`firmware/<tag>/draftling_<version>_<arch>.deb`) are built only with
Ubuntu 22.04's glibc, so the packages run on the oldest glibc the
program supports: on an Ubuntu 22.04 machine, or on any amd64
machine with `linux/build-debs.sh`, which builds them in an Ubuntu
22.04 podman container (`linux/install-deps.sh` installs podman,
flatpak and qemu; `linux/build-flatpaks.sh` builds the Flatpaks on the
machine itself; both write to `linux/build/dist/`; see "Release
builds on any machine" in `linux/README.md`). A release rebuilds all
three, together with
the Flatpak bundles (`make flatpak` in `linux/`,
`firmware/<tag>/draftling_<version>_{x86_64,aarch64}.flatpak`, whose
glibc comes from the Flatpak runtime), copies them to
`firmware/vX.Y.Z/` and updates their links, file names and versions
in `linux.html`. Without Ubuntu 22.04 or that container, do not
rebuild the Debian packages: leave their links in `linux.html`
untouched (they keep pointing at the tag of their last packages) and
keep those files in the flasher. In an Ubuntu 22.04 LXC container `make flatpak`
uses Flathub's `org.flatpak.Builder` (Ubuntu 22.04's flatpak-builder
1.2 is too old for the 25.08 SDK), `--disable-rofiles-fuse` (no
`/dev/fuse`) and `dbus-run-session` (no session bus); the aarch64
build needs `qemu-user-static` installed on the container's host
(binfmt_misc is the host kernel's, and only a static qemu registered
with the F flag runs inside the build sandbox).
The Tab5 entry also carries the C6 upgrade tool as a second release
(tag `c6-upgrade-<V>`, `label` "C6 upgrade tool <V>", one image, no
language packs, files in `firmware/c6-upgrade-<V>/` of the flasher),
where `<V>` is the esp-hosted version it installs: the pin in
`misc/p4_upgrade_cp/cp/main/idf_component.yml`, which is also the
app version of both the C6 image and the P4 tool. Build it with
`misc/p4_upgrade_cp/build.sh m5stack_tab5` (files from
`misc/p4_upgrade_cp/p4/build/m5stack_tab5/`); it only needs a new
release when that pin changes. ESP32-P4 images put the
bootloader at `0x2000`, not `0x0`: take the offsets from each build's
`flasher_args.json`. Extend the list
there as more boards get a web-flasher entry. A release does not need to
cover every board with prebuilt binaries -- the flasher's manifest
tracks a `releases` list per board (see below), so a board can simply
keep pointing at an older tag until it is next rebuilt. Every board
is tested on physical hardware before its images are published, so a
manifest `description` carries no "untested" marker.

Note: step 5 below refers to the flasher repository's `firmware/`
folder (`../draftling-flasher/firmware/`, its binaries), not the
`firmware/` build tree of steps 1-4.

1. Bump `PROJECT_VER` in `firmware/CMakeLists.txt`, move the
   `CHANGELOG.md` `[Unreleased]` entries under a new `[X.Y.Z]` heading
   (see "Changelog" above), commit, and push `main` (along with
   whatever else is going into the release).
2. Build every flasher board with every language pack at the
   commit that will be tagged -- always in parallel, with
   `firmware/build_release.sh` (never one `idf.py` build after
   another):
   ```bash
   cd firmware
   ./build_release.sh                  # every flasher board
   ./build_release.sh xteink_x4_pro    # or just the boards named
   ```
   The script runs `PARALLEL` builds at once (default: half the CPUs),
   each with `IDF_PY_BUILD_JOBS` compile jobs (default 4), which keeps
   every CPU busy through the single-threaded link steps;
   logs go to `build/release-logs/<board>-<pack>.log` and the failures
   are listed at the end. Builds of one tree share
   `managed_components/`, `dependencies.lock` and the component
   manager's cache (two CMake runs at once fail on the lock of its
   epdiy git checkout), and the component manager deletes the
   components the board it configures does not use. So the script runs
   the CMake step (`idf.py reconfigure`) for one build at a time and
   only the compile / link step (`idf.py build`) in parallel, and only
   for boards with the same dependency set: `DEP_GROUPS` lists one
   group per set (plain ESP32-S3; USB-host ESP32-S3; ESP32-P4) and the
   groups run one after the other. When a board joins the web flasher,
   add it to the group matching its dependencies (a new group if none
   matches), then sanity-check the output.
3. Tag and push:
   ```bash
   git tag -a vX.Y.Z -m "Release X.Y.Z"
   git push origin vX.Y.Z
   ```
4. Create the GitHub release with the `[X.Y.Z]` changelog section as
   its notes. **Do NOT attach firmware binaries (or any other files)
   to the GitHub release** -- no `gh release upload`, no file
   arguments to `gh release create`. Prebuilt images are published
   only through the web flasher (step 5).
   ```bash
   gh release create vX.Y.Z --title "Release X.Y.Z" --notes-file notes.md
   ```
5. Update the web flasher in the `draftling-flasher` repository
   (`../draftling-flasher`; its `README.md` has the layout and
   rationale, its `AGENTS.md` the rules) and deploy it. Each
   board gets three images, named
   `draftling-<board>[-bootloader|-partition-table].bin` (from
   `firmware/build/<board>/bootloader/bootloader.bin`,
   `firmware/build/<board>/partition_table/partition-table.bin`, and
   `firmware/build/<board>/draftling.bin`).
   `xteink_x4_pro`, `xteink_x4_classic`, `seeed_reterminal_sticky`
   and `microjournal_rev7` each also need a fourth image,
   `draftling-<board>-otadata.bin`
   (from `firmware/build/<board>/ota_data_initial.bin`): their
   partition tables are dual-OTA (`partitions_xteink_x4_pro.csv` /
   `partitions_xteink_x4_classic.csv` /
   `partitions_seeed_reterminal_sticky.csv` /
   `partitions_microjournal_rev7.csv`), so a clean flash must
   also (re)initialise the `otadata` partition (`0xd000`; `0xf000` on
   the Rev.7) -- an 8 KB
   all-`0xFF` blob that makes the bootloader pick `ota_0`. Otherwise a
   stale `otadata` left by the stock firmware could point the
   bootloader at the empty `ota_1`. `waveshare_epaper_397` uses the
   default single-"factory"-app partition table like most other boards,
   so it needs only the usual three images.

   The site (`index.html`, `app.js`, `style.css`, `linux.html`,
   `manifest.json`, `git-sync.html`) is in git; the binaries in
   its `firmware/<tag>/` (board images and Linux packages) are not
   (`.gitignore`): they live in the checkout releases are made from,
   and on the server. The site is served from the project's own web
   server, from `/opt/flasher.draftling.art/www`; the server's SSH
   destination is not recorded in this repository (ask the user if it
   is not in your private notes).
   - Add `firmware/vX.Y.Z/` there with those images, named
     as above, for each board included in this release (including
     `draftling-xteink_x4_pro-otadata.bin`,
     `draftling-xteink_x4_classic-otadata.bin`,
     `draftling-seeed_reterminal_sticky-otadata.bin` and
     `draftling-microjournal_rev7-otadata.bin` for those four
     boards).
   - In `manifest.json`, each board has its own `releases` array
     (newest first). For each board this release covers, put a new
     release entry for the new `tag` first (flash mode/freq/size,
     and `parts[].path` pointing at `firmware/vX.Y.Z/...`); the older
     entries stay, so the version dropdown still offers them. Leave
     boards this release does not cover
     untouched -- they keep pointing at whatever tag they last shipped
     under -- and likewise the Tab5's
     `c6-upgrade-<V>` release (see above). `xteink_x4_pro`,
     `xteink_x4_classic`, `seeed_reterminal_sticky` and
     `microjournal_rev7` each have a fourth `parts` entry:
     `{ "path": "firmware/vX.Y.Z/draftling-<board>-otadata.bin",
     "offset": "0xd000" }` (their `draftling-<board>.bin` app part
     still sits at `0x10000`). The Rev.7 differs: otadata at `0xf000`
     and the app at `0x20000` (`partitions_microjournal_rev7.csv`);
     take the offsets from `flasher_args.json`. The `draftling-<board>.bin`
     files also serve as the images for "Update firmware from SD card"
     and the WiFi update reads the first release of each board
     (`docs/firmware-update.md`), so keep their names and put the newest
     release first.
   - Old versions are not removed: never delete a release entry or a
     file under its `firmware/` (there or on the server) unless the
     user explicitly asks for it. When asked, remove the entries and
     the files nothing refers to any more, and deploy with `--prune`.
   - Commit the site files (`manifest.json`, `linux.html`, ...) on
     the flasher repository's `main`, push, then deploy from there:
     ```bash
     cd ../draftling-flasher
     ./deploy.sh <ssh destination>
     ```
     It first copies the live site on the server
     (`/opt/flasher.draftling.art/www`) to `www.new-<time>` (hard
     links), sends this folder's new and changed files into that copy
     (binaries included; not `README.md`, `AGENTS.md`, `deploy.sh` or
     dot files)
     without removing anything, so images this checkout lacks stay on
     the server, checks that every file `manifest.json` and
     `linux.html` point to is there (otherwise it stops and the live
     site stays), and renames the copy to `www`, keeping the site it
     replaces as `www.prev` (rollback: `mv www www.bad && mv www.prev
     www`). `./deploy.sh --prune <ssh destination>` also removes
     from the server what is not in this folder -- only on the user's
     explicit request. Every change (a release, a one-off image, a fix
     to the page) is a normal commit on the flasher repository's
     `main`, pushed, plus a deployment; the history is never squashed
     or rewritten, and there is no GitHub Pages.

Note: the `gh` CLI here is authenticated with a fine-grained PAT that
can create tags, releases, and release assets, but is *not* authorized
to manage repository settings (e.g. `gh api repos/.../pages` returns
403).
