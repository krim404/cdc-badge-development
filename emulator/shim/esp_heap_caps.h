/**
 * \file esp_heap_caps.h (host shim)
 * \brief PSRAM-capability allocations collapse to plain malloc on the host.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#if defined(__APPLE__)
#include <malloc/malloc.h>
#else
#include <malloc.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define MALLOC_CAP_EXEC     (1 << 0)
#define MALLOC_CAP_32BIT    (1 << 1)
#define MALLOC_CAP_8BIT     (1 << 2)
#define MALLOC_CAP_DMA      (1 << 3)
#define MALLOC_CAP_SPIRAM   (1 << 10)
#define MALLOC_CAP_INTERNAL (1 << 11)
#define MALLOC_CAP_DEFAULT  (1 << 12)

static inline void* heap_caps_malloc(size_t size, uint32_t caps)
{
    (void)caps;
    return malloc(size);
}

static inline void* heap_caps_calloc(size_t n, size_t size, uint32_t caps)
{
    (void)caps;
    return calloc(n, size);
}

static inline void* heap_caps_realloc(void* ptr, size_t size, uint32_t caps)
{
    (void)caps;
    return realloc(ptr, size);
}

static inline void heap_caps_free(void* ptr) { free(ptr); }

/* Usable size of a live allocation (at least the requested size). */
static inline size_t heap_caps_get_allocated_size(void* ptr)
{
#if defined(__APPLE__)
    return malloc_size(ptr);
#elif defined(_WIN32)
    return _msize(ptr);
#else
    return malloc_usable_size(ptr);
#endif
}

static inline size_t heap_caps_get_free_size(uint32_t caps)
{
    (void)caps;
    return 4 * 1024 * 1024; /* plausible constant: determinism over accuracy */
}

static inline size_t heap_caps_get_largest_free_block(uint32_t caps)
{
    (void)caps;
    return 2 * 1024 * 1024;
}

#ifdef __cplusplus
}
#endif
