// SPDX-License-Identifier: MIT
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include "orientation.h"
#define HEADER_ROWS 39
// Keep the bare sky separate from the cached clock, battery readings and
// USB/EXIT label. A single logical strip serves both orientations.
struct header_sky { uint16_t rgb[480 * HEADER_ROWS]; };
// Linear interpolation, 0..256. Keep channel carries out of adjacent channels.
static uint16_t mix565(unsigned a, unsigned b, unsigned t) {
  unsigned u = 256 - t;
  return (((a & 0xf800) * u + (b & 0xf800) * t + 0x40000) >> 8 & 0xf800) |
         (((a & 0x07e0) * u + (b & 0x07e0) * t + 0x01000) >> 8 & 0x07e0) |
         (((a & 0x001f) * u + (b & 0x001f) * t + 0x00080) >> 8 & 0x001f);
}

// Use the slide's existing easing, not a second clock. Return exact endpoints.
static inline unsigned header_opacity(bool home, int dx, int width) {
  unsigned progress = (dx * 256 + width / 2) / width;
  return home ? progress : 256 - progress;
}
struct header_fade {
  const struct header_sky *sky;
  const uint16_t *ink;
  unsigned opacity, bg, turn;
  const uint16_t *other;
  int offset; // signed source displacement on the logical x axis
};
// One native run, never crossing a row. The same packed mask and foreground
// stay fixed throughout the drag. The aligned header window also carries the
// first body row (nine in portrait). Translate those like the rest of the
// page, not like stationary ink, even for the final snap or cancellation.
static inline void fade_run(const struct header_fade *f, int at, const uint8_t *packed,
                            uint32_t *dst, unsigned words) {
  int x = at % 480, y = at / 480;
  logical_point(f->turn, &x, &y);
  int w = f->turn & 1 ? 272 : 480;
  int step = f->turn & 1 ? -w : 1;
  if (f->turn >= 2) step = -step;
  int index = y * w + x;
  uint16_t prev = 0, tint = __builtin_bswap16(mix565(0, f->bg, f->opacity));
  for (unsigned i = 0; i < words; ++i) {
    unsigned mask = packed[at / 2];
    uint16_t pair[2];
    for (int j = 0; j < 2; ++j, ++at, index += step, mask >>= 4) {
      if (index >= w * HEADER_ROWS) {
        int col = index % w;
        int sx = col + f->offset;
        const uint16_t *src = f->ink;
        if ((unsigned)sx >= (unsigned)w) {
          src = f->other;
          sx += sx < 0 ? w : -w;
        }
        int stride = (f->turn & 1 ? 480 : 1) * (f->turn >= 2 ? -1 : 1);
        pair[j] = src[at + (sx - col) * stride];
        continue;
      }
      if ((mask & 15) != 4) {
        pair[j] = f->ink[at];
        continue;
      }
      uint16_t sky = f->sky->rgb[index];
      if (sky != prev) {
        prev = sky;
        tint = __builtin_bswap16(mix565(sky, f->bg, f->opacity));
      }
      pair[j] = tint;
    }
    memcpy(dst + i, pair, 4);
  }
}
