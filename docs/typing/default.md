# Typing guide: default pack (European, Canadian and Brazilian layouts)

The default firmware has US-English plus 30 layouts: Ukrainian (UA),
German (DE), French (FR), Hebrew (HE), Swiss German (DE-CH), Swiss
French (FR-CH), Italian (IT), Portuguese (PT), Brazilian Portuguese
ABNT2 (BR), Spanish (ES), United
Kingdom (GB), Swedish / Finnish (SE/FI), Norwegian (NO), Danish (DK),
Polish (PL), Czech (CZ), Slovak (SK), Hungarian (HU), Romanian (RO),
Croatian / Slovenian (HR/SI), Turkish Q (TR), Canadian French
(FR-CA), Crimean Tatar Latin (CRH, CRH-B), US Colemak (CLM), US Dvorak (DV), French
BEPO (BEPO), the French standard AZERTY of 2019 (FR-AF), the French
AZERTY as on Linux (FR-LX) and Belgian AZERTY (BE). Each one matches
the standard Windows layout of its country (Crimean Tatar: Ave Team's layout;
Colemak, Dvorak, BEPO and AZERTY AFNOR: their standard layouts; FR-LX: the
Linux one), so use a keyboard with those keys printed on it.

## Getting started

1. F1 -> Settings -> Keyboard -> Active layouts. Tick your layouts with
   Enter (only US is on at first) and leave with Esc.
2. **Ctrl+L** or **Win+Space** switches to the next active layout. The
   title bar shows the current one (e.g. `[DE]`) when more than one is
   active.
3. Ctrl / Alt shortcuts follow the letters printed on your keyboard
   (Ctrl+Z is the key marked Z on a German keyboard). On Ukrainian and
   Hebrew they use the US key positions.

## Accents (dead keys)

The accent keys work as on a computer: press the accent, then the
letter.

| Keys | Result |
|------|--------|
| accent, then a letter | the accented letter (acute + e = e-acute) |
| accent, then Space | the accent on its own |
| accent twice | the accent on its own |
| accent, then a letter it does not go with | the accent, then the letter |

Czech, Slovak, Hungarian, Romanian and Croatian / Slovenian also
have the Windows AltGr accents on the number row: AltGr + `2`
caron, `3` circumflex, `4` breve, `5` ring, `6` ogonek, `8` dot above,
`9` acute, `0` double acute, each followed by the letter.

## Other keys

- **AltGr** (right Alt) types the third character printed on a key,
  e.g. the euro sign or `@` on many layouts. Use the left Alt for Alt
  shortcuts on these layouts.
- **Caps Lock** gives capital letters, including accented and Cyrillic
  ones; digits and symbols stay as they are. "CAPS" shows in the title
  bar while it is on. On Colemak the key is Backspace.
- The key left of Z on European keyboards works on all layouts. Where
  the layout has no character for it (US, Ukrainian, Hebrew, Polish,
  ...) it types `\` and, with Shift, `|`.
- **Hebrew** is written right to left; Left / Right move the cursor
  the way the arrows point. Caps Lock types Latin capitals, as on
  Windows.
- **Turkish**: the dotless i key counts as I for shortcuts.
- **Brazilian Portuguese** (BR, ABNT2): c-cedilla right of L, the
  acute / grave accent right of P, tilde / circumflex right of
  c-cedilla, the diaeresis on Shift + `6`. The extra key left of the
  right Shift types `/` and `?` (AltGr: the degree sign); AltGr + Q and
  W type them too, for keyboards without that key. AltGr + `[` and `]`
  give the ordinal indicators, AltGr + E the degree sign.
- **Crimean Tatar** (CRH, Ave Team's
  [Crimean Tatar Roman layout](https://keyboard.aveteam.org/en/crh-more)):
  QWERTY letters with the Ukrainian punctuation on the number row
  (Shift + `2` `"`, `3` No., `4` `;`, `6` `:`, `7` `?`, and `.` `,` on
  the `/` key). The Crimean Tatar letters have their own keys: g-breve
  and u-diaeresis on `[` `]`, s-cedilla and i on `;` `'`, o-diaeresis
  and c-cedilla on `,` `.`, a-circumflex left of `1`, n-tilde on `\`;
  the I key types the dotless i. AltGr + a, c, g, i, n, o, s, u also
  types the letter with its mark (AltGr + i gives i with a dot).
  AltGr + `-` en dash (with Shift: em dash), AltGr + `'` the right
  single quote, AltGr + `[` `]` `\` `/` the brackets, backslash and
  `<`. For the Romanian Crimean Tatar spelling, AltGr + Shift + `6` is
  a dead breve (dotless i -> i-breve), `7` a dead acute (a, i, o, u),
  `8` a dead comma below (s -> s-comma) and AltGr + Shift + the
  a-circumflex key a dead circumflex (dotless i -> i-circumflex).
  **CRH-B** is the same layout with the I key and the key right of
  s-cedilla swapped (I key: i, with Shift the dotted capital I; AltGr +
  i: the dotless i).
- **Colemak** (CLM) uses the [standard Colemak](https://colemak.com/)
  letter positions and US symbols. The QWERTY P key types semicolon
  and the semicolon key types O. The Caps Lock key is
  Backspace, as standard on Colemak.
  Shortcuts follow the letters. Ctrl+S uses the QWERTY D key and
  Ctrl+L uses the QWERTY U key. If the keyboard already sends Colemak
  letters, select US in Draftling to avoid applying the layout twice.
- **Dvorak** (DV): the US Dvorak layout. Ctrl / Alt shortcuts follow
  the Dvorak letters (Ctrl+C is the key that types c).
- **BEPO**: the French ergonomic layout, as on Linux (`fr(bepo)`), for
  an ISO keyboard: e-circumflex on the key left of Z, c-cedilla right
  of M. The number row types `" << >> ( ) @ + - / *` and the digits
  with Shift or Caps Lock. The key right of e-grave is a dead
  circumflex. Shift + Space types a no-break space (for the French
  spacing before `: ; ! ?`), AltGr + Space `_`, AltGr + Shift + Space
  a narrow no-break space. AltGr gives every character printed on BEPO
  keyboards, and all of its dead keys work: acute, double acute,
  grave, caron, breve, diaeresis, dot above, tilde, cedilla, comma
  below, ring, ogonek, macron (AltGr + M), stroke (AltGr + L: o, d, h,
  l, t, and `=` for not equal), currency (AltGr + Shift + E: c, e, l,
  y, S, d), Greek (AltGr + G: the Greek letter of each Latin letter,
  e.g. j theta, q chi, y psi, w omega; Space gives the micro sign),
  horn (AltGr + Shift + `,`: o, u), hook (AltGr + Shift + `'`) and dot
  below (AltGr + Shift + Q) for the Vietnamese vowels and, with dot
  below, the consonants of transliterations. Horn, hook and dot below
  followed by Space type `'`, `?` and `.`.
