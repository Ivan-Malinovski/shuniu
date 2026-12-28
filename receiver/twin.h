// SPDX-License-Identifier: MIT
// Private to the panel and APPCPU. No external memory is shared.
#pragma once
#include <stdatomic.h>
#include "orbit.h"
enum { TWIN_BATCH = 16, TWIN_SLOTS = 8, TWIN_STACK = 2560, TWIN_LINES = 3, TWIN_WORDS = 480 };
struct twin_pose {
  int yaw, phase, size, left, right;
  bool silver, blink;
};
struct twin_batch {
  unsigned used;
  struct orbit_face faces[TWIN_BATCH];
};
// Single producer and single consumer. Each owns one monotonically advancing
// index. The final short (possibly empty) batch marks end of frame.
struct twin_link {
  atomic_uint ready, request, done, write, read;
  struct twin_pose pose;
  // Indexed UI source and LUT are the panel's internal SRAM canvas. The
  // panel holds them immutable from request through park. No PSRAM pointers.
  const uint8_t *canvas;
  const uint32_t *palette;
  unsigned angle, first; // logical band when palette is NULL
  unsigned width, height; // in pixel pairs; zero width selects geometry
  union {
    struct twin_batch ring[TWIN_SLOTS];
    _Alignas(16) uint32_t line[TWIN_LINES][TWIN_WORDS];
  };
};
extern struct twin_link twin;
_Static_assert(ATOMIC_INT_LOCK_FREE == 2, "internal SRAM loads/stores required");
#ifndef ORBIT_PRODUCER
static inline bool twin_consume(struct orbit_scene *s, unsigned index, bool *last) {
  const struct twin_batch *b = &twin.ring[index % TWIN_SLOTS];
  if (b->used > TWIN_BATCH) return false;
  for (unsigned i = 0; i < b->used; ++i) orbit_fill(s, &b->faces[i]);
  s->triangles += b->used;
  *last = b->used < TWIN_BATCH;
  atomic_store_explicit(&twin.read, index + 1, memory_order_release);
  return true;
}
#endif
