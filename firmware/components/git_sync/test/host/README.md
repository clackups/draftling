# Git sync host test

`run.sh` compiles the device's Git client (`git_sync.cpp`, `git_*.c`,
`draftbox.c`) for the host, with small stand-ins for the ESP-IDF APIs
in `stub/` and `support.cpp`:

- the SD card is a folder on disk,
- `esp_http_client` runs `git http-backend` as a CGI, so every request
  reaches a real bare repository,
- the sync task runs synchronously.

`test.cpp` includes `git_sync.cpp` and drives whole syncs, checking the
files on the "card" and in the repository afterwards:

1. first sync of a project that already has documents, against a
   repository with documents, an image, a sub-folder and `.gitignore`
   (nothing lost on either side; files on both sides are merged),
2. later edits keep the repository's non-document files,
3. server-side changes are integrated and checked out,
4. a `git.cfg` committed to the repository does not reach the card,
5. first sync of an empty project, 6. into an empty repository,
7. 200 files, 8. more than 32 refs on the server,
9. invalid branch names are refused,
10. a rebase of 70 unpushed local commits,
11. documents the card cannot hold (a FAT-invalid name, a symlink) are
    skipped and kept as they are on the server,
12. an edited document keeps its file mode,
13. a mode change on the server survives a local edit of the file,
14. a rebase range whose base is off the first-parent path is refused,
15. a full-tree project (a NEO library): files in sub-folders, hidden
    names and a committed git.cfg left alone, deletions of files and
    folders on the server, a file changed on both sides kept as a
    `.draftling-conflict` copy, and the file / project status of
    files in sub-folders.

Run it after changing anything under `components/git_sync/`:

```bash
./run.sh
```

It needs gcc / g++, OpenSSL's libcrypto, git and (on the first run)
curl to fetch miniz 1.14, the zlib implementation in the ESP32 ROM.
The build uses AddressSanitizer and UBSan.
