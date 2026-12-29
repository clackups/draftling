# Draftling SD card updater

A small program that installs firmware from the SD card, for boards
whose flash has room for one copy of Draftling only (so far the
Zerowriter Ink, 4 MB). It lives in a flash slot of its own
(`updater` in `firmware/partitions_zerowriter_ink.csv`).

You do not flash or build it yourself: the Draftling build of such a
board builds it (`firmware/components/fw_update/CMakeLists.txt`) and
puts it inside the Draftling image, and Draftling writes it into its
slot before the first update that needs it.

## What it does

Draftling checks an update, keeps it on the SD card, writes the file
`.fwupdate/stage` there and restarts into the updater. The updater:

1. switches on and mounts the SD card;
2. reads `.fwupdate/stage`: `app <path>` (a Draftling image) or
   `stock <path>` (the device maker's original firmware);
3. checks the image again (an application for this chip that fits,
   with an intact SHA-256) before anything is erased;
4. `app`: writes it into Draftling's slot and starts it;
   `stock`: writes the maker's firmware into the maker's own second app
   slot, erases the maker's data areas and writes the maker's otadata
   and, last, the maker's partition table; the maker's firmware starts
   next.

Until it has finished, the bootloader keeps starting the updater, so a
power cut only makes it start again. When a check fails before
anything was erased, it records why for Draftling (NVS namespace
`fwupdate`, key `fail`) and starts Draftling, which tells the user.
Without a stage file it starts Draftling at once.

It has no display code: the e-paper screen keeps Draftling's last
message while it works.

## A new board

- `sdkconfig.defaults.<board>` (the Draftling preset name): target,
  flash, `CONFIG_SDUP_BOARD_<BOARD>=y` and the partition table of the
  Draftling build.
- The board choice in `main/Kconfig.projbuild` and `main/boards/<board>.h`
  (SD card pins and power, the maker's layout), included in
  `main/sd_updater.c`.
- For the maker's firmware: `main/boards/<board>_stock.csv`, selected in
  `main/CMakeLists.txt`.
- In the Draftling firmware: `DRAFTLING_FW_UPDATE_STAGED` (and
  `DRAFTLING_FW_STOCK_*`) for the board in `main/Kconfig.projbuild`, a
  partition table with the updater's slot inside the maker's first app
  slot.

To build it alone for a look at its size:

```
idf.py -B /tmp/sdup -DSDUP_BOARD=zerowriter_ink -DSDKCONFIG=/tmp/sdup/sdkconfig build
```
