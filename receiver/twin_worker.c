// SPDX-License-Identifier: MIT
// Freestanding, call0-only processor. No kernel, library, flash or PSRAM access.
#define ORBIT_PRODUCER
#ifdef __XTENSA__
#define ORBIT_CONST __attribute__((section(".dram1.twin")))
#endif
#include "twin.h"
static unsigned index_out, used;
static void publish(void) {
  twin.ring[index_out % TWIN_SLOTS].used = used;
  used = 0;
  atomic_store_explicit(&twin.write, ++index_out, memory_order_release);
  while (index_out - atomic_load_explicit(&twin.read, memory_order_acquire) == TWIN_SLOTS) {}
}
static void orbit_emit(const struct orbit_face *f) {
  twin.ring[index_out % TWIN_SLOTS].faces[used++] = *f;
  if (used == TWIN_BATCH) publish();
}
// Full-width landscape and cropped portrait both feed the same DMA pipeline.
// A published strip stays owned by the display until the last SPI clock.
static void expand(void) {
  const uint8_t *src = twin.canvas;
  const uint32_t *lut = twin.palette;
  unsigned remaining = twin.width * twin.height, row = twin.width;
  for (unsigned i = 0; remaining; ++i) {
    while (i - atomic_load_explicit(&twin.read, memory_order_acquire) == TWIN_LINES) {}
    uint32_t *dst = twin.line[i % TWIN_LINES];
    unsigned n = remaining < TWIN_WORDS ? remaining : TWIN_WORDS;
    remaining -= n;
    while (n) {
      unsigned run = n < row ? n : row;
      for (unsigned k = 0; k < run; k += 4) {
        dst[k] = lut[src[k]];
        dst[k+1] = lut[src[k+1]];
        dst[k+2] = lut[src[k+2]];
        dst[k+3] = lut[src[k+3]];
      }
      n -= run;
      src += run;
      dst += run;
      row -= run;
      if (!row && (n || remaining)) {
        src += 240 - twin.width;
        row = twin.width;
      }
    }
    atomic_store_explicit(&twin.write, i + 1, memory_order_release);
  }
}
// Two packed bytes become a logical four-pixel word. CPU0 can copy the
// previous block into the external slot plane while CPU1 decodes this one.
static void unpack(void) {
  const uint8_t *src = twin.canvas;
  unsigned words = twin.width * twin.height / 2;
  unsigned turn = twin.angle, row = twin.first, x = 0;
  unsigned at = row * 240;
  for (unsigned i = 0; words; ++i) {
    while (i - atomic_load_explicit(&twin.read, memory_order_acquire) == TWIN_LINES) {}
    uint32_t *dst = twin.line[i % TWIN_LINES];
    unsigned n = words < TWIN_WORDS ? words : TWIN_WORDS;
    if (turn & 1) {
      // A portrait row crosses physical rows. The packed column (and
      // nibble) stays fixed for all four pixels of each output word.
      for (unsigned k = 0; k < n; ++k) {
        unsigned col = turn == 1 ? 479 - row : row;
        int y = turn == 1 ? (int)x : 271 - (int)x;
        int base = y * 240 + (int)(col / 2), step = turn == 1 ? 240 : -240;
        unsigned v = src[base] | ((unsigned)src[base+step] << 8) |
                     ((unsigned)src[base+2*step] << 16) | ((unsigned)src[base+3*step] << 24);
        dst[k] = (v >> ((col & 1) * 4)) & 0x0f0f0f0fu;
        x += 4;
        if (x == 272) { x = 0; ++row; }
      }
    } else for (unsigned k = 0; k < n; ++k, at += 2) {
      unsigned pos = turn ? 480*272/2 - 2 - at : at;
      unsigned a = src[pos], b = src[pos+1];
      unsigned v = (a & 15) | ((a & 240) << 4) | ((b & 15) << 16) | ((b & 240) << 20);
      dst[k] = turn ? __builtin_bswap32(v) : v;
    }
    words -= n;
    atomic_store_explicit(&twin.write, i + 1, memory_order_release);
  }
}
void twin_worker(void) {
  unsigned prior = 0;
#ifdef __XTENSA__
  unsigned prid;
  __asm__ volatile("rsr.prid %0" : "=r"(prid));
  if (!(prid & (1u << 13))) for (;;) {}
#endif
  atomic_store_explicit(&twin.ready, 1, memory_order_release);
  for (;;) {
    unsigned seq = atomic_load_explicit(&twin.request, memory_order_acquire);
    if (seq == prior) continue;
#ifndef __XTENSA__
    if (!seq) return;
#endif
    prior = seq;
    if (twin.width) {
      if (twin.palette) expand();
      else unpack();
      atomic_store_explicit(&twin.done, seq, memory_order_release);
      continue;
    }
    index_out = 0;
    struct twin_pose p = twin.pose;
    struct orbit_scene scene = {.size = p.size};
    orbit_render(&scene, p.yaw, 46, p.phase, p.left, p.right, p.silver, p.blink, 0);
    publish();
    atomic_store_explicit(&twin.done, seq, memory_order_release);
  }
}
