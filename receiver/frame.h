#pragma once
#include "dirty.h"
#include "orientation.h"
#include "header_fade.h"
#define FRAME_PIXELS (480 * 272)
struct colour_frame {
  struct header_sky sky;
  uint16_t depth[192 * 192]; // Shunya, external RAM only
  _Alignas(4) uint16_t surface[FRAME_PIXELS], neighbor[FRAME_PIXELS]; // frozen logical pages
  uint8_t slots[FRAME_PIXELS];
  uint16_t snapshot[FRAME_PIXELS]; // stable during USB reads, never a swipe source
  _Alignas(4) uint16_t wire[FRAME_PIXELS]; // last native frame, MSB first on SPI
};
// The packed list is already rotated. Do not disturb the fixed title bar.
static inline unsigned colour_list(int angle, tile_writer send) {
  int x = 0, y = 48, w = angle & 1 ? 272 : 480, h = (angle & 1 ? 480 : 272) - y;
  native_rect(angle, &x, &y, &w, &h);
  send(x, y, w, h);
  return w * h;
}
// Transfer only changed 16x8 tiles. Compare the final colour, not the packed
// art: a moving cloud, theme change or drag can change RGB alone.
static unsigned colour_scan_rect(struct colour_frame *f, struct tile_cache *c,
                            int angle, int first, int end, int left, int right, int offset,
                            int body_end, int menu_shift, uint16_t bg, tile_writer send) {
  uint32_t changed[TILE_ROWS] = {0};
  int w = angle & 1 ? 272 : 480;
  unsigned count = 0;
  for (int y = first; y < end; y++) {
    int x0 = 0, y0 = y, u = 1, v = 1;
    native_rect(angle, &x0, &y0, &u, &v);
    int step = angle & 1 ? 480 : 1;
    if (angle >= 2) step = -step;
    int at = y0 * 480 + x0 + left * step;
    int delta = menu_shift ? (y >= 44 ? menu_shift : 0) :
                y >= 39 && y < body_end ? offset : 0;
    const uint16_t *a = f->surface + y * w, *b = f->neighbor + y * w;
    // On either stationary landscape view, process a pair of RGB565 values per
    // word. Aligned pairs never cross a 16-pixel tile boundary. memcpy avoids
    // aliasing the 16-bit surfaces with a 32-bit pointer.
    if (!(angle & 1) && !delta && !((left | right) & 1)) {
      int row = angle ? 271 - y : y;
      uint32_t bits = 0;
      for (int x = left; x < right; x += 2) {
        int col = angle ? 478 - x : x;
        uint32_t rgb, old;
        memcpy(&rgb, __builtin_assume_aligned(a + x, 4), sizeof rgb);
        void *pair = __builtin_assume_aligned(f->wire + row * 480 + col, 4);
        memcpy(&old, pair, sizeof old);
        uint32_t wire = angle ? __builtin_bswap32(rgb) : ((rgb & 0x00ff00ffu) << 8) | ((rgb & 0xff00ff00u) >> 8);
        if (wire == old) continue;
        memcpy(pair, &wire, sizeof wire);
        bits |= 1u << (col >> 4);
      }
      changed[row >> 3] |= bits;
      continue;
    }
    for (int x = left; x < right; x++, at += step) {
      int sx = x - delta;
      uint16_t rgb = (unsigned)sx < (unsigned)w ? a[sx] :
                     menu_shift ? bg : sx < 0 ? b[sx+w] : b[sx-w];
      uint16_t wire = __builtin_bswap16(rgb);
      if (f->wire[at] == wire) continue;
      f->wire[at] = wire;
      changed[at / (480*8)] |= 1u << ((at % 480) / 16);
    }
  }
  const uint32_t all = (1u << TILE_COLS) - 1;
  for (int r = 0; r < TILE_ROWS; r++) {
    changed[r] |= all & ~c->valid[r]; // initial frame and display wake
    c->valid[r] = all;
    c->touched[r] = 0;
    count += 128 * __builtin_popcount(changed[r]);
  }
  c->pending = false;
  send_tiles(changed, send);
  return count;
}
static inline unsigned colour_scan(struct colour_frame *f, struct tile_cache *c,
                                   int angle, int first, int end, int offset,
                                   int body_end, int menu_shift, uint16_t bg, tile_writer send) {
  return colour_scan_rect(f, c, angle, first, end, 0, angle & 1 ? 272 : 480,
                          offset, body_end, menu_shift, bg, send);
}
// Convert dirty native tiles to a band of logical rows, allowing for pixels
// whose smoothing changes even though only their neighbour was touched.
static void colour_band(const struct tile_cache *c, int angle, int *first, int *end) {
  int h = angle & 1 ? 480 : 272;
  int lo = h, hi = 0;
  for (int r = 0; r < TILE_ROWS; r++) {
    uint32_t bits = c->touched[r];
    if (!bits) continue;
    int a = angle & 1 ? __builtin_ctz(bits) * 16 : r * 8;
    int b = angle & 1 ? (32 - __builtin_clz(bits)) * 16 : r * 8 + 8;
    if (a < lo) lo = a;
    if (b > hi) hi = b;
  }
  bool reverse = angle == 1 || angle == 2;
  *first = (reverse ? h - hi : lo);
  *end = (reverse ? h - lo : hi);
  if (*first) --*first;
  if (*end < h) ++*end;
}

// Clip a stationary pad update horizontally too. Keep paired RGB reads
// aligned and repaint the one-pixel smoothing halo, including after lifts.
static inline void colour_span(const struct tile_cache *c, int angle, int *left, int *right) {
  int w = angle & 1 ? 272 : 480;
  int lo = w, hi = 0;
  for (int r = 0; r < TILE_ROWS; ++r) {
    uint32_t bits = c->touched[r];
    if (!bits) continue;
    int a = angle & 1 ? r * 8 : __builtin_ctz(bits) * 16;
    int b = angle & 1 ? r * 8 + 8 : (32 - __builtin_clz(bits)) * 16;
    if (a < lo) lo = a;
    if (b > hi) hi = b;
  }
  if (!hi) return;
  *left = angle >= 2 ? w - hi : lo;
  *right = angle >= 2 ? w - lo : hi;
  if (*left) *left -= 2;
  if (*right < w) *right += 2;
}
