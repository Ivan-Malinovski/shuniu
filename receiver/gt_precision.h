// SPDX-License-Identifier: MIT
#pragma once
#include <stdbool.h>
#include <stdint.h>
// GT911 config includes 184 data bytes, checksum and Config_Fresh.
static inline unsigned gt_scale(const uint8_t *cfg) {
  uint8_t sum = 0;
  for (int i = 0; i < 185; ++i) sum += cfg[i];
  if (sum || cfg[185] || !cfg[0]) return 0;
  unsigned w = cfg[1] | cfg[2] << 8, h = cfg[3] | cfg[4] << 8;
  if (w == 480 && h == 272) return 1;
  return w == 1920 && h == 1088 ? 4 : 0;
}
// All UI hit tests, gesture thresholds and visual contact marks remain pixels.
static inline bool gt_pixels(uint8_t *b, unsigned n, unsigned scale) {
  if (n > 5 || (scale != 1 && scale != 4)) return false;
  for (unsigned j = 0; j < n; ++j) {
    uint8_t *p = b + 2 + 8*j;
    unsigned x = (p[0] | p[1] << 8) / scale, y = (p[2] | p[3] << 8) / scale;
    if (x >= 480 || y >= 272) return false;
    p[0] = x; p[1] = x >> 8; p[2] = y; p[3] = y >> 8;
  }
  return true;
}
