#pragma once
#include <stdbool.h>
#include <stdint.h>

// One USB-native contact, in unrotated controller units. Only relative
// changes are kept; sample numbers expose intervening stationary frames.
enum { PROBE_STEPS = 7 };
struct probe_step {
  uint32_t ms, sample;
  int16_t dx, dy;
};
struct pad_probe {
  unsigned id, samples, first_sample;
  int x0, y0, x, y, first_dx, first_dy;
  uint32_t down_ms, first_ms;
  bool held, mixed, dirty;
  unsigned changes;
  struct probe_step steps[PROBE_STEPS];
};

static inline void probe_sample(struct pad_probe *p, const uint8_t *raw, unsigned count,
                                uint32_t now) {
  if (!count) {
    p->dirty |= p->held;
    p->held = false; // Leave the result readable after release.
    return;
  }
  if (p->held && p->mixed) return;
  if (count != 1 || (p->held && p->id != (raw[1] & 15))) {
    *p = (struct pad_probe){.held = true, .mixed = true, .dirty = true};
    return;
  }
  int x = raw[2] | raw[3] << 8, y = raw[4] | raw[5] << 8;
  if (!p->held) {
    *p = (struct pad_probe){.held = true, .id = raw[1] & 15, .down_ms = now,
                            .x0 = x, .y0 = y};
  }
  p->dirty = true;
  p->samples++;
  if (p->samples > 1 && (x != p->x || y != p->y) && p->changes < PROBE_STEPS) {
    p->steps[p->changes++] = (struct probe_step){now - p->down_ms, p->samples,
                                                  x - p->x, y - p->y};
  }
  p->x = x;
  p->y = y;
  if (!p->first_sample && (x != p->x0 || y != p->y0)) {
    p->first_sample = p->samples;
    p->first_ms = now - p->down_ms;
    p->first_dx = x - p->x0;
    p->first_dy = y - p->y0;
  }
}
