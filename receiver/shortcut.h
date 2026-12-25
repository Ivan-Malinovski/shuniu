#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

// Track by GT911 ID, not array order. Allow fingers to land and lift in stages.
struct pad_shortcut {
  uint32_t started;
  int x[5], y[5];
  unsigned seen;
  bool armed, cancelled;
};
static inline bool shortcut_sample(struct pad_shortcut *s, const uint8_t *b,
                                   unsigned n, uint32_t now) {
  if (!n) {
    bool open = s->armed && !s->cancelled && now - s->started <= 350;
    *s = (struct pad_shortcut){0};
    return open;
  }
  if (s->cancelled)
    return false;
  if (!s->seen)
    s->started = now;
  if (n > 3 || (!s->armed && now - s->started > 160)) {
    s->cancelled = true;
    return false;
  }
  unsigned ids = 0;
  for (unsigned j = 0; j < n; j++) {
    const uint8_t *p = b + 1 + j * 8;
    unsigned id = p[0] & 15;
    int x = p[1] + 256 * p[2], y = p[3] + 256 * p[4];
    if (id >= 5 || x >= 480 || y >= 272 || (ids & (1u << id))) {
      s->cancelled = true;
      return false;
    }
    ids |= 1u << id;
    if (!(s->seen & (1u << id))) {
      s->x[id] = x;
      s->y[id] = y;
    }
    if (abs(x - s->x[id]) > 24 || abs(y - s->y[id]) > 24)
      s->cancelled = true;
  }
  s->seen |= ids;
  if (__builtin_popcount(s->seen) > 3)
    s->cancelled = true;
  if (n == 3)
    s->armed = true;
  return false;
}
