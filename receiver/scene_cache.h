#pragma once
#include <stdint.h>
#include <string.h>
// Packed native framebuffer. Odd portrait edges can share a byte with the
// header or footer; never restore those neighbouring pixels from a stale frame.
static inline void scene_copy(uint8_t *dst, const uint8_t *src, int x, int y, int w, int h) {
  const int left = (x + 1) / 2, right = (x + w) / 2;
  for (int row = y; row < y + h; row++) {
    uint8_t *d = dst + row * 240;
    const uint8_t *s = src + row * 240;
    if (x & 1) d[left-1] = (d[left-1] & 15) | (s[left-1] & 240);
    memcpy(d + left, s + left, right - left);
    if ((x + w) & 1) d[right] = (d[right] & 240) | (s[right] & 15);
  }
}
