# NEO projects

Draftling can work on a library of [NEO](https://github.com/hughhowey/neo),
Hugh Howey's writing app, kept in a Git repository: the books, chapters
and darlings NEO wrote on your computer show up on the device the way NEO
shows them, and what you write on the device goes back to NEO through
the same repository.

NEO projects are a **feature pack**: the firmware images of the
[web flasher](https://flasher.draftling.art/) do not have them, because
setting up the synchronisation takes a good knowledge of Git -- a
repository both NEO and the device sync with, its access token in
`git.cfg`, and how to sort out the conflict copies when both sides
changed a file. Build
the firmware yourself with the `neo` feature pack (see
[BUILDING.md](../BUILDING.md), "Feature packs"):

```bash
cd firmware
idf.py --preset <board> --feature-pack neo build
idf.py --preset <board> --feature-pack neo -p <port> flash
```

The Linux program and the web client: `make FEATURES=neo` in `linux/`
or `web_client/`.

Firmware without the feature pack does not offer NEO projects. A NEO
project made by a build with it shows only "(a NEO library -- needs
the NEO feature pack)" there, takes no documents, and its Git sync
still carries the whole library. A firmware update from the web
flasher (over WiFi or from the SD card) installs a release without
the feature pack.

## Making a NEO project

1. In the list of projects, press **N**, type the project's name and
   press Enter.
2. Pick **Hugh Howey's NEO library** as the type (the other type,
   **Draftling project**, is the usual folder of Markdown, Fountain and
   text documents).
3. Put the repository's `git.cfg` into the project folder -- with
   F1 -> Sync -> "Connect a Draftbox repository...", over USB, the web
   file server or "Sync via browser". It is the same file as for any
   project ([Git synchronisation](git-sync.md)), pointing at the
   repository NEO syncs its library to.
4. Press **Ctrl+G**. The first sync brings the library in.

Until the library is there (a `library.json` in the project folder), the
project offers nothing to create: NEO makes the library, the device
works in it.

The project type is kept on the device only (in the hidden
`.project.meta` of the project folder): on another Draftling, make the
project as a NEO project too.

## The library on the device

- **Library**: the shelves of `library.json` with their books, as NEO
  lists them. Books in the library folder that are on no shelf are
  listed under "Not on a shelf". **Enter** opens a book, **N** makes a
  new book on the shelf of the selected row (NEO's way: `book.json`,
  an empty chapter folder, notes, outline, darlings and stickies files,
  and the book at the end of the shelf).
- **Book**: "Darlings (N)", then the book's chapters, named as NEO names
  them -- "Chapter 3 - The Storm", "Part II", "Prologue", ... -- with
  the chapters under a part set in. **Enter** opens a chapter in the
  editor.
  - **N**: a new chapter, part, prologue, epilogue, unnumbered chapter,
    dedication, ... after the selected one.
  - **K**: change the selected entry's kind.
  - **F2** (or Alt+R): the chapter's title (empty: none).
  - **S**: a new section -- a section break at the end of the chapter,
    which then opens with the cursor after it.
- **Darlings**: passages moved out of the book. **Enter** puts the
  selected one back where it was cut, found by the text around the cut
  as NEO does, or at the end of its chapter when that text is gone.
  **Del** deletes it for good (it asks first).
- **Esc** or Backspace goes back: Darlings -> book -> library -> the
  list of projects.

Books and chapters are not deleted or reordered on the device: do that
in NEO.

## Writing a chapter

A chapter is shown as text, one paragraph per line, with NEO's styling
applied the way Draftling shows Markdown. On the line with the cursor
the markers show:

