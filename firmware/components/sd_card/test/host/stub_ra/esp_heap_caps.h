#pragma once
#include <stdlib.h>
#define MALLOC_CAP_DMA 0
#define MALLOC_CAP_INTERNAL 0
#define MALLOC_CAP_SPIRAM 0
static inline size_t heap_caps_get_free_size(int) { return 2000 * 1024; }   /* 256 slots */
static inline void *heap_caps_malloc(size_t n, int) { return malloc(n); }
static inline void heap_caps_free(void *p) { free(p); }
static inline void *heap_caps_aligned_alloc(size_t a, size_t n, int) { return aligned_alloc(a, n); }
