#ifndef HERALD_LVGL_POOL_H
#define HERALD_LVGL_POOL_H

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <esp_heap_caps.h>

/* LVGL keeps its TLSF allocator, but its backing pool lives in PSRAM. */
static inline void *herald_lvgl_pool_alloc(size_t bytes) {
  void *pool = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!pool) {
    printf("[lvgl] Could not allocate %u bytes in PSRAM\n", (unsigned)bytes);
    abort();
  }
  return pool;
}
#endif
