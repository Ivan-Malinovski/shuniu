// Native pixel art. The left sky stays uninterrupted behind the clock.
static void fir(int x, int y, int h) {
  box(x - 2, y - h, 4, h, BG);
  for (int n = 0; n < 6; n++)
    box(x - 2 - n * 3, y - h + n * 5, 4 + n * 6, 7, BG);
}
// Staggered sky points in portrait. Use the same positions with the tray
// open, cropping the lower rows before they touch the chimney or treetops.
static void portrait_snow(int ground) {
  static const uint8_t flakes[][2] = {
      {23, 12},   {99, 22},   {174, 8},   {235, 29},  {57, 48},   {136, 59},
      {201, 47},  {15, 80},   {91, 87},   {165, 99},  {251, 72},  {49, 112},
      {122, 128}, {213, 116}, {77, 151},  {181, 139}, {244, 162}, {20, 173},
      {139, 182}, {99, 203},  {202, 195}, {55, 215},  {255, 222}};
  for (unsigned i = 0; i < ARRAY_SIZE(flakes); i++) {
    int x = flakes[i][0], y = 146 + flakes[i][1];
    if (y >= ground - 70 || (x >= 153 && x <= 181 && y >= ground - 105))
      continue;
    int size = i % 5 == 2 ? 3 : 2;
    box(x, y, size, size, i % 7 == 3 ? AMBER : DIM);
  }
}
// Local civil time, not astronomical sunrise. An absent clock keeps a quiet night.
enum light_phase { NIGHT, DAWN, DAY, SUNSET };
static enum light_phase light_at(int hour) {
  return hour < 6 || hour >= 20 ? NIGHT : hour < 8 ? DAWN : hour < 17 ? DAY : SUNSET;
}
static void sky_disc(int x, int y, bool moon) {
  for (int i = -4; i <= 4; i++) {
    int half = 9 - i * i / 3;
    box(x - half, y + 2 * i, 2 * half, 2, moon ? INK : AMBER);
    if (moon && i < 3) box(x - half + 5, y + 2 * i, 2 * half - 4, 2, TILE);
  }
}
static void scenery(int ground, int hour) {
  enum light_phase light = light_at(hour);
  int cx = TALL ? 146 : 368;
  int band = ground - (TALL ? 99 : 25);
  int horizon = light == DAY ? MINT : light == DAWN ? AMBER : light == SUNSET ? DUSK : SKY;
  box(0, 39, PANEL_W, band - 39, TILE);
  box(0, band, PANEL_W, ground - band, horizon);
  if (light == NIGHT) {
    if (TALL) portrait_snow(ground);
    else for (int i = 1; i <= 38; i++) {
      int x = (i * 163) % PANEL_W, y = 40 + (i * i * 31 + 17 * i) % (ground - 43);
      if (x > 215) box(x, y, i % 6 ? 2 : 3, 2, i % 5 ? DIM : AMBER);
    }
  } else {
    // Stacked bands of light, below the date even with the controls open.
    int glow = TALL || !tray ? 8 : 1;
    box(0, band - glow, PANEL_W, glow, light == DAY ? SKY : light == DAWN ? DUSK : AMBER);
    for (int i = 0; i < 3; i++) {
      int x = (TALL ? 30 : 236) + i * 13, y = band - 24 - (i == 1 ? 6 : 0);
      box(x, y, 4, 2, INK);
      box(x + 4, y + 2, 2, 2, INK);
      box(x + 6, y, 4, 2, INK);
    }
  }
  int step = light == NIGHT ? (hour + 4) % 10 : hour - 6;
  int x = (TALL ? 24 : 232) + step * (!TALL && tray ? 14 : 16);
  int y = (TALL ? 158 : 54) + abs(6 - step) * (TALL && tray ? 1 : 3);
  if (!TALL && tray && x >= 372) x += 42;
  sky_disc(x, y, light == NIGHT);
  for (int x = 0; x < PANEL_W; x += 4) {
    int h = 6 + abs((x % 96) - 48) / 4 + (x * 19 % 11) / 3;
    box(x, ground - h, 4, h, light == SUNSET ? SKY : DUSK);
  }
  fir(cx - 92, ground, 42);
  fir(cx - 69, ground, 60);
  fir(cx - 49, ground, 34);
  fir(cx + 52, ground, 44);
  fir(cx + 76, ground, 63);
  fir(cx + 94, ground, 49);
  box(cx - 34, ground - 36, 68, 36, SKY);
  box(cx + 16, ground - 65, 8, 24, BG);
  for (int i = 0; i < 10; i++) {
    box(cx - 6 - i * 4, ground - 61 + i * 3, 12 + i * 8, 6, BG);
    box(cx - 6 - i * 4, ground - 63 + i * 3, 12 + i * 8, 3, INK);
  }
  box(cx - 7, ground - 24, 14, 24, BG);
  box(cx + 2, ground - 13, 2, 2, AMBER);
  for (int k = -1; k <= 1; k += 2) {
    int x = cx + k * 20 - 7;
    box(x, ground - 25, 14, 14, light == DAY ? MINT : AMBER);
    box(x + 6, ground - 25, 2, 14, BG);
    box(x, ground - 19, 14, 2, BG);
  }
  box(0, ground, PANEL_W, 3, DIM);
}

#ifdef CONFIG_ESP_SPIRAM
#include <zephyr/multi_heap/shared_multi_heap.h>
#include "scene_cache.h"
static void cached_scenery(int ground, int hour) {
  static uint8_t *background;
  static bool attempted;
  static int cached_hour = -2, cached_turn, cached_ground;
  if (!attempted) {
    attempted = true;
    background = shared_multi_heap_aligned_alloc(SMH_REG_ATTR_EXTERNAL, 32, sizeof pixels);
  }
  // Translated frames are clipped; never cache a partial background.
  if (!background || content_dx) { scenery(ground, hour); return; }
  int x = 0, y = 39, w = PANEL_W, h = ground + 3 - y;
  native_rect(turn, &x, &y, &w, &h);
  if (hour == cached_hour && turn == cached_turn && ground == cached_ground) {
    scene_copy(pixels, background, x, y, w, h);
    touch_rect(&cache, x, y, w, h);
  } else {
    scenery(ground, hour);
    memcpy(background, pixels, sizeof pixels);
    cached_hour = hour;
    cached_turn = turn;
    cached_ground = ground;
  }
}
#else
#define cached_scenery scenery
#endif

static bool living_hearth(int ground, int now, bool redraw) {
  static int last_hour = -2, last_frame = -1;
  int hour = now > 0 ? (now & 2047) / 60 : -1;
  int frame = prefs.still ? 0 : (k_uptime_get_32() / (supply.portable ? 1800u : 900u)) % 8;
  bool changed = redraw || hour != last_hour;
  if (changed) cached_scenery(ground, hour);
  if ((changed || last_frame != frame) && light_at(hour) != DAY) {
    // Reserved sky patch above the chimney, above trees and below the date.
    int x = (TALL ? 146 : 368) + 13;
    // Portrait has a taller horizon: restore that colour behind the plume.
    int bg = !TALL ? TILE : light_at(hour) == DAWN ? AMBER :
             light_at(hour) == SUNSET ? DUSK : SKY;
    box(x, ground - 95, 22, 30, bg);
    static const int drift[] = {0, 1, 2, 1, 0, -1, -2, -1};
    for (int i = 0; i < 5; i++)
      box(x + 4 + i + drift[(frame + i) % 8], ground - 70 - i * 6,
          5 + i, 3, DIM);
  }
  last_hour = hour;
  last_frame = frame;
  return changed;
}
