#pragma once
#include <stdint.h>
#include <string.h>

// State 5: 24-bit pixel offset, run count (zero = 29 raw pixels), then
// (count, high byte, low byte) triples. Always advance at least as far as
// RGB6. Cap work per control request, even on a solid-colour screen.
static inline unsigned snapshot_runs(uint8_t *report, const uint8_t *rgb,
                                     unsigned pos, unsigned pixels) {
  report[1] = 5;
  report[2] = pos;
  report[3] = pos >> 8;
  report[4] = pos >> 16;
  unsigned end = pixels - pos > 512 ? pos + 512 : pixels;
  unsigned i = pos, runs = 0;
  while (runs < 19 && i < end) {
    unsigned start = i++;
    const uint8_t *color = rgb + 2 * start;
    while (i < end && i - start < 255 && !memcmp(color, rgb + 2 * i, 2)) ++i;
    uint8_t *out = report + 6 + 3 * runs++;
    out[0] = i - start;
    out[1] = color[0];
    out[2] = color[1];
  }
  if (i - pos <= 29) {
    runs = 0;
    i = pixels - pos > 29 ? pos + 29 : pixels;
    memcpy(report + 6, rgb + 2 * pos, 2 * (i - pos));
  }
  report[5] = runs;
  return i;
}