| You type | NEO stores |
|----------|------------|
| an empty line | an empty paragraph |
| `***` alone on a line | a section break |
| `*italic*` | italic |
| `**bold**` | bold |
| `_underline_` | underline |
| `~~struck~~` | strikethrough |
| `\` at the end of a line | a line break inside the paragraph |
| `\*` `\_` `\~` `\{` `\\` | the character itself |
| `{^text}` | a footnote |
| `{!s-...}` | a placeholder flag (a sticky note's place) |
| `{<tag>}`, `{&name;}`, `{class="..."}` at the start, `{=html}` lines | other markup NEO wrote, kept as it is |

### NEO's gestures

The keys work as in NEO:

- **Enter** starts a new paragraph. **Enter twice** makes a section
  break: Enter on an empty paragraph under the text turns it into
  `***`, and so does the second of two Enters in the middle of the text
  (the break goes above the words the first Enter moved down).
  **Enter a third time**, right under a section break, starts a new
  chapter there: the text from the cursor on moves to a new chapter
  after this one, the break goes, both chapters are saved and the new
  one opens. Section breaks and new chapters are made only in story
  chapters (chapter, unnumbered, prologue, epilogue); on the other pages
  (a dedication, a part, the copyright) Enter is only a new paragraph.
  Enter on a `***` line does nothing.
- **Shift+Enter** starts a flush paragraph (set without an indent,
  NEO's `class="flush"`); at the start of a paragraph, or in an empty
  one, it makes that paragraph flush. In a flush or poetry paragraph it
  starts another one like it, and Enter steps back into prose (in an
  empty one: it becomes an ordinary paragraph).
- **Backspace** or **Delete** on a section break, or next to one,
  removes the whole break. Backspace at the start of a flush or poetry
  paragraph makes it prose.
- As you type: `--` becomes a dash (an em dash; in German `--` an en
  dash and `---` an em dash), `...` an ellipsis, `"` and `'` the
  quotation marks of the book's language (NEO's "spellcheck language"
  in `library.json`, English when none is set; a book already written
  in guillemets keeps them), a hyphen standing alone a dialogue dash,
  and in French a narrow space goes before `; : ! ?`. The first letter
  of a sentence becomes a capital, and in English a lone "i" an "I"
  (not in poetry paragraphs). Where the device's fonts lack the
  character, the key is typed as it is.
- **Ctrl+B**, **Ctrl+I**, **Ctrl+U** and **Ctrl+Shift+S** make the
  selection bold, italic, underlined or struck through, or take the
  style away when all of it has it already. Without a selection they
  style the word at the cursor; elsewhere they put in a pair of markers
  to type into, and pressed again at its end they step out of it. In a
  NEO chapter Ctrl+B is bold, so change the backlight in F1 -> Settings
  -> Display there.
- **Ctrl+Shift+N** puts a footnote at the cursor (`{^}`, the cursor
  inside it).
- **Ctrl+Alt+Down** / **Ctrl+Alt+Up**, or **Ctrl+PgDn** / **Ctrl+PgUp**,
  go to the next / previous chapter of the book, saving this one first.
  (In other documents Ctrl+PgUp / PgDn go to the start / end of the
  text.)

Undo (Ctrl+Z) takes back a section break, a removed break or a typing
aid like any other edit. A new chapter made with the third Enter stays:
Backspace does not join two chapters as it does in NEO, and a chapter is
not deleted on the device; join or delete chapters in NEO.

**Ctrl+S** saves the chapter under its own file name (NEO's
`book.json` names the file). **Ctrl+Shift+D** moves the selection to
the book's Darlings, as NEO's "Move to Darlings" does: the passage, its
styling and the text around it are written to `darlings.json`, then the
chapter is saved without it.

The file is converted when the chapter is opened and written back only
when it is saved, so a chapter you only read stays byte for byte what
NEO wrote. Saved chapters use NEO's own tags (`<i>`, `<b>`, `<u>`,
`<s>`).

## Git sync of a NEO project

A NEO project syncs every file of the library -- the books, their
chapters, `book.json`, `darlings.json`, `library.json`, covers, sticky
notes, and so on -- in every folder, except `git.cfg` and names starting
with a dot (the device's own `.git` and `.meta` files).

When the device and the server both changed one file since the last
sync, the device keeps **the server's version** under the file's name
and saves its own next to it as `<name>.draftling-conflict.<ext>`
(`ch-....draftling-conflict.html` for a chapter). Opening the book then
lists such a chapter copy after the chapter it copies, as "Chapter 3 -
The Storm (Draftling conflict copy)", an unnumbered entry, so you can
read both and keep what you want. JSON files (`book.json`,
`darlings.json`, `library.json`) are not merged line by line either:
the server's wins, and the device's copy is kept next to it. A file
deleted on one side and changed on the other is kept, changed.

A chapter file that a sync brought in but `book.json` does not list (a
chapter added on another computer whose `book.json` change lost to
yours, say) is added at the end of the book the next time the book is
opened, unless `book.json` names it as removed.

## Limits

- NEO's text is shown with the fonts the device's language pack has;
  the typing aids leave out characters those fonts lack.
- NEO's language for the typing aids comes from `library.json`; NEO
  itself falls back to the language of its own menus, which the device
  does not know (it uses English).
- Not done on the device: Tab as em spaces, Ctrl+Z giving back the
  characters a typing aid changed (here it undoes the typing), joining
  or deleting chapters with Backspace, poetry paragraphs made with
  Ctrl+Shift+Enter.
- Notes, the outline, sticky notes, cards, covers and book settings are
  kept and synced, but not shown or edited on the device.
- The device does not write NEO's `.bak` backups.
