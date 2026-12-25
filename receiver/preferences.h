#pragma once
#include <stdbool.h>
#include <stdint.h>
// Byte-only storage; change the NVS key when the schema changes.
struct preferences {
  uint8_t light, timeout, theme, still, hidden;
};
static const uint8_t lights[] = {100, 55, 20};
static const uint8_t minutes[] = {10, 30, 0, 1, 5};
static bool prefs_valid(struct preferences p) {
  return p.light < 3 && p.timeout < 5 && p.theme < 3 && p.still < 2 &&
         !(p.hidden & ~62u);
}
static inline bool valid_angles(unsigned mask) { return mask && mask < 16; }
static inline uint8_t next_angle(uint8_t current, unsigned mask) {
  for (int step = 1; step <= 4; step++) {
    uint8_t candidate = (current + step) % 4;
    if (mask & (1u << candidate))
      return candidate;
  }
  return current;
}
static inline int menu_pitch(bool tall, bool four) {
  return four ? (tall ? 105 : 108) : (tall ? 70 : 72);
}
static int menu_hit(bool tall, int x, int y, bool four) {
  if (y < 44)
    return x >= (tall ? 180 : 388) ? 20 : -1;
  int pitch = menu_pitch(tall, four);
  int column = !tall && x >= 240;
  int dy = y - (tall ? 56 : 48), dx = x - (column ? 244 : 10);
  if (dy < 0 || dy >= pitch * (four ? 4 : 6) / (tall ? 1 : 2) || dy % pitch >= pitch - 6 ||
      dx < 0 || dx >= (tall ? 252 : 226))
    return -1;
  return 21 + dy / pitch * (tall ? 1 : 2) + column;
}

// The legacy display1 record still stores a preset index. Save fine adjustments
// separately so a rollback can still read theme, timeout and hidden pages.
static uint8_t brightness = 100;
static inline int light_span(bool tall) { return tall ? 212 : 186; }
static inline bool light_hit(bool tall, int x, int y) {
  int top = tall ? 56 : 48;
  return x >= 10 && x < (tall ? 262 : 236) && y >= top + 26 && y < top + (tall ? 64 : 66);
}
static inline uint8_t light_value(bool tall, int x) {
  int span = light_span(tall);
  if (x <= 30) return 5;
  if (x >= 30 + span) return 100;
  return 5 + ((x - 30) * 95 + span / 2) / span;
}
static inline int light_x(bool tall, int pct) {
  return 30 + ((pct - 5) * light_span(tall) + 47) / 95;
}

// Logical coordinates: the left edge follows the display rotation.
static inline bool settings_edge(int x) { return x < 24; }
static inline bool settings_back(int x, int dx, int dy) {
  // First reports can land well inside the bezel during fast swipes.
  int distance = x < 72 ? 30 : 55;
  return dx >= distance && dx * 2 >= 3 * (dy < 0 ? -dy : dy);
}
static inline int speed_y(bool tall) { return tall ? 272 : 171; }
static inline unsigned speed_at(int width, int x) {
  int span = width - 84;
  if (x < 42 + span/4) return 0;
  return x < 42 + span*3/4 ? 1 : 2;
}
// Storage order is historical. Keep the screen-off slider monotonic.
static const uint8_t timeout_steps[] = {3, 4, 0, 1, 2};
static inline unsigned timeout_at(bool tall, int x) {
  int span = light_span(tall);
  if (x <= 30) return timeout_steps[0];
  if (x >= 30 + span) return timeout_steps[4];
  return timeout_steps[((x - 30)*4 + span/2)/span];
}
static inline bool timeout_hit(bool tall, int x, int y) {
  int cy = tall ? 240 : 164;
  return !settings_edge(x) && x < (tall ? 262 : 236) && y >= cy-21 && y <= cy+20;
}
