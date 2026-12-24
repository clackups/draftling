# Draftling: building the firmware

This page covers the ESP32 firmware. The native Linux program is built
with `make` in `linux/` (with its own requirements, Debian package and
Flatpak targets and an "all languages" pack); see
[linux/README.md](linux/README.md).

### Configuring enabled keyboard layouts

The set of compiled-in keyboard layouts follows the language pack (see
"Language packs" below) and can be fine-tuned via `idf.py menuconfig`
under **DRAFTLING Language Pack and Keyboard Layouts**, where each
layout can be enabled or disabled on its own. Disabling unused layouts
saves flash space.

## Building

Requires [ESP-IDF](https://docs.espressif.com/projects/esp-idf/en/stable/)
v6.1 or later.

The libraries the firmware downloads (LVGL, epdiy, TinyUSB, the USB
host drivers, the M5Stack Tab5 BSP and everything it uses) have exact
versions in the `idf_component.yml` files, so every build uses the
same ones. `dependencies.lock` and `managed_components/` are generated
and not in git. A build directory from before the versions were pinned
may still hold other versions: if a build fails in LVGL or another
downloaded library, delete `firmware/dependencies.lock` and
`firmware/managed_components/` and build again.

All firmware sources and build files live under [`firmware/`](firmware),
which ships a [`CMakePresets.json`](firmware/CMakePresets.json) with one
configuration preset per supported board. Each preset sets the correct
IDF target and hardware model via its own `sdkconfig.defaults.<board>`
file, and places its build output under `build/<board>` with the
generated `sdkconfig` inside that same directory, so multiple boards
can be configured side by side without clobbering each other's build
state. Run every `idf.py` command from inside `firmware/`:

```bash
cd firmware
idf.py --preset waveshare_rlcd42 build
idf.py --preset waveshare_rlcd42 -p /dev/ttyACM0 flash
```

Available preset names: `waveshare_rlcd42`, `m5stack_papers3`,
`lilygo_t5_epd_s3_pro`, `lilygo_t5_epd_s3_pro_h752`,
`waveshare_touch_lcd_349`, `m5stack_tab5`, `guition_jc3248w535`,
`sunton_8048s070`, `sunton_8048s043`, `elecrow_crowpanel_50`,
`viewe_uedx80480043`, `guition_jc4827w543c`, `waveshare_touch_lcd_7`,
`freenove_fnk0104a`, `freenove_fnk0104b`, `freenove_fnk0104s`,
`microjournal_rev5`, `microjournal_rev8`,
`xteink_x4_pro`, `xteink_x4_classic`, `elecrow_crowpanel_579`,
`waveshare_epaper_397`, `seeed_reterminal_e1001`, `zectrix_note4`,
`seeed_reterminal_sticky`, `m5stack_papermono`, `nicemcu_c5_28ips`,
`wks_s31_cb`.

For the monochrome [ZECTRIX NOTE4](HARDWARE.md#zectrix-note4), back
up and verify all 16 MB of the original flash before the first
installation. To make a single image for address `0x0`, run these
commands in `firmware/` with ESP-IDF active.

```bash
idf.py --preset zectrix_note4 build
idf.py --preset zectrix_note4 merge-bin -o draftling-note4.bin
```

The resulting file is `build/zectrix_note4/draftling-note4.bin`.
For a first install on macOS, prepare the helper beside the image.

```bash
cp flash-note4.sh build/zectrix_note4/
cd build/zectrix_note4
shasum -a 256 draftling-note4.bin > SHA256SUMS
```

Put the monochrome NOTE4 in download mode and run
`bash flash-note4.sh /dev/cu.usbmodemXXXX` with its actual port.
The helper reuses a 16 MiB backup under `~/Note4-backup-*/` when its
device ID and checksum match. Otherwise it makes and verifies a new
backup. **It then flashes immediately without prompting.**

The merged image also covers the settings partition. For subsequent
updates with the same partition layout, return to `firmware/` and run
`idf.py --preset zectrix_note4 -p <port> app-flash` to keep settings
and pairings.

The ESP32-S31 (`wks_s31_cb`) is a preview target in ESP-IDF 6.1: add
`--preview` to every `idf.py` command for it, e.g.
`idf.py --preview --preset wks_s31_cb build`.

To avoid repeating `--preset` on every command, set the `IDF_PRESET`
environment variable instead:

```bash
export IDF_PRESET=waveshare_rlcd42
idf.py build
idf.py -p /dev/ttyACM0 flash monitor
```

If you pull new changes that touch `sdkconfig.defaults` or any of the
per-board `sdkconfig.defaults.<board>` files, delete the preset's
generated `sdkconfig` so the defaults are re-applied. If the change
also edits `CMakePresets.json` (a preset's list of defaults files),
delete the whole build directory instead, since its CMake cache keeps
the old list:

```bash
rm -f firmware/build/waveshare_rlcd42/sdkconfig
# or, after CMakePresets.json changes: rm -rf firmware/build/waveshare_rlcd42
cd firmware
idf.py --preset waveshare_rlcd42 build
```

## Language packs

A language pack is the set of keyboard layouts, input methods and
fonts built into one firmware image. The board preset picks the
hardware; the language pack is chosen separately, with the
`--lang-pack` option or the `DRAFTLING_LANG_PACK` environment
variable:

| Pack | Layouts | Image size (RLCD-4.2) |
|------|---------|-----------------------|
| `default` | US-English, Ukrainian, German, French, Hebrew, Swiss German, Swiss French, Italian, Portuguese, Spanish, United Kingdom, Swedish / Finnish, Norwegian, Danish, Polish, Czech, Slovak, Hungarian, Romanian, Croatian / Slovenian, Turkish, Canadian French, Crimean Tatar (Latin, two variants) | 2.3 MB |
| `jkv` | US-English, Japanese (romaji -> kana -> kanji), Korean (2-set Hangul), Vietnamese (Telex) | 5.3 MB |
| `chinese` | US-English, Simplified Chinese (pinyin) | 3.9 MB |
| `indic` | US-English, Hindi and Marathi InScript, Nepali Traditional and Romanized (Devanagari), Bengali InScript, Probhat and National (Jatiya), Telugu InScript, Sarala, RTS, Pothana and Apple, Tamil 99, Tamil Typewriter, Tamil InScript, Taravinyas | 3.6 MB |

Every pack fits every board with 8 MB of flash or more (with flash
document storage on an 8 MB flash, all but `jkv`). The 4 MB-flash
boards (Elecrow CrowPanel 5.0", Guition JC4827W543C) take only the
default pack; the build refuses the others there.

```bash
cd firmware
idf.py --preset waveshare_rlcd42 --lang-pack jkv build
idf.py --preset waveshare_rlcd42 --lang-pack jkv -p /dev/ttyACM0 flash

# the same, with environment variables
export IDF_PRESET=waveshare_rlcd42 DRAFTLING_LANG_PACK=jkv
idf.py build
```

`--lang-pack` must be given (or the variable set) for every command
on a non-default pack, including `flash` and `monitor`, because it
selects the build directory: the `default` pack builds in
`build/<board>` as before, any other pack in `build/<pack>/<board>`
(e.g. `build/jkv/waveshare_rlcd42`), with its own `sdkconfig`.
So images for different regions can be built side by side and never
share a build tree. The option is added to `idf.py` by
[`firmware/idf_ext.py`](firmware/idf_ext.py); it also appends
`sdkconfig.defaults.lang_<pack>` to the preset's defaults. If an
`sdkconfig` made for one pack is used to build another (for example
with a hand-picked `-B` directory), the build stops with a "Language
pack mismatch" error; delete that `sdkconfig` and build again.

The jkv and Chinese packs draw Korean, Japanese and Chinese characters
with pixel fonts (Fusion Pixel Font 10 / 12 px and GNU Unifont 16 px,
all SIL OFL 1.1) in that language's glyph style, scaled by whole
numbers to the editor's font sizes. The jkv pack's font is the Japanese
and Korean sets merged at build time. The generated fonts and dictionaries are
committed; the scripts that make them and their sources are listed in
[`AGENTS.md`](AGENTS.md) ("Language packs").

## Feature packs

A feature pack is an optional feature that the released images (the
[web flasher](https://flasher.draftling.art/)) leave out. To have one,
build the firmware yourself with the `--feature-pack` option (or the
`DRAFTLING_FEATURE_PACKS` environment variable), a comma-separated
list of feature packs:

| Feature pack | What it adds |
|--------------|--------------|
| `neo` | NEO projects: libraries of Hugh Howey's NEO writing app, synced with Git ([docs/neo-projects.md](docs/neo-projects.md)). Not in the web flasher's images because setting up the synchronisation needs a good knowledge of Git |

```bash
cd firmware
idf.py --preset waveshare_rlcd42 --feature-pack neo build
idf.py --preset waveshare_rlcd42 --feature-pack neo -p /dev/ttyACM0 flash

# together with a language pack
idf.py --preset waveshare_rlcd42 --lang-pack jkv --feature-pack neo build

# the same, with environment variables
export IDF_PRESET=waveshare_rlcd42 DRAFTLING_FEATURE_PACKS=neo
idf.py build
```

Like `--lang-pack`, the option selects the build directory, so give it
for every command, `flash` and `monitor` included:
`build/<variant>/<board>`, where `<variant>` is the language pack
(unless `default`) and the feature packs joined with `+` -- e.g.
`build/neo/waveshare_rlcd42` or `build/jkv+neo/waveshare_rlcd42`. It
appends `sdkconfig.defaults.feature_<name>` to the preset's defaults.
Turn feature packs on with the option, not in `idf.py menuconfig`
(**DRAFTLING Editor -> DRAFTLING Feature Packs**): the build stops
with a "Feature pack mismatch" error when the `sdkconfig` does not
match the feature packs asked for.

"Update firmware over WiFi" and "Update firmware from SD card" with an
image from the web flasher install a release without feature packs.

The Linux program and the web client take the same list in the
`FEATURES` make variable: `make FEATURES=neo` (see
[linux/README.md](linux/README.md)).

## Menuconfig Options

Run `idf.py menuconfig` (supplying the preset name either on the
command line or iin a variable) to open the interactive configuration
UI. Draftling adds three custom menus described below (**DRAFTLING
Configuration**, **DRAFTLING Language Pack and Keyboard Layouts** and
**DRAFTLING Editor**, which holds the **DRAFTLING Feature Packs**
submenu; set those with `--feature-pack`, see above). All other options (Bluetooth, LVGL fonts, etc.) use the
ESP-IDF defaults from `sdkconfig.defaults` and normally do not need to
be changed.

### DRAFTLING Configuration

Found at the top-level **DRAFTLING Configuration** menu.

| Option | Type | Default | Description |
|--------|------|---------|-------------|
| **Hardware Model** | choice | M5Stack PaperS3 | Select the target board. Display resolution, driver, pin map, touch controller and the deep-sleep wake source are derived automatically. See the [Supported hardware](#supported-hardware) section for all thirteen options. |
| **Display rotation angle** | choice | 0 degrees | Rotate the display by 0, 90, 180, or 270 degrees. |
| **E-paper full-refresh interval** | int | 30 | E-paper boards only: number of partial refreshes between full refreshes. |
| **Enable touchscreen input** | bool | y on PaperS3 and JC3248W535, n otherwise | Enable the I2C touch driver and LVGL pointer input device. |
| **Standby: wake from deep sleep on touchscreen tap** | bool | y on JC3248W535, n otherwise | Arm EXT0 on the touch INT line so any tap wakes the device. |

Backlight brightness on color-LCD boards is not a menuconfig option:
it is set at runtime from F1 -> Settings -> Display -> Backlight (or the
Ctrl+B shortcut) and persisted in NVS (default 50%). The backend
drives the BL GPIO with an LEDC PWM signal (~5 kHz, 10-bit). 0% =
off, 100% = full brightness.

The LilyGO T5 E-Paper S3 Pro / Pro Lite carry a controllable white
front-light (GPIO 11) which uses the same Settings entry / Ctrl+B
shortcut. Because the e-paper panel is reflective and remains
readable without any illumination, the cycle on these boards also
includes a 0 % step that fully turns the front-light off.

**Note about e-paper boards (M5Stack PaperS3, LilyGO T5 E-Paper S3
Pro / Pro Lite):** the epdiy-based driver uses the single-pulse
`EPD_MODE_FAST` waveform for partial refreshes (one visible flash,
~80-150 ms per update). A full refresh (3-5 s) is performed
automatically every `DRAFTLING_EPD_FULL_REFRESH_INTERVAL` partials
(default 30) to clear residual ghosting; tune the interval in
`idf.py menuconfig`.


## Project Structure

All paths below are relative to `firmware/`:

```
main/               Application entry point, pin definitions, Kconfig
  boards/           Per-board pin definitions (one .h file per board)
components/
  battery/           Battery monitor: ADC + smoothing, or BQ27220
                     fuel gauge over I2C (T5 E-Paper S3 Pro / Lite)
  ble_keyboard/      BLE HID keyboard host (Bluedroid)
  display/           Display backends (RLCD SPI, epdiy e-paper for
                     PaperS3 + LilyGO T5, AXS15231B QSPI,
                     MIPI-DSI for Tab5, RGB565 parallel for Sunton and
                     Waveshare Touch-LCD-7,
                     ILI9341/ST7796 SPI for Freenove FNK0104,
                     ST7789 over PARLIO for NiceMCU C5) and
                     LVGL v9 port
  editor/            Gap-buffer editor, Markdown parser, LVGL UI, menu
  fonts/             Custom LVGL fonts (Latin, Latin-1 Supplement, Cyrillic)
  git_sync/          Native Git client (smart HTTP) with local
                     commit history on the SD card
  io_expander/       CH422G I2C IO-expander driver (Waveshare Touch-LCD-7)
  kb_layout/         Keyboard layout translation (US/UA/DE/FR)
  sd_card/           SD card (SDMMC or SPI) file operations
  standby/           Deep-sleep / standby timer manager
  touchscreen/       I2C touch driver (AXS5106L, GT911, FT6336U) + LVGL pointer indev
  wifi_manager/      WiFi STA connection manager
```
