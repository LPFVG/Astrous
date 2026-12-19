#pragma once
#include <stdlib.h>
#define MALLOC_CAP_SPIRAM 0
#define MALLOC_CAP_8BIT 0
static inline void* heap_caps_malloc(size_t n, int){ return malloc(n); }
static inline void* heap_caps_aligned_alloc(size_t a, size_t n, int){ (void)a; return malloc(n); }
static inline void heap_caps_free(void*p){ free(p); }
