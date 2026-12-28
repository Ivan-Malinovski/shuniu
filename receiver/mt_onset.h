// SPDX-License-Identifier: MIT
#pragma once
#include "multitouch.h"

// One native USB contact. No coordinates or directions retained. Match the
// original timestamp carried through the queue, not the current submit time.
enum { ONSET_STEPS = 7 };
struct mt_onset {
  uint32_t tag[1 + ONSET_STEPS];
  uint16_t samples, delay[2];
  uint8_t step[ONSET_STEPS], sample[ONSET_STEPS];
  uint8_t changes, completed;
  bool held, mixed;
};
// Caller has verified a single, unchanged tracking ID.
static inline unsigned onset_step(const struct mt_report *prev, const struct mt_report *next,
                                  unsigned mask, int gain) {
  int id = __builtin_ctz(mask);
  int dx = next->finger[id].x - prev->finger[id].x;
  int dy = next->finger[id].y - prev->finger[id].y;
  if (dx < 0) dx = -dx;
  if (dy < 0) dy = -dy;
  return (dx > dy ? dx : dy) / gain;
}
static inline void onset_sample(struct mt_onset *s, const struct mt_report *prev,
                                const struct mt_report *next, uint32_t cycles, int gain) {
  unsigned mask = mt_mask(next);
  if (!mask) { s->held = false; return; }
  if (!s->held) *s = (struct mt_onset){.held = true, .tag = {cycles}};
  if (s->mixed || (mask & (mask - 1)) || (s->samples && mask != mt_mask(prev))) {
    s->mixed = true;
    return;
  }
  if (s->samples < UINT16_MAX) ++s->samples;
  if (s->samples == 1 || s->changes == ONSET_STEPS) return;
  unsigned step = onset_step(prev, next, mask, gain);
  if (!step) return;
  unsigned i = s->changes++;
  s->tag[i+1] = cycles;
  s->step[i] = step > 255 ? 255 : step;
  s->sample[i] = s->samples > 255 ? 255 : s->samples;
}
static inline void onset_done(struct mt_onset *s, uint32_t cycles, uint16_t delay) {
  if (!s->samples || s->mixed || !cycles) return;
  for (unsigned i = 0; i <= s->changes; ++i) {
    if (s->tag[i] != cycles || (s->completed & (1u << i))) continue;
    s->completed |= 1u << i;
    if (i < 2) s->delay[i] = delay;
    break;
  }
}

// Compare the first movement with a restart in the SAME unbroken contact.
// A long USB / sampler gap is not evidence that the finger was stationary.
struct mt_restart {
  struct mt_onset burst;
  uint32_t last_change, last_read;
  uint16_t still, travel, captured_still;
  uint8_t gaps;
  bool confirmed;
};
static inline void restart_sample(struct mt_restart *r, const struct mt_onset *start,
                                  const struct mt_report *prev, const struct mt_report *next,
                                  uint32_t cycles, int gain, uint32_t pause, uint32_t max_gap) {
  if (!start->held || start->mixed) return;
  if (start->samples == 1) {
    *r = (struct mt_restart){.last_read = cycles, .last_change = cycles};
    return;
  }
  if (r->confirmed) {
    onset_sample(&r->burst, prev, next, cycles, gain);
    return;
  }
  unsigned step = onset_step(prev, next, mt_mask(next), gain);
  if (cycles - r->last_read > max_gap) {
    if (r->gaps < UINT8_MAX) ++r->gaps;
    r->still = 0;
    r->last_change = cycles;
  }
  r->last_read = cycles;
  if (!step) {
    if (r->still < UINT16_MAX) ++r->still;
    return;
  }
  // Require actual movement before the pause, not just touchdown jitter.
  // Keep the longest continuously sampled quiet interval ending in movement
  // as a diagnostic candidate. A strict restart always supersedes it.
  uint32_t span = cycles - r->last_change;
  bool strict = r->still >= 20 && span >= pause;
  if (r->travel >= 8 && r->still &&
      (strict || !r->burst.changes || span > r->burst.tag[1] - r->burst.tag[0])) {
    r->captured_still = r->still;
    r->confirmed = strict;
    r->burst = (struct mt_onset){.held = true, .samples = 1, .tag = {r->last_change}};
  }
  if (r->captured_still) onset_sample(&r->burst, prev, next, cycles, gain);
  if (r->confirmed) return;
  if (r->travel < 8) r->travel += step;
  r->last_change = cycles;
  r->still = 0;
}
