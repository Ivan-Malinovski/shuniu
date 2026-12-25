#pragma once
#include <stdint.h>
// Every dirty window is 16x8 aligned. One block is 16 pixels (8 LUT
// entries). Consecutive blocks may straddle rows; never send stride padding.
struct burst_cursor {
  const uint8_t *next;
  int remaining, width;
};
static inline const uint8_t *burst_block(struct burst_cursor *c) {
  if (!c->remaining) {
    c->next += 240 - c->width;
    c->remaining = c->width;
  }
  const uint8_t *block = c->next;
  c->next += 8;
  c->remaining -= 8;
  return block;
}
