#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
// Coordinates are logical centroids, independent of GT911 contact order.
struct pad_state {
  unsigned fingers;
  int x, y, origin_x, origin_y, wheel_x, wheel_y, frac_x, frac_y;
  uint32_t started, last_tap;
  bool moving, drag, tapped, cancelled;
};
struct pad_event {
  int dx, dy, sx, sy, button, page;
  bool click;
};
static inline int pad_gain(int d, unsigned speed, int *carry) {
  int scaled = d * (4 + (int)speed) + *carry;
  *carry = scaled % 5;
  return scaled / 5;
}
// Retain fractional counts so even one-pixel movements gain 25% over time.
static inline int pad_slow(int d, int *fraction) {
  int scaled = d * 5 + *fraction;
  *fraction = scaled % 4;
  return scaled / 4;
}
static inline struct pad_event pad_sample(struct pad_state *s, unsigned n,
                                          int x, int y, uint32_t now) {
  struct pad_event e = {0};
  if (!n) {
    bool click = !s->cancelled && !s->moving && s->fingers && s->fingers <= 2 &&
                 now - s->started < 250;
    if (click) {
      e.click = true;
      e.button = s->fingers == 1 ? 1 : 2;
    }
    *s = (struct pad_state){.tapped = click && e.button == 1 && !s->drag,
                            .last_tap = now,
                            .x = s->origin_x,
                            .y = s->origin_y};
    return e;
  }
  if (s->cancelled)
    return e;
  if (n > 3) {
    s->cancelled = true;
    return e;
  }
  if (n < s->fingers)
    return e; // Fingers rarely lift simultaneously.
  if (n > s->fingers) {
    if (!s->fingers) {
      s->started = now;
      s->drag = n == 1 && s->tapped && now - s->last_tap < 310 &&
                abs(s->x - x) < 38 && abs(s->y - y) < 38;
    } else
      s->drag = false;
    s->fingers = n;
    s->x = s->origin_x = x;
    s->y = s->origin_y = y;
    return e;
  }
  int ax = x - s->origin_x, ay = y - s->origin_y;
  if (n == 3) {
    if (abs(ax) > 48 && abs(ax) > abs(ay)) {
      e.page = ax < 0 ? 7 : 8;
      s->cancelled = true;
    }
    return e;
  }
  if (s->drag && now - s->started >= 100)
    e.button = 1;
  if (!s->moving && abs(ax) < 4 && abs(ay) < 4)
    return e;
  s->moving = true;
  int dx = x - s->x, dy = y - s->y;
  s->x = x;
  s->y = y;
  if (n == 1) {
    bool fast = abs(dx) + abs(dy) > 7;
    e.dx = fast ? 2 * dx : pad_slow(dx, &s->frac_x);
    e.dy = fast ? 2 * dy : pad_slow(dy, &s->frac_y);
    e.button = s->drag;
  } else {
    s->wheel_x += dx;
    s->wheel_y -= dy;
    e.sx = s->wheel_x / 20;
    e.sy = s->wheel_y / 20;
    s->wheel_x %= 20;
    s->wheel_y %= 20;
  }
  return e;
}
