# Draftling factory reset (ESP32-S3)

A small firmware image that erases every Draftling setting on an
ESP32-S3 board: the editor's settings, active keyboard layouts,
display options (orientation, margins, display type, refresh method),
WiFi networks saved on the device, paired Bluetooth keyboards and the
web file server password. They all live in the NVS partition at flash
offset 0x9000.

Use it when a setting keeps Draftling from starting or from showing
anything usable -- for example a wrong display type -- so that F1 ->
Settings -> System -> Factory reset cannot be reached.

Documents are not touched: neither the MicroSD card nor a "storage"
partition in the internal flash (it is above the image, at 0x110000 or
higher). `wifi.cfg` on the card stays, too.

## What it does

At start it erases 0x9000 .. 0xEFFF -- the NVS partition of every
Draftling partition table -- and checks that the range reads back
blank. The result is then printed every 5 seconds on the serial
console, on the UART and on the native USB port:

    I (...) factory_reset: Done: all Draftling settings are erased. Flash Draftling again.

The image replaces the Draftling app, so flash Draftling again
afterwards; it then starts as on a new device.

On boards whose NVS partition is 16 KB (Seeed reTerminal Sticky,
Xteink X4 Pro / X4 Classic) the range also covers `otadata`, so the
bootloader starts from the first app slot again. A Draftling flash
writes `otadata` anew anyway.

## Build and flash

ESP-IDF v6.1 or later:

    cd misc/s3_factory_reset
    idf.py build
    idf.py -p /dev/ttyACM0 flash monitor

The image is built for a 4 MB flash, so it runs on every ESP32-S3
board. To flash the built files with esptool or a web flasher:

| File | Offset |
|------|--------|
| `build/bootloader/bootloader.bin` | `0x0` |
| `build/partition_table/partition-table.bin` | `0x8000` |
| `build/s3_factory_reset.bin` | `0x10000` |

Without this image, `esptool erase-region 0x9000 0x6000` does the same.
