#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include "header_fade.h"
// Every dirty window is 16x8 aligned. One block is 16 pixels (8 LUT
// entries). Consecutive blocks may straddle rows; never send stride padding.
struct burst_cursor {
  const uint8_t *next;
  int remaining, width;
};
static inline void burst_header(const struct header_fade *f, struct burst_cursor *c,
                                uint32_t *dst, unsigned words, const uint8_t *packed) {
  while (words) {
    if (!c->remaining) {
      c->next += 240 - c->width;
      c->remaining = c->width;
    }
    unsigned n = (unsigned)c->remaining < words ? (unsigned)c->remaining : words;
    fade_run(f, (c->next - packed) * 2, packed, dst, n);
    dst += n;
    c->next += n;
    c->remaining -= n;
    words -= n;
  }
}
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
// Expand complete 16-pixel blocks to big-endian pixel pairs in internal RAM.
static inline void burst_stage(struct burst_cursor *c, uint32_t *dst,
                               unsigned words, const uint32_t lut[256]) {
  for (unsigned i = 0; i < words; i += 8) {
    const uint8_t *block = burst_block(c);
    for (unsigned j = 0; j < 8; j++) dst[i + j] = lut[block[j]];
  }
}

// Opaque Settings rows: expand straight from internal palette indices
// while the previous DMA block is in flight. Mirror each contiguous run
// for screenshot and dirty comparisons, never reading it back to send it.
static inline void burst_list(struct burst_cursor *c, uint32_t *dst, unsigned words,
                              const uint8_t *packed, const uint32_t lut[256], uint16_t *wire) {
  while (words) {
    if (!c->remaining) {
      c->next += 240 - c->width;
      c->remaining = c->width;
    }
    unsigned n = (unsigned)c->remaining < words ? (unsigned)c->remaining : words;
    const uint8_t *start = c->next;
    burst_stage(c, dst, n, lut);
    memcpy(wire + (start - packed) * 2, dst, n * sizeof(*dst));
    words -= n;
    dst += n;
  }
}

#ifdef CONFIG_SHUNIU_VECTOR
#include <zephyr/irq.h>
static bool vector_ok = true;
// Zephyr doesn't switch CP3's vector state. Borrow only Q0 with the local
// scheduler/normal IRQs masked for at most 4 blocks (128 bytes). Restore the
// exact CPENABLE mask, including any lazy FPU state, before unmasking.
static inline void vector_strip(uint32_t *dst, const uint16_t *src, unsigned blocks) {
  _Alignas(16) uint8_t saved[16];
  unsigned key = irq_lock(), mask;
  __asm__ volatile("rsr.cpenable %0" : "=a"(mask));
  __asm__ volatile("wsr.cpenable %0; rsync; st.qr q0, %1, 0"
                   :: "a"(mask | 8u), "a"(saved) : "memory");
  do {
    __asm__ volatile("ld.qr q0, %0, 0; st.qr q0, %1, 0; "
                     "ld.qr q0, %0, 16; st.qr q0, %1, 16"
                     :: "a"(src), "a"(dst) : "memory");
    src += 16;
    dst += 8;
  } while (--blocks);
  __asm__ volatile("ld.qr q0, %0, 0; wsr.cpenable %1; rsync"
                   :: "a"(saved), "a"(mask) : "memory");
  irq_unlock(key);
}
#endif

// Landscape swipes are a single full-width window. Every native row
// contains a suffix of the left page followed by a prefix of the right.
// Use the caller's cursor, so a replay always starts at the same row.
struct joined_rows {
  const uint16_t *left, *right;
  unsigned split; // pixel pairs on the left, 1..239
};
static inline void burst_join(const struct joined_rows *s, struct burst_cursor *c,
                              uint32_t *dst, unsigned words, const uint8_t *packed) {
  while (words) {
    if (!c->remaining) c->remaining = 240;
    unsigned x = 240 - c->remaining;
    bool first = x < s->split;
    unsigned n = (first ? s->split : 240) - x;
    if (n > words) n = words;
    int at = (int)(c->next - packed) + (first ? 240 : 0) - (int)s->split;
    const uint16_t *src = first ? s->left : s->right;
    memcpy(dst, src + at * 2, n * sizeof(*dst));
    c->next += n;
    c->remaining -= n;
    dst += n;
    words -= n;
  }
}

// A packed byte addresses two native pixels in the final RGB565 buffer.
static inline void burst_rgb_mode(struct burst_cursor *c, uint32_t *dst, unsigned words,
                                  const uint8_t *packed, const uint16_t *wire, bool vector) {
  // For the scalar RGB path copy complete contiguous runs. An animation
  // strip is usually one or two memcpy calls, not 32 tiny block copies.
  if (!vector) {
    while (words) {
      if (!c->remaining) {
        c->next += 240 - c->width;
        c->remaining = c->width;
      }
      unsigned n = (unsigned)c->remaining < words ? (unsigned)c->remaining : words;
      memcpy(dst, wire + (c->next - packed) * 2, n * sizeof(*dst));
      c->next += n;
      c->remaining -= n;
      dst += n;
      words -= n;
    }
    return;
  }
  for (unsigned i = 0; i < words; i += 8) {
    const uint8_t *block = burst_block(c);
    const uint16_t *src = wire + (block - packed) * 2;
#ifdef CONFIG_SHUNIU_VECTOR
    if (vector && !(((uintptr_t)(dst + i) | (uintptr_t)src) & 15u)) {
      unsigned extra = c->remaining / 8;
      if (extra > 3) extra = 3;
      if (extra > (words - i) / 8 - 1) extra = (words - i) / 8 - 1;
      vector_strip(dst + i, src, 1 + extra);
      c->next += extra * 8;
      c->remaining -= extra * 8;
      i += extra * 8;
      continue;
    }
#endif
    memcpy(dst + i, src, 32);
  }
}

static inline void burst_rgb(struct burst_cursor *c, uint32_t *dst, unsigned words,
                             const uint8_t *packed, const uint16_t *wire) {
#ifdef CONFIG_SHUNIU_VECTOR
  burst_rgb_mode(c, dst, words, packed, wire, vector_ok);
#else
  burst_rgb_mode(c, dst, words, packed, wire, false);
#endif
}
