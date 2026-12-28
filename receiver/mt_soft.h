// SPDX-License-Identifier: MIT
#pragma once
#include "multitouch.h"

// A fresh precision contact can hold its origin then move several sensor
// units per scan. Subdivide only that burst. Never extrapolate, invent a
// movement on stationary input, or rearm after a pause without a lift.
struct mt_soft {
  uint32_t first, endpoint;
  bool armed, moving, waiting;
};
static inline bool mt_midpoint(struct mt_soft *s, const struct mt_report *prev,
                               struct mt_report *out, int gain, uint32_t cycles,
                               uint32_t window) {
  unsigned mask = mt_mask(out), old = mt_mask(prev);
  if (!old) *s = (struct mt_soft){.armed = true};
  if (!mask || (mask & (mask - 1)) || (old && old != mask)) s->armed = false;
  if (!s->armed || !old) return false;
  if (s->moving && cycles - s->first >= window) {
    s->armed = false;
    return false;
  }
  unsigned id = __builtin_ctz(mask);
  struct mt_contact *p = &out->finger[id];
  int dx = (int)p->x - prev->finger[id].x;
  int dy = (int)p->y - prev->finger[id].y;
  if (!dx && !dy) return false;
  if (!s->moving) { s->first = cycles; s->moving = true; }
  int ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
  int step = ax > ay ? ax : ay;
  if (step > 16 * gain) s->armed = false; // deliberate fast stroke
  if (!s->armed || step < 4 * gain) return false;
  p->x -= dx / 2;
  p->y -= dy / 2;
  return true;
}
