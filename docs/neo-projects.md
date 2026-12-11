# NEO projects

Draftling can work on a library of [NEO](https://github.com/hughhowey/neo),
Hugh Howey's writing app, kept in a Git repository: the books, chapters
and darlings NEO wrote on your computer show up on the device the way NEO
shows them, and what you write on the device goes back to NEO through
the same repository.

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
| `\` at the end of a line (Shift+Enter) | a line break inside the paragraph |
| `\*` `\_` `\~` `\{` `\\` | the character itself |
| `{^text}` | a footnote |
| `{!s-...}` | a placeholder flag (a sticky note's place) |
| `{<tag>}`, `{&name;}`, `{class="..."}` at the start, `{=html}` lines | other markup NEO wrote, kept as it is |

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

- Typing curly quotes, dashes and other characters needs a font and a
  keyboard layout that has them; NEO's text is shown with the fonts the
  device's language pack has.
- Notes, the outline, sticky notes, cards, covers and book settings are
  kept and synced, but not shown or edited on the device.
- The device does not write NEO's `.bak` backups.
