#pragma once
#include <stdlib.h>
#define MALLOC_CAP_DMA 0
#define MALLOC_CAP_INTERNAL 0
static inline void *heap_caps_aligned_alloc(size_t a, size_t n, int) { return aligned_alloc(a, n); }
