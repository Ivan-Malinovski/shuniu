// SPDX-License-Identifier: MIT
#pragma once
#include "multitouch.h"

// Native USB only. The GT911 may release several scans of accumulated
// displacement on a new contact. Change the origin, not the report cadence.
// Keep that translation through lift so there's never a catch-up report.
struct mt_burst {
  uint32_t first, last;
  int x, y;  // displacement withheld, in USB units
#ifdef CONFIG_SHUNIU_PAD_EARLY
  int paid_x, paid_y;
#endif
  unsigned mask, changes;
  bool finished;
};

static inline int burst_axis(int value, int *offset) {
  // At maximum gain an axis can use almost the entire logical range.
  // Shed excess translation at the boundary so reversal is immediate.
  if (*offset > value) *offset = value;
  if (*offset < value - MT_USB_MAX) *offset = value - MT_USB_MAX;
  return value - *offset;
}

#ifdef CONFIG_SHUNIU_PAD_EARLY
// Cancel only the same-direction part already sent during the freeze.
// A reversal, second finger or lift never pulls the contact back to raw.
static inline int burst_unpaid(int step, int *paid, int *offset) {
  if (step * *paid <= 0) return step;
  int used = step > 0 ? (step < *paid ? step : *paid) : (step > *paid ? step : *paid);
  *paid -= used;
  *offset += used;
  return step - used;
}
#endif
static inline void mt_limit_burst(struct mt_burst *s, const struct mt_report *prev,
                                  struct mt_report *out, int gain, uint32_t now,
                                  uint32_t window, uint32_t gap) {
  unsigned mask = mt_mask(out);
  if (!mt_mask(prev)) {
    *s = (struct mt_burst){0};
    if (mask && !(mask & (mask - 1))) s->mask = mask;
    return;
  }
  if (!s->mask) return;
  unsigned id = __builtin_ctz(s->mask);
  struct mt_contact *p = &out->finger[id];
  if (mask != s->mask || (s->changes &&
      (now - s->first >= window || now - s->last >= gap))) s->finished = true;
  if (!s->finished) {
    int dx = p->x - prev->finger[id].x, dy = p->y - prev->finger[id].y;
    bool moved = dx || dy;
#ifdef CONFIG_SHUNIU_PAD_EARLY
    dx = burst_unpaid(dx, &s->paid_x, &s->x);
    dy = burst_unpaid(dy, &s->paid_y, &s->y);
#endif
    int ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
    int step = ax > ay ? ax : ay;
    if (step > 12 * gain || dx * s->x + dy * s->y < 0) {
      s->finished = true; // fast stroke or reversal
    } else if (moved) {
      if (!s->changes) s->first = now;
      s->last = now;
      if (step >= 4 * gain) {
        // Scale both axes together. Keep 2.5 sensor units on the major axis.
        int limit = 5 * gain / 2;
        s->x += dx - dx * limit / step;
        s->y += dy - dy * limit / step;
      }
      if (++s->changes == 5) s->finished = true;
    }
  }
  p->x = burst_axis(p->x, &s->x);
  p->y = burst_axis(p->y, &s->y);
  if (!(mask & s->mask)) *s = (struct mt_burst){0};
}
