// SPDX-License-Identifier: MIT
#pragma once
#include <stdbool.h>
#include <stdint.h>

// One 4096 ms introductory spin. Elapsed time and gaps are between completed
// batches. The first draw counts for the averages but has no preceding gap.
struct orbit_timing {
  uint32_t id, last_ms, draw_us, scan_us, max_gap_ms;
  uint16_t frames, elapsed_ms;
};
static inline void orbit_sample(struct orbit_timing *t, uint32_t id, bool spinning,
                                uint32_t done_ms, uint32_t draw_us, uint32_t scan_us) {
  if (t->id != id) *t = (struct orbit_timing){.id = id};
  if (!spinning) return;
  if (t->frames) {
    uint32_t gap = done_ms - t->last_ms;
    if (gap > t->max_gap_ms) t->max_gap_ms = gap;
    t->elapsed_ms += gap;
  }
  ++t->frames;
  t->last_ms = done_ms;
  t->draw_us += draw_us;
  t->scan_us += scan_us;
}
