// SPDX-License-Identifier: MIT
#pragma once
#include "dirty.h"
#include "orientation.h"
// Move two already rendered native images. Keep both pieces aligned for
// the existing DMA, FIFO and GPIO writers, including rotated displays.
struct page_piece { int x, y, w, h, sx, sy; };
struct page_reveal {
  uint32_t rows[TILE_ROWS];
  int direction;
  bool from_home;
};
static inline void reveal_add(struct page_reveal *r, int x, int y, int w, int h) {
  uint32_t mask = ((1u << (w / 16)) - 1u) << (x / 16);
  for (int i = y / 8; i < (y + h) / 8; ++i) r->rows[i] |= mask;
}
static inline struct page_piece slide_piece(int angle, int bottom, int direction,
                                             int travel, bool incoming) {
  int width = angle & 1 ? 272 : 480;
  int top = angle & 1 ? 48 : 40;
  int height = (bottom & (angle & 1 ? ~15 : ~7)) - top;
  int n = incoming ? travel : width - travel;
  int dx = (direction > 0) == incoming ? width - n : 0;
  int sx = width - n - dx, sy = top;
  struct page_piece p = {dx, top, n, height, 0, 0};
  native_rect(angle, &p.x, &p.y, &p.w, &p.h);
  native_rect(angle, &sx, &sy, &n, &height);
  p.sx = sx;
  p.sy = sy;
  return p;
}
// A scalar transfer can start at any pixel pair. Keep the area divisible
// by 32 for the FIFO fallback and 16-pixel rows for the vector writer.
static inline int drag_position(int offset, bool vector) {
  int step = vector ? 16 : 4;
  int magnitude = offset < 0 ? -offset : offset;
  int rounded = (magnitude + step / 2) / step * step;
  return offset < 0 ? -rounded : rounded;
}
// Start the clock only when both images are ready. Keep three distinct
// positions even when a transfer runs late. Never charge preparation to it.
enum { SLIDE_STEPS = 4, SLIDE_INTERVAL_MS = 22 };
static inline unsigned slide_wait(unsigned frame, uint32_t elapsed) {
  unsigned target = frame * SLIDE_INTERVAL_MS;
  return elapsed < target ? target - elapsed : 0;
}
static inline int slide_distance(int width, unsigned frame, uint32_t elapsed) {
  static const unsigned fraction[SLIDE_STEPS] = {27, 65, 98, 120}; // /128
  if (frame >= SLIDE_STEPS || (frame == 3 && elapsed >= 88)) return width;
  return ((width * fraction[frame] + 1024) / 2048) * 16;
}
// Inspect, don't consume: the panel still owns recognition and the next tap.
static inline bool slide_new_touch(bool *held, unsigned contacts) {
  if (!contacts) *held = false;
  return !*held && contacts;
}
