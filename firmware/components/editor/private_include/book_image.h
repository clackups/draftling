/* book_image.h -- pictures of EPUB books: decoded (JPEG, PNG), scaled to
 * fit the pane, dithered to black and white on monochrome displays, and
 * cached. Used by the reader for the "![alt](path)" lines the EPUB
 * converter writes (epub.h). */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct book_image book_image_t;

/* The picture `name` (a path in the archive) of the book open in the
 * active document (its file book_path), scaled down to fit max_w x
 * max_h (never up), as an RGB565 image -- only black and white when
 * mono. Each call takes a reference, given back with
 * book_image_release(); a referenced picture stays in memory. Returns
 * NULL when it cannot be decoded (format, size, memory): the reader
 * then shows the alt text. A failure is remembered, so it is not
 * decoded again. */
book_image_t *book_image_acquire(const char *book_path, const char *name,
                                 int max_w, int max_h, bool mono);
void          book_image_release(book_image_t *img);

const lv_image_dsc_t *book_image_dsc(const book_image_t *img);

#ifdef __cplusplus
}
#endif
