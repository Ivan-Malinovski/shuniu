// SPDX-License-Identifier: MIT
#pragma once
#include <stdint.h>
#include <stdlib.h>

// Hypothesis, not a calibrated coordinate transform: consecutive groups of
// 12 sense cells per drive. Keep the two axes in 1/256 electrode pitches.
enum { MX_ROWS = 21, MX_COLS = 12, MX_CELLS = MX_ROWS * MX_COLS };
struct mx_point { int row, col, peak, cells; };
static inline int mx_delta(const uint16_t *base, const uint8_t *frame, int i) {
  return (frame[2*i] * 256 + frame[2*i+1]) - base[i];
}
static inline struct mx_point mx_region(const uint16_t *base, const uint8_t *frame,
                                        int first, int end) {
  struct mx_point p = {0};
  int best = 0;
  for (int i = first; i < end; ++i) {
    int v = mx_delta(base, frame, i);
    if (abs(v) > abs(p.peak)) { best = i; p.peak = v; }
  }
  // Idle differences peaked at 18 in the first four Guition trials. Require
  // a distinct peak and reject distant cells and opposite-polarity lobes.
  if (abs(p.peak) < 32) return p;
  int sum = 0;
  for (int i = first; i < end; ++i) {
    int row = i / MX_COLS, col = i % MX_COLS;
    if (abs(row - best/MX_COLS) > 2 || abs(col - best%MX_COLS) > 2) continue;
    int w = mx_delta(base, frame, i) * (p.peak < 0 ? -1 : 1) - 16;
    if (w <= 0) continue;
    ++p.cells;
    sum += w; p.row += w * row; p.col += w * col;
  }
  p.row = (int)(((int64_t)p.row * 256 + sum/2) / sum);
  p.col = (int)(((int64_t)p.col * 256 + sum/2) / sum);
  return p;
}
static inline struct mx_point mx_center(const uint16_t *base, const uint8_t *frame) {
  return mx_region(base, frame, 0, MX_CELLS);
}
