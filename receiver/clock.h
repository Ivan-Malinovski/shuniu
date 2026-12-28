#pragma once
#include <stdint.h>
#include <stdbool.h>
static inline unsigned display_minutes(int now) {
  return now < 0 ? (-1 - now) % 1440 : now & 2047;
}
// Fixed columns, independent of the embedded printf configuration.
static inline void clock_text(char *dst, unsigned minutes) {
  unsigned h = minutes / 60, m = minutes % 60;
  dst[0] = '0' + h / 10;
  dst[1] = '0' + h % 10;
  dst[2] = ':';
  dst[3] = '0' + m / 10;
  dst[4] = '0' + m % 10;
  dst[5] = 0;
}

// Minutes, weekday, day and month occupy bits 0..22. Do not invent a date
// after sync expires: a minute-only host packet has neither seconds nor year.
#define CLOCK_ESTIMATE (1 << 23)
static inline bool estimated_time(int now) { return now >= 0 && (now & CLOCK_ESTIMATE); }
static inline int hold_time(int packed, int64_t age_ms) {
  if (age_ms < 75000) return packed;
  return CLOCK_ESTIMATE | (int)((display_minutes(packed) + age_ms / 60000) % 1440);
}
// Manual brightness is the daytime ceiling. Never raise a dimmer setting.
static inline int scheduled_light(int pct, int now) {
  if (now < 0 || pct <= 12) return pct;
  int m = display_minutes(now);
  if (m < 420 || m >= 1350) return 12;
  if (m >= 450 && m < 1320) return pct;
  int step = m < 450 ? m - 420 : 1350 - m;
  return 12 + ((pct - 12) * step + 15) / 30;
}
