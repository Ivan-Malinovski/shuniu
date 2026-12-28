#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
// Native 16x8 tiles: 30 columns fit one word. Hash only touched tiles after
// composition, so a clear-and-repaint of identical pixels generates no traffic.
#define TILE_COLS 30
#define TILE_ROWS 34
struct tile_cache {
  uint32_t touched[TILE_ROWS], valid[TILE_ROWS],
      signature[TILE_ROWS][TILE_COLS];
  bool pending;
};
static inline void touch_rect(struct tile_cache *c, int x, int y, int w,
                              int h) {
  uint32_t mask = ((1u << ((x + w + 15) / 16)) - 1u) & ~((1u << (x / 16)) - 1u);
  for (int row = y / 8; row <= (y + h - 1) / 8; row++)
    c->touched[row] |= mask;
  c->pending = true;
}
static inline uint32_t signature_of(const uint8_t *p) {
  // Two packed words per row. Rotate between multiplies so changes in
  // high pixel bits also affect low bits in subsequent rows.
  uint32_t h = 2166136261u;
  for (int r = 0; r < 8; r++) {
    uint32_t lo, hi;
    memcpy(&lo, p + r * 240, 4);
    memcpy(&hi, p + r * 240 + 4, 4);
    h = (h ^ lo) * 0x9e3779b1u;
    h = (h << 13) | (h >> 19);
    h = (h ^ hi) * 0x85ebca77u;
    h = (h << 13) | (h >> 19);
  }
  return h;
}
typedef void (*tile_writer)(int, int, int, int);
static inline void send_tiles(uint32_t changed[TILE_ROWS], tile_writer send) {
  // Coalesce adjacent runs. A large background becomes one write instead of
  // hundreds of windows; sparse glyphs skip the background entirely.
  for (int y = 0; y < TILE_ROWS; y++)
    while (changed[y]) {
      int x = __builtin_ctz(changed[y]);
      int width = __builtin_ctz(~(changed[y] >> x));
      uint32_t run = ((1u << width) - 1u) << x;
      int bottom = y;
      do {
        changed[bottom++] &= ~run;
      } while (bottom < TILE_ROWS && (changed[bottom] & run) == run);
      send(x * 16, y * 8, width * 16, (bottom - y) * 8);
    }
}
static inline unsigned present_tiles(struct tile_cache *c, const uint8_t *frame,
                                     tile_writer send) {
  unsigned count = 0;
  uint32_t changed[TILE_ROWS] = {0};
  for (int y = 0; y < TILE_ROWS; y++) {
    uint32_t bits = c->touched[y];
    c->touched[y] = 0;
    while (bits) {
      int x = __builtin_ctz(bits);
      uint32_t bit = 1u << x;
      bits &= bits - 1;
      uint32_t sig = signature_of(frame + y * 8 * 240 + x * 8);
      if ((c->valid[y] & bit) && c->signature[y][x] == sig)
        continue;
      c->signature[y][x] = sig;
      c->valid[y] |= bit;
      changed[y] |= bit;
      count += 128;
    }
  }
  c->pending = false;
  send_tiles(changed, send);
  return count;
}
