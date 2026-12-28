#pragma once
#include "orientation.h"
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

// GT911 tracking numbers 0..4 index fixed slots, not the order on the bus.
// A complete parallel report includes lifted fingers (Tip Switch clear).
#define MT_SLOTS 5
// Same 115.2 mm square canvas on both transports. Bluetooth's 12-bit
// coordinates stay at 25 units/mm. USB has 16-bit axes: 100 units/mm
// makes all three speed multipliers integral even at 4x sensor resolution.
#define MT_MAX 2879
#define MT_MM10 1152
#define MT_USB_MAX (MT_MM10 * 10)
_Static_assert(1919 * 6 <= MT_USB_MAX && MT_USB_MAX <= INT16_MAX, "USB axis range");
static inline int mt_usb_axis(int v, int width, unsigned speed, int scale) {
  int step = (4 + speed) * (4 / scale);
  return (MT_USB_MAX - (width * scale - 1) * step) / 2 + v * step;
}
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
void mt_onset_reset(void);
void mt_onset_input(const struct mt_report *prev, const struct mt_report *next,
                    uint32_t cycles, int gain);
int mt_submit(const struct mt_report *report, uint32_t cycles);

// Preserve the existing BLE span and round only once into its narrower range.
static inline int mt_fine_axis(int v, int width, unsigned speed, int scale) {
  if (scale == 1) return mt_axis(v, width, speed);
  int gain = 4 + speed;
  int extent = width * scale - 1;
  int span = (width - 1) * gain;
  return (MT_MAX - span) / 2 + (v * span + extent / 2) / extent;
}
static inline bool mt_frame_scaled(struct mt_report *r, const uint8_t *b, unsigned n,
                                   unsigned rotation, unsigned speed, int scale, bool usb) {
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
    if (rotation == 1 || rotation == 2) x = 480*scale - 1 - x;
    if (rotation >= 2) y = 272*scale - 1 - y;
    if (usb) {
      x = mt_usb_axis(x, 480, speed, scale);
      y = mt_usb_axis(y, 272, speed, scale);
    } else {
      x = mt_fine_axis(x, 480, speed, scale);
      y = mt_fine_axis(y, 272, speed, scale);
    }
    if (rotation & 1) { int tmp = x; x = y; y = tmp; }
    r->finger[id] = (struct mt_contact){1, id, x, y};
  }
  return true;
}

static inline bool mt_frame(struct mt_report *r, const uint8_t *b, unsigned n,
                            unsigned rotation, unsigned speed) {
  return mt_frame_scaled(r, b, n, rotation, speed, 1, false);
}

// Preserve contact edges while USB is busy. Collapse motion only when the
// complete set of active slot IDs matches. On overload force a clean lift.
struct mt_queue {
  struct mt_report reports[8];
  uint32_t cycles[8]; // sample time travels with its report; zero for synthetic lifts
  unsigned head, count;
  bool tail_down; // Preserve a USB contact origin even when the endpoint is busy.
};
static inline unsigned mt_mask(const struct mt_report *r) {
  unsigned mask = 0;
  for (int i = 0; i < MT_SLOTS; i++) mask |= (r->finger[i].flags & 1u) << i;
  return mask;
}
static inline void mt_push_at(struct mt_queue *q, struct mt_report next, uint32_t cycles) {
  unsigned end = (q->head + q->count) % 8;
  if (q->count && !q->tail_down && mt_mask(&q->reports[(end + 7) % 8]) == mt_mask(&next)) {
    q->reports[(end + 7) % 8] = next;
    q->cycles[(end + 7) % 8] = cycles;
    return;
  }
  q->tail_down = false;
  if (q->count == 8) {
    struct mt_report lift = next;
    mt_frame(&lift, NULL, 0, 0, 0);
    q->reports[0] = lift;
    q->cycles[0] = 0;
    q->head = 0;
    q->count = 1;
    if (!mt_mask(&next)) return;
    end = 1;
  }
  q->reports[end] = next;
  q->cycles[end] = cycles;
  q->count++;
}

static inline void mt_push(struct mt_queue *q, struct mt_report next) {
  mt_push_at(q, next, 0);
}

// A USB lifecycle boundary invalidates buffered gestures. Preserve only a
// neutral report; a subsequent fresh contact must follow this lift.
static inline void mt_neutral(struct mt_queue *q, struct mt_report *contacts) {
  mt_frame(contacts, NULL, 0, 0, 0);
  q->head = 0;
  q->tail_down = false;
  q->count = 1;
  q->reports[0] = *contacts;
  q->cycles[0] = 0;
}
