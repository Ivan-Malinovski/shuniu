#pragma once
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