- **AZERTY AFNOR** (FR-AF): the French standard AZERTY of 2019 (AFNOR
  NF Z71-300, https://norme-azerty.fr/), as on Linux (`fr(afnor)`),
  for an ISO keyboard. The letters are where the classic AZERTY (FR)
  has them; the number row types `a-grave e-acute e-grave
  e-circumflex ( )`, the curly single quotes and `<< >>`, with the
  digits on Shift. With Caps Lock on, the four accented keys type
  their capitals (AltGr + Shift does too). Right of the zero are
  `'` (Shift `"`) and the dead circumflex (Shift: diaeresis), left of
  the one `@` (Shift `#`); `- + / * . , : ; < >` each have their own
  key. AltGr gives every character printed on the keyboard: c-cedilla
  on C, oe on O, ae on A, u-grave on U, the dashes, French quotes,
  no-break spaces (AltGr + Space, with Shift a narrow one) and the
  dead keys: acute and grave (AltGr + e-acute / e-grave), breve (AltGr
  + `@`), double acute, macron, ring, caron, dot above and below (I),
  currency (F), Greek (G), stroke (K and B), cedilla and ogonek (V),
  tilde (N) and comma below. **AltGr + H** then a key types the
  "European" letters: a / o the ordinals, e schwa, t thorn, i dotless
  i (Shift: I with a dot), d eth, g eng, j ij, s long s, and on 7, 8,
  9, 0 and `'` the low and English quotes (with Shift the single
  guillemets). The dead inverted breve, double grave and macron below
  of the standard type nothing: their letters are not in the fonts.
- **AZERTY as on Linux** (FR-LX): the French layout of Ubuntu and
  other Linux systems ("French (alt.)", XKB `fr(oss)`), for those used
  to it. The keys are those of the classic AZERTY (FR), Shift + the key
  left of 1 gives superscript 3, and Caps Lock types the capitals of
  `e-acute e-grave c-cedilla a-grave u-grave`. AltGr and AltGr + Shift
  give what Linux gives: `~ # { [ |`, the backtick, `\ ^ @ ] }` on the
  number row (with Shift: dead caron and ogonek, E-acute, dead breve,
  em dash, en dash, non-breaking hyphen, E-grave, trade mark,
  C-cedilla, A-grave, not equal, plus-minus), oe (O), ae (A), the
  circumflex letters (Z, R, U, I, P), the diaeresis letters (Q, D, Y,
  J, K, M), thorn (T), eth (H), sharp s (S), l with middle dot (L),
  o-stroke (`$`), `<< >>` and the curly double quotes (W, X), the
  single quotes (F, G), copyright and registered (C), the narrow
  no-break space (V), `<=` / `>=` on the `<` key, the inverted marks
  (`,` and `!`), multiplication and division (`;`, `:`), the ellipsis
  (Shift `,`), no-break spaces on AltGr + Space (with Shift a narrow
  one) and the dead keys: tilde and ring (`^` key), acute (`u-grave`),
  grave and macron (`*`), cedilla (Shift + the key left of 1). The
  arrows (AltGr + B, AltGr + Shift + B, N, V), the dot operator and the
  division slash (AltGr + Shift + `;` and `:`) are not in the fonts:
  those keys type as one level down.
- **Belgian AZERTY** (BE): the Windows Belgian layout ("Belgian
  (Period)" has the same keys). The number row types
  `& e-acute " ' (`, the section sign, `e-grave ! c-cedilla a-grave`,
  with the digits on Shift; `)` and `-` follow (Shift: degree sign
  and `_`). The circumflex right of P is a dead key (Shift: diaeresis), then `$`
  (Shift `*`); u-grave (Shift `%`) and micro (Shift: pound sign) right
  of M. As on Windows, Caps Lock acts like Shift on the number row and
  the punctuation keys too. AltGr gives `| @ # { [ ^` on 1-6, `{ }` on
  9 and 0, the euro sign on E, `[ ]` right of P, `\` on the `<` key,
  and the dead acute (u-grave key), grave (micro key) and tilde
  (`=` key).
