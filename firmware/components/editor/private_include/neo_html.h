#pragma once

/* NEO chapters (chapters/<id>.html, the innerHTML of NEO's editor) as
 * editor text, and back. One line per paragraph:
 *
 *   (empty line)        <p><br></p>
 *   ***                 <p class="scene-break">***</p> (a section break)
 *   *italic*            <i>italic</i>      (also <em>)
 *   **bold**            <b>bold</b>        (also <strong>)
 *   _underline_         <u>underline</u>   (also <ins>)
 *   ~~struck~~          <s>struck</s>      (also <strike>, <del>)
 *   text\               a <br>: the paragraph goes on in the next line
 *   \* \_ \~ \{ \\      the character itself
 *   {^note}             a footnote (<span class="fn" data-note="note">)
 *   {!s-id}             a placeholder flag (<span class="ph-mark">)
 *   {<tag ...>} {</tag>} {&name;}   other markup, kept as it is
 *   {class="poetry"}... the paragraph's attributes, kept as they are
 *   {=html}<div>...     a block that is not a paragraph, kept as it is
 *
 * Inside {...} a } or \ is written \} or \\. A file is converted when
 * it is opened and written back only when the document is saved. */

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The text of a whole chapter (inline_frag false) or of a piece of one
 * paragraph's content (inline_frag true: no <p>, one line). malloc'd,
 * NUL-terminated; NULL when out of memory. */
char *neo_html_to_text(const char *html, size_t len, bool inline_frag, size_t *out_len);

/* The chapter HTML of the text t[0, len). malloc'd; NULL when out of
 * memory. */
char *neo_text_to_html(const char *t, size_t len, size_t *out_len);

/* The HTML of the text t[s, e) cut out of the chapter t[0, len), as
 * NEO's selection would give it: the styles in force at s carried in,
 * one paragraph's piece without <p>, pieces of several in <p>s. s and e
 * are moved outward off any marker or {...} token they fall in. NULL
 * when out of memory. */
char *neo_text_fragment_html(const char *t, size_t len, size_t *s, size_t *e,
                             size_t *out_len);

/* The markers to put in place of t[s, e) when it is cut out, so the
 * text around it keeps its styles (at most 8 bytes, NUL-terminated). */
void neo_text_cut_glue(const char *t, size_t len, size_t s, size_t e, char out[12]);

/* The text NEO's anchors are taken from: the chapter's text content
 * (paragraphs run together, a footnote is U+200B, a placeholder U+2691,
 * a section break "***"), with sep between paragraphs (NULL: none).
 * When map is non-NULL it receives a malloc'd array of out_len + 1
 * text offsets, the line offset each plain byte comes from. */
char *neo_text_to_plain(const char *t, size_t len, const char *sep,
                        size_t **map, size_t *out_len);

/* ---- one line at a time (the editor's display) ---- */

typedef enum {
    NEO_TOK_TEXT,     /* plain bytes */
    NEO_TOK_ESC,      /* \x: the character x (off + 1) */
    NEO_TOK_BOLD,     /* ** */
    NEO_TOK_ITALIC,   /* *  */
    NEO_TOK_UNDER,    /* _  */
    NEO_TOK_STRIKE,   /* ~~ */
    NEO_TOK_RAW,      /* {<...>} {&...;} */
    NEO_TOK_FN,       /* {^...} */
    NEO_TOK_PH,       /* {!...} */
    NEO_TOK_BREAK,    /* the \ that ends a line */
} neo_tok_kind_t;

typedef struct {
    neo_tok_kind_t k;
    size_t off, len;
} neo_tok_t;

/* The next token of line s[0, n) from *pos; false at the end. */
bool neo_next_tok(const char *s, size_t n, size_t *pos, neo_tok_t *t);

/* Where a paragraph's text starts: after its {attrs} prefix (0 when it
 * has none). A continuation line (after a break) has no prefix. */
size_t neo_line_body(const char *s, size_t n);

/* "{=html}" line. */
bool neo_line_is_raw(const char *s, size_t n);

/* The line ends in a break: the paragraph goes on in the next line. */
bool neo_line_continues(const char *s, size_t n);

/* The line (after any prefix) is exactly "***", a section break. */
bool neo_line_is_break(const char *s, size_t n);

#ifdef __cplusplus
}
#endif
