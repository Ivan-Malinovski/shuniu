#pragma once
#include "orientation.h"
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

// GT911 tracking numbers 0..4 index fixed slots, not the order on the bus.
// A complete parallel report includes lifted fingers (Tip Switch clear).
#define MT_SLOTS 5
// Fixed square USB canvas: 25 units/mm. The shorter edge is centered, never
// stretched. 576 sensor pixels of headroom fit the fastest (6/5) setting.
#define MT_MAX 2879
#define MT_MM10 1152
static inline int mt_axis(int v, int width, unsigned speed) {
  int gain = 4 + speed;
  return (MT_MAX - (width - 1) * gain) / 2 + v * gain;
}
struct mt_contact {
  uint8_t flags, id;
  uint16_t x, y;
} __attribute__((packed));
struct mt_report {
  uint8_t id;
  struct mt_contact finger[MT_SLOTS];
  uint8_t count;
} __attribute__((packed));
_Static_assert(sizeof(struct mt_report) == 32, "USB digitizer layout");
int mt_submit(const struct mt_report *report);

// Preserve the same physical span at either resolution. Do not quantize to UI pixels.
static inline int mt_fine_axis(int v, int width, unsigned speed, int scale) {
  int gain = 4 + speed;
  int extent = width * scale - 1;
  int span = (width - 1) * gain;
  return (MT_MAX - span) / 2 + (v * span + extent / 2) / extent;
}
static inline bool mt_frame_scaled(struct mt_report *r, const uint8_t *b, unsigned n,
                                   unsigned rotation, unsigned speed, int scale) {
  if (speed > 2 || n > MT_SLOTS || rotation > 3 || (scale != 1 && scale != 4))
    return false;
  r->id = 1;
  r->count = MT_SLOTS;
  for (int i = 0; i < MT_SLOTS; i++) {
    r->finger[i].id = i;
    r->finger[i].flags = 0;
  }
  for (unsigned j = 0; j < n; j++) {
    const uint8_t *p = b + 1 + j * 8;
    unsigned id = p[0] & 15;
    int x = p[1] + 256 * p[2], y = p[3] + 256 * p[4];
    if (id >= MT_SLOTS || r->finger[id].flags || x >= 480*scale || y >= 272*scale)
      return false;
    if (scale == 1) {
      logical_point(rotation, &x, &y);
      x = mt_axis(x, (rotation & 1) ? 272 : 480, speed);
      y = mt_axis(y, (rotation & 1) ? 480 : 272, speed);
    } else {
      if (rotation == 1 || rotation == 2) x = 480*scale - 1 - x;
      if (rotation >= 2) y = 272*scale - 1 - y;
      x = mt_fine_axis(x, 480, speed, scale);
      y = mt_fine_axis(y, 272, speed, scale);
      if (rotation & 1) { int tmp = x; x = y; y = tmp; }
    }
    r->finger[id] = (struct mt_contact){1, id, x, y};
  }
  return true;
}

static inline bool mt_frame(struct mt_report *r, const uint8_t *b, unsigned n,
                            unsigned rotation, unsigned speed) {
  return mt_frame_scaled(r, b, n, rotation, speed, 1);
}

// Preserve contact edges while USB is busy. Collapse motion only when the
// complete set of active slot IDs matches. On overload force a clean lift.
struct mt_queue { struct mt_report reports[8]; unsigned head, count; };
static inline unsigned mt_mask(const struct mt_report *r) {
  unsigned mask = 0;
  for (int i = 0; i < MT_SLOTS; i++) mask |= (r->finger[i].flags & 1u) << i;
  return mask;
}
static inline void mt_push(struct mt_queue *q, struct mt_report next) {
  unsigned end = (q->head + q->count) % 8;
  if (q->count && mt_mask(&q->reports[(end + 7) % 8]) == mt_mask(&next)) {
    q->reports[(end + 7) % 8] = next;
    return;
  }
  if (q->count == 8) {
    struct mt_report lift = next;
    mt_frame(&lift, NULL, 0, 0, 0);
    q->reports[0] = lift;
    q->head = 0;
    q->count = 1;
    if (!mt_mask(&next)) return;
    end = 1;
  }
  q->reports[end] = next;
  q->count++;
}

// A USB lifecycle boundary invalidates buffered gestures. Preserve only a
// neutral report; a subsequent fresh contact must follow this lift.
static inline void mt_neutral(struct mt_queue *q, struct mt_report *contacts) {
  mt_frame(contacts, NULL, 0, 0, 0);
  q->head = 0;
  q->count = 1;
  q->reports[0] = *contacts;
}
