# Git synchronisation

Draftling ships a small but real Git client. It keeps a genuine commit
history on the SD card and exchanges objects with a remote server over
the **smart HTTP protocol**
([gitprotocol-http](https://www.kernel.org/pub/software/scm/git/docs/gitprotocol-http.html)):
`GET .../info/refs?service=git-upload-pack`, `POST .../git-upload-pack`
and `POST .../git-receive-pack`, with pkt-line framing and packfile v2
transfer. There is no dependency on any host-specific REST API, so any
standard Git HTTP host works (GitHub, Gitea, Forgejo, GitLab, cgit with
smart HTTP, a bare repo behind `git http-backend`, ...).

The device is IPv4/IPv6 dual-stack: if the WiFi network hands out a
global IPv6 address (RA/SLAAC, not just the automatic link-local one),
every request to the Git server tries its `AAAA` record first and
transparently falls back to `A` (IPv4) if the host has none. A "6"
badge over the WiFi status icon indicates that a global IPv6 address is
active.

## What lives on the SD card

Every project folder is synced on its own, with its own configuration,
history and repository:

```
/sdcard/
  wifi.cfg            device-wide WiFi settings (never synced)
  MyDrafts/           a project
    git.cfg           this project's Git settings
    note1.md          working tree (the files you edit)
    note2.md
    .git/             real Git repository
      HEAD
      refs/heads/<branch>
      refs/remotes/origin/<branch>
      objects/xx/...   loose, zlib-compressed objects
      tmp/             transient fetch.pack / push.pack
  Screenplay/         another project, maybe another repository
    git.cfg
    ...
```

Ctrl+G (or F1 -> Sync -> Synchronize) syncs the current project,
connecting WiFi first when it is down: the project of
the document being edited, or the one shown or selected in the file
browser. A project without `git.cfg` is not synced. Only one sync runs
at a time. A WiFi connection the sync brought up is switched off again
when the sync ends (or is cancelled); one you connected yourself, or
used meanwhile for something else (Ctrl+W, the WiFi menu, Draftbox,
a firmware update, the web file server), stays on.

When a document of the project that is open in the editor (in either
pane of a split) has unsaved changes, the sync does not start on its
own: a dialog offers **Save and sync** (or **Save both and sync**) and
**Cancel (do not sync)**. The sync reads the files on the card and
writes back what it pulls, so text that is only in memory would not be
synced. Untitled documents and documents of other projects are not
part of the sync and are not asked about. A document edited while the
sync runs keeps its text and is not reloaded afterwards; the summary
says so.

A card from before projects existed (documents, `git.cfg` and `.git`
in the root) is converted at boot: the device asks for a project name
and moves all of them into that project, so its history and
remote-tracking state carry over. Documents you chose to keep outside
projects (I in that dialog, or F1 -> System & Storage -> "Files
outside projects...") and `My Clippings.txt` stay in the root.

The object store uses standard loose objects (`<type> <size>\0<payload>`
deflated with zlib), so the `.git` directory can be copied onto a
computer and inspected with the real `git` if needed. zlib is provided
by the miniz implementation in the ESP32 ROM; SHA-1 by Mbed TLS / PSA
Crypto; TLS + HTTP by `esp_http_client` / `esp-tls`.

## What one sync does

Triggered by `Ctrl+G`, by the F1 -> Sync -> Synchronize menu entry, or automatically
before deep sleep. The sync task runs these steps in order:

1. **Advertise** -- contact the remote and read its branch tip.
2. **Clone** -- on the very first sync, if the remote branch exists its
   full history is fetched and checked out. (History is fetched in
   full; there is no shallow clone.)
3. **Commit** -- for a regular project, the current `*.md`, `*.fountain`
   and `*.txt` files in its top-level directory are written as a tree and
   committed on top of the local branch tip. For the project named
   `NEO Library`, the complete visible directory tree is committed,
   including nested book folders and their HTML/JSON files. The library's
   local `git.cfg` is never committed. If nothing changed, no commit is
   made.
4. **Fetch** -- if the remote tip is not already in local history, the
   missing commits are fetched (sending `have` lines for the local
   commits so the server can send a minimal packfile).
5. **Integrate**
   - *remote unchanged* -> nothing to do;
   - *local unchanged* -> **fast-forward** to the remote tip;
   - *both advanced* -> **rebase**: each local commit is replayed on top
     of the remote tip through a three-way merge.
6. **Merge & conflicts** -- the three-way merge is done per file:
   - a file changed on only one side is taken from that side;
   - a file changed identically on both sides is taken as-is;
   - a file changed on both sides gets a **diff3 line merge**. Cleanly
     separable edits are merged silently. Overlapping edits are written
     into the file with conflict markers

     ```
     <<<<<<< ours (remote)
     ...the remote version...
     =======
     ...your local version...
     >>>>>>> theirs (local)
     ```

     and the commit is still created -- conflicts are **committed as-is**,
     never lost. The commit message gets a `[draftling] N conflict(s)`
     note. Resolve them by editing the file and syncing again.
   - a delete/modify clash keeps the surviving content and marks a
     conflict.
7. **Checkout** -- the merged tree is written back to the SD card.
   The editor reloads the open buffer and the file browser refreshes so
   you immediately see the merged result.
8. **Push** -- the new commits are packed and pushed to the remote with
   `git-receive-pack`. The push is a plain fast-forward update of
   `refs/heads/<branch>`; if the remote moved again while the sync was
   running, the push is refused and you are asked to sync once more.

## Configuration (`/sdcard/<project>/git.cfg`)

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
| `repo_url` | yes | Repository URL, `.git` suffix optional. |
| `token` | yes | HTTP Basic password / access token. |
| `branch` | no | Branch to sync (default `main`). |
| `path` | no | Map the working tree onto this sub-directory of the repo. Intermediate trees are created/preserved; the rest of the repo is left untouched. |
| `username` | no | HTTP Basic username (default `x-access-token`). |
| `author_name`, `author_email` | no | Identity written into commits (default `Draftling <draftling@localhost>`). |

Wall-clock time for commit timestamps is taken from a best-effort SNTP
query on the first sync after boot; if that fails, timestamps are
floored at 2025-01-01. Git orders history by the commit graph, not by
timestamp, so an inaccurate clock does not corrupt anything.

## Deleting files

The file browser's `Del` / `Alt+D` command only deletes a file whose
current content is already on the Git server: it must be identical to
the file's version in the last commit that a sync pushed to (or
fetched from) the server. A new file, or one edited since the last
successful sync, has to be synced first (`Ctrl+G`). The check is made
on the device, without contacting the server. The next sync then
commits the deletion, and the file stays available in the repository
history.

## File status

`Alt+I` in the editor or the file browser shows the file information
page. Its "Git sync" section compares the file with its version in the
last commit that a sync pushed to (or fetched from) the server, on the
device and without contacting the server: "same as on the server",
"not on the server yet", or "changed since last sync" with the number
of lines added and deleted. In the editor the comparison uses the
text being edited, unsaved changes included.

## Scope and limitations

This is deliberately a minimal client:

- **One branch**, no tags, no submodules, no signed commits.
- Regular Draftling projects keep the **flat set of `*.md`, `*.fountain`
  and `*.txt` files** in the project folder (non-recursive). The special
  `NEO Library` project instead syncs all visible files recursively,
  including NEO's HTML and JSON files; its `git.cfg` and hidden `.git`
  history remain local. Empty directories are not stored by Git.
- Deleting local files in the selected sync scope commits those deletions
  on the next sync -- that is correct Git behaviour, but worth knowing.
- The initial sync fetches full history; for a large repository that can
  be slow and use significant SD space.
- Merges work line by line on documents of any length. Only if the
  device runs out of memory while merging (very long documents edited
  all over on both sides) does a file become a single whole-file
  conflict block.
- A sync keeps its temporary data on the SD card (in the project's
  `.git/tmp` folder), so it needs some free space there: during the
  first sync, about twice the size of the downloaded history.
- Authentication is HTTP Basic only (token in `git.cfg`); SSH is not
  supported.
