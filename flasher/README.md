# Draftling Web Flasher

A static, dependency-free web page that flashes prebuilt Draftling
firmware onto supported boards directly from the browser, using the
[Web Serial API](https://developer.mozilla.org/en-US/docs/Web/API/Web_Serial_API)
and [esptool-js](https://github.com/espressif/esptool-js). It is served
at https://flasher.draftling.art/ from the project's own server
(`/opt/flasher.draftling.art/www` there), deployed with `deploy.sh`.
It was a GitHub Pages site (github.com/clackups/draftling-flasher)
until then.

The binaries (`firmware/`) are not in git (`.gitignore`): they are
kept in this folder of the checkout the releases are made from, and
`deploy.sh` copies them to the server with the rest of the site.

## Layout

- `index.html`, `style.css`, `app.js` -- the flasher UI and logic.
  `index.html` loads `app.js?v=<date>`: browsers may keep files for a
  while, and a new `index.html` with a cached older `app.js` can break
  the page (the board list stays empty), so change the query whenever
  `app.js` changes.
- `linux.html` -- the Linux program (`linux/`): a static page (no
  JavaScript) with download links and install instructions for the
  Debian packages (`linux/build-debs.sh`, built in an Ubuntu 22.04
  container, `firmware/<tag>/draftling_<version>_<arch>.deb`) and the
  Flatpak bundles (`linux/build-flatpaks.sh`,
  `firmware/<tag>/draftling_<version>_<arch>.flatpak`, x86_64 and
  aarch64). The two kinds have their own versions; the page names
  each. `index.html` links to it from the header.
- `git-sync.html` -- a redirect to the Git sync setup guide, which
  lives on the project homepage (https://draftling.art/git-sync.html,
  `web/git-sync.html`). Kept so old links keep working.
- `app.js` imports `esptool-js`'s prebuilt `bundle.js` from
  [jsdelivr](https://www.jsdelivr.com/), and `spark-md5` from
  [esm.sh](https://esm.sh), as ES modules; there is no build step.

  `esptool-js` must be loaded via its `bundle.js`, not a generic ESM
  CDN (e.g. `esm.sh/esptool-js`): the library selects its stub-flasher
  payload for the connected chip via a runtime `import()` of one of
  several JSON files, and on-the-fly ESM repackagers can corrupt or
  mis-resolve that dynamic JSON import, breaking the base64 decode with
  an `atob` error as soon as flashing starts. `bundle.js` is built with
  `inlineDynamicImports`, so every chip's stub data is embedded as a
  plain JS object at publish time and no runtime JSON loading happens
  at all.
- `manifest.json` -- the list of supported boards. Each board has one
  or more `releases` (newest first), and each release carries its own
  flash parameters (chip family, flash mode/freq/size) and the
  firmware files/offsets to write for that board at that version. A
  board's releases don't need to line up with any other board's --
  each is added independently as its firmware gets built. In the UI,
  picking a board populates a second dropdown with that board's
  `releases` (defaulting to the first / newest entry). The firmware's
  "Update firmware over WiFi" reads the first release of each board
  (`docs/firmware-update.md`).

  A release may also have a `label` (shown in the version dropdown
  instead of its `tag`) and a `description` (shown under it). The
  M5Stack Tab5 uses them for its second release, the C6 radio upgrade
  tool (`firmware/c6-upgrade-<esp-hosted version>/`), whose version is
  the esp-hosted version it installs, not a Draftling tag.

  A release's `parts` are its image for the default language pack. A
  release can also carry a `languagePacks` array with images built with
  other packs (`idf.py --preset <board> --lang-pack <pack> build`, see
  "Language packs" in BUILDING.md):

  ```json
  "languagePacks": [
    { "id": "jkv", "name": "Japanese, Korean, Vietnamese (...)",
      "description": "...",
      "parts": [ ...same layout as the release's own parts... ] }
  ]
  ```

  When a release has language packs, a third dropdown ("Language
  pack") lists "Default" plus every entry, and the chosen entry's
  `parts` are flashed; flash mode / frequency / size still come from
  the release. Otherwise the dropdown stays hidden. Pack images are
  named `draftling-<board>-<pack>[-bootloader|-partition-table].bin`.
- `firmware/<tag>/draftling-<board>[-bootloader|-partition-table|-otadata].bin`
  -- the images of each board, grouped by the release tag (or one-off
  build) they were built from, and the Linux packages. Served
  same-origin so the browser can `fetch()` them.
- `deploy.sh` -- the deployment (below); not served.

## Updating firmware

1. Build the firmware for each board (`firmware/build_release.sh`, see
   "Publishing a Release" in AGENTS.md).
2. Create `firmware/<new-tag>/` and copy in, per board:
   `draftling-<board>-bootloader.bin` (from `bootloader/bootloader.bin`),
   `draftling-<board>-partition-table.bin` (from
   `partition_table/partition-table.bin`), `draftling-<board>.bin`
   (from `draftling.bin`) and, for dual-OTA boards,
   `draftling-<board>-otadata.bin` (from `ota_data_initial.bin`).
3. For each board in the release, put a new entry first in its
   `releases` array in `manifest.json`, with its `tag`, flash
   mode/freq/size and `parts` pointing at `firmware/<new-tag>/...`
   (offsets from the build's `flasher_args.json`). The older entries
   stay.
4. When the Linux packages change, copy them to `firmware/<new-tag>/`
   and update the links, file names and versions in `linux.html`.
5. Commit the site files (a normal commit; the history is never
   rewritten) and deploy: `flasher/deploy.sh <ssh destination>`.

Old versions are removed only on explicit request: then delete their
entries and files and deploy with `flasher/deploy.sh --prune <ssh
destination>`.

## Deployment

`deploy.sh` copies the live site on the server
(`/opt/flasher.draftling.art/www`) to `www.new-<time>` with hard
links, sends the new and changed files of this folder into the copy
without removing anything (images this checkout lacks stay on the
server; `--prune` removes them), checks that every file
`manifest.json` and `linux.html` point to is there -- otherwise it
stops and the live site stays as it was -- and renames the copy to
`www`. The site it replaces is kept as `www.prev`; to go back, run
`mv www www.bad && mv www.prev www` on the server.

## Adding a board

Add an entry to `manifest.json` with the board's chip family and a
`releases` array with one entry (tag, flash mode/frequency/size, and
its binaries under `firmware/<tag>/`, named `draftling-<id>*.bin` as
above). No changes to `app.js` are needed.
