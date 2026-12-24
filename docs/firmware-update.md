# Updating the firmware from the SD card or over WiFi

On the MicroJournal Rev.7, whose USB-C port is hard to reach inside
the enclosure, Draftling can install a new firmware image without a
USB cable: from the SD card, or downloaded from the web flasher over
WiFi. The menu items are F1 -> System & Storage -> "Update firmware
from SD card..." and "Update firmware over WiFi...".

The Zerowriter Ink offers the same two items. Its flash holds one
copy of Draftling only, so the new image goes through the SD card and
a small updater program: see [docs/zerowriter.md](zerowriter.md),
"Updating Draftling". Everything below applies to it too, except that
the image is saved on the card first (about 3 MB free needed) and the
device restarts twice; a failed update is reported after the next
start instead of rolling back.

The Seeed reTerminal Sticky and the Xteink X4 Pro / X4 Classic also
have two app slots, but they keep the second one for another firmware
(Crosspoint, side by side with Draftling), which an update would
overwrite. They are updated over USB with the web flasher.

## Before the first update

The MicroJournal Rev.7 got its two app slots in the same release as
this feature. Flash that release (or a later one) over USB once, from
https://flasher.draftling.art/. Every update after that can come from
the SD card or over WiFi.

## Over WiFi

1. Charge the battery or connect the device to power (as below, the
   update refuses to start below 20 % unless the device is charging).
2. F1 -> System & Storage -> "Update firmware over WiFi...". WiFi is
   connected first if it is off (a network from `wifi.cfg` or the
   one chosen in F1 -> Connectivity -> WiFi).
3. The device asks https://flasher.draftling.art/ for the newest
   release of your board in your language pack and shows its version
   next to the one running now (or that it is installed already). Esc
   gives up while it asks.
4. Choose "Install and restart". Every open document is saved (with
   unsaved changes it asks first, unless auto-save is on), the
   image is downloaded straight into the spare app slot while a
   progress message is shown, and the device restarts.

The image is checked as from the SD card (below) before anything is
written, and the download is checked again as a whole before the
device switches to it. A broken-off download leaves the current
firmware in place.

## From the SD card

1. Download the image of your device, `draftling-<board>.bin`, from
   the web flasher's `firmware/` folder (for example
   `draftling-microjournal_rev7.bin`). Only the main image is needed,
   not the `-bootloader`, `-partition-table` or `-otadata` files.
2. Copy it to the top folder of the SD card (next to `wifi.cfg` and the
   project folders). Do not rename the file to something that does not
   start with `draftling` and end with `.bin`.
3. Charge the battery or connect the device to power: the update
   refuses to start below 20 % unless the device is charging.
4. F1 -> System & Storage -> "Update firmware from SD card...". The
   header shows the version on the card, its language pack and the
   version running now. Choose "Install and restart".
5. Every open document is saved (with unsaved changes it asks first,
   unless auto-save is on), and the image is written while a
   progress message is shown (about a minute). Do not remove the card
   or switch the device off. The device then restarts with the new
   firmware.

The image file is renamed to `draftling-<board>.bin.done`, so it is
not installed again; delete it when you like.

## What is checked

- The file must be a Draftling image for this board: an image for
  another board, even a similar one (the LilyGO T5 4.7" image on a
  MicroJournal Rev.7, which would leave the keyboard dead), is refused.
  Images of releases before this feature are refused too, since they do
  not say which board they are for.
- Any language pack of the same board is accepted; the new pack starts
  with its own keyboard-layout settings.
- The image's checksum is verified before the device switches to it.
  A damaged file leaves the current firmware in place.

## If the new firmware does not start

The new firmware runs on probation until the editor has started. If
it crashes or resets before that, the device goes back to the previous
firmware by itself, and after the next start the file browser says
that the update was rolled back. If even the previous firmware does
not start, flash the device over USB as usual.

Downgrades work the same way: copy an older image (one that has this
feature) and install it.
