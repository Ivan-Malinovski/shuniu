// RGB565 art in logical screen coordinates. No simulated LCD or HID state here.
static uint16_t rgb565(unsigned c) {
  return ((c >> 8) & 0xf800) | ((c >> 5) & 0x7e0) | ((c >> 3) & 31);
}
#include "header_fade.h"
struct sky_stop {
  int hour;
  unsigned top, rim, sun;
};
static struct sky_stop weather(int hour) {
  // The simulator fixture advances in whole local hours. The last stop loops.
  static const struct sky_stop stops[] = {
      {0, 0x101433, 0x584e89, 0xfff0cc},  {5, 0x211c4f, 0x986792, 0xffdfbc},
      {7, 0x685087, 0xffb375, 0xffecad},  {10, 0x2368a1, 0xa2e6e2, 0xfff1bc},
      {15, 0x327cb6, 0xc3ebed, 0xfff1b3}, {17, 0x625399, 0xffbb81, 0xffde90},
      {19, 0x472962, 0xff7963, 0xffc36e}, {21, 0x141838, 0x795b9f, 0xffefcf},
      {24, 0x101433, 0x584e89, 0xfff0cc},
  };
  const struct sky_stop *a = stops;
  while (a[1].hour <= hour)
    a++;
  unsigned t = (hour - a->hour) * 256 / (a[1].hour - a->hour);
  struct sky_stop sky = {hour, mix565(rgb565(a->top), rgb565(a[1].top), t),
                         mix565(rgb565(a->rim), rgb565(a[1].rim), t),
                         mix565(rgb565(a->sun), rgb565(a[1].sun), t)};
  sky.top = mix565(sky.top, display_color(4), 60);
  sky.rim = mix565(sky.rim, display_color(2), 26);
  return sky;
}
static void art_box(uint16_t *p, int x, int y, int w, int h, uint16_t color) {
  for (int j = MAX(0, y); j < MIN(CONTENT_END - 56, y + h); j++)
    for (int i = MAX(0, x); i < MIN(PANEL_W, x + w); i++)
      p[j * PANEL_W + i] = color;
}
// Use a stable spatial pattern for the little marks in the water. Only their
// highlights move, so a still frame never looks like television noise.
static unsigned fleck(unsigned n) {
  n = (n ^ (n >> 9)) * 0x9e3779b1u;
  return n ^ (n >> 16);
}
static void sky_light(uint16_t *p, int x, int y, int radius, uint16_t color,
                      int strength) {
  int rr = radius * radius;
  for (int j = MAX(0, y - radius); j < MIN(CONTENT_END - 56, y + radius); j++)
    for (int i = MAX(0, x - radius); i < MIN(PANEL_W, x + radius); i++) {
      int d = rr - (i - x) * (i - x) - (j - y) * (j - y);
      if (d > 0) {
        int a = d * 256 / rr;
        uint16_t *v = p + j * PANEL_W + i;
        *v = mix565(*v, color, strength * a * a / 65536);
      }
    }
}
static void lake(uint16_t *p, int line, int sx, struct sky_stop sky,
                 uint32_t ms) {
  int w = PANEL_W, depth = CONTENT_END - 56 - line;
  uint16_t deep = mix565(display_color(0), sky.top, 88);
  for (int j = 0; j < depth; j++) {
    int v = j * 256 / depth;
    int shimmer = abs((int)((ms / 115 + j * 3) % 18) - 9) - 4;
    int center = sx + shimmer + (int)(fleck(j) % 11) - 5;
    uint16_t row = mix565(sky.rim, deep, 74 + v * 2 / 3);
    for (int x = 0; x < w; x++) {
      int a = MAX(0, 86 - abs(x - center) * 2 - v / 6);
      p[(line + j) * w + x] = mix565(row, sky.sun, a);
    }
    if (j % 2 == 0) {
      unsigned seed = fleck(j + 13);
      int len = 4 + seed % 19 + (256 - v) / 12;
      art_box(p, center - len / 2, line + j, len, 1,
              mix565(row, sky.sun, 230 - v / 2));
      for (int k = 0; k < w / 42; k++) {
        seed = fleck(seed + k);
        int x = seed % w;
        art_box(p, x, line + j, 3 + (seed >> 10) % 21, 1,
                mix565(p[(line + j) * w + x], k % 3 ? sky.rim : deep, 42));
      }
    }
  }
}
static void jetty(uint16_t *p, int x, int y, uint16_t ink, uint16_t lamp,
                  uint32_t ms) {
  uint16_t edge = mix565(ink, lamp, 92);
  for (int i = x - 10; i > 0; i -= 42) {
    art_box(p, i, y - 3, 5, 24, ink);
    art_box(p, i, y - 3, 5, 1, edge);
  }
  art_box(p, 0, y, x, 5, ink);
  for (int i = x - 1; i > 0; i -= 16)
    art_box(p, i - 14, y, 14, 1, edge);
  // Small backlit cat on the end of the pier, watching the lake.
  int cx = x - 25;
  art_box(p, cx - 7, y - 9, 15, 9, ink);
  art_box(p, cx - 5, y - 14, 11, 7, ink);
  art_box(p, cx - 6, y - 19, 13, 7, ink);
  for (int j = 0; j < 4; j++) {
    art_box(p, cx - 6, y - 22 + j, 1 + j, 1, ink);
    art_box(p, cx + 6 - j, y - 22 + j, 1 + j, 1, ink);
  }
  art_box(p, cx + 6, y - 18, 1, 5, edge);
  art_box(p, cx - 12, y - 3, 9, 3, ink);
  int curl = abs((int)((ms / 200) % 10) - 5) / 2;
  art_box(p, cx - 14, y - 6 - curl, 3, 5 + curl, ink);
  art_box(p, cx - 16, y - 7 - curl, 4, 2, ink);
  int lx = x - 64;
  art_box(p, lx - 2, y - 29, 3, 29, ink);
  art_box(p, lx - 3, y - 28, 15, 2, ink);
  art_box(p, lx + 8, y - 28, 1, 7, ink);
  art_box(p, lx + 4, y - 22, 9, 12, ink);
  art_box(p, lx + 3, y - 22, 11, 2, ink);
  art_box(p, lx + 5, y - 20, 7, 8, lamp);
  art_box(p, lx + 7, y - 19, 3, 6, rgb565(0xfff2bf));
  sky_light(p, lx + 8, y - 16, 21, lamp, 90);
}
#include "winter.inc"
static void lakeside(uint16_t *p, int hour, uint32_t ms) {
  int w = PANEL_W, base = CONTENT_END - 56;
  bool compact = !TALL && tray, night = light_at(hour) == NIGHT;
  int line = base - (TALL ? (tray ? 63 : 101) : compact ? 23 : 53);
  int cx = TALL ? 209 : 389;
  int sx =
      (TALL ? 55 : 241) + (night ? (hour + 4) % 10 : hour - 6) * (TALL ? 5 : 4);
  int arc = night ? abs((hour + 4) % 10 - 5) : abs(hour - 13);
  int sy = line -
           (TALL      ? 70
            : compact ? 46
                      : 78) +
           arc * (TALL      ? 7
                  : compact ? 4
                            : 8);
  struct sky_stop sky = weather(hour);
  uint16_t ink = display_color(0), lamp = rgb565(0xffad48);
  int radius = compact ? 10 : 15;
  // A warm band of light at the water's edge; leave the clock sky quiet.
  for (int y = 0; y < line; y++) {
    int t = y * 256 / line;
    uint16_t color = mix565(sky.top, sky.rim, t * t / 256);
    if (t > 210)
      color = mix565(color, sky.sun, (t - 210) * (night ? 1 : 2));
    art_box(p, 0, y, w, 1, color);
  }
  if (night)
    for (int i = 0; i < 80; i++) {
      int x = fleck(i) % w, y = 2 + fleck(i + 131) % (line - 6);
      if (y > 36 && y < (TALL ? 155 : 118) && (TALL || x < 225))
        continue;
      int pulse = abs((int)((i * 17 + ms / 160) % 28) - 14);
      uint16_t c = mix565(sky.rim, sky.sun, 214 - pulse * 13);
      int r = i % 5 ? 1 : 2;
      art_box(p, x, y, r, r, c);
      if (i % 13 == 0) {
        art_box(p, x - 2, y, 5, 1, c);
        art_box(p, x, y - 2, 1, 5, c);
      }
    }
  sky_light(p, sx, sy, radius * 5, sky.sun, night ? 45 : 100);
  sky_light(p, sx, sy, radius * 2, sky.sun, 80);
  for (int j = -radius; j <= radius; j++)
    for (int i = -radius; i <= radius; i++) {
      if (i * i + j * j > radius * radius ||
          (night &&
           (i - 6) * (i - 6) + (j + 5) * (j + 5) < radius * radius - 18))
        continue;
      art_box(p, sx + i, sy + j, 1, 1, sky.sun);
    }
  // Long bands of cirrus with a narrow illuminated underside.
  for (int i = 0; i < 6; i++) {
    int x = (i * 107 + 36 + ms / (112 + i * 17)) % (w + 120) - 120;
    int y = 54 + (i * 37) % (line - 64);
    uint16_t c = mix565(p[y * w + MAX(0, x)], sky.sun, night ? 20 : 61);
    int len = 52 + fleck(i) % 61;
    art_box(p, x, y, len, 2, c);
    art_box(p, x + len / 4, y - 3, len / 2, 3, c);
    art_box(p, x + len / 3, y - 5, len / 5, 2, c);
    art_box(p, x + len / 2, y + 2, len / 2, 1,
            mix565(c, sky.sun, night ? 14 : 48));
  }
  int ground = base - (compact ? 6 : 14);
  lake(p, line, sx, sky, ms);
  // Far bank breaks into small, low islands. Clear the sun's reflection.
  for (int i = 0; i < 48; i++) {
    int x = fleck(i + 63) % w, h = 2 + fleck(i + 8) % 6;
    if (abs(x - sx) < 54)
      continue;
    uint16_t shade = mix565(sky.rim, ink, 96 + i % 3 * 16);
    art_box(p, x - 14, line - h / 2, 29, h / 2 + 1, shade);
    art_box(p, x - 7, line - h, 16, h, shade);
    art_box(p, x - 13, line + 2, 24, 1, shade);
  }
  for (int j = 0; j < base - ground + 4; j++) {
    int x = cx - 58 - MIN(j, 7) * 4;
    art_box(p, x, ground - 4 + j, w - x, 1,
            j < 3 ? mix565(ink, sky.rim, 92) : ink);
  }
  // The garden is clustered at the right edge, never across the time.
  for (int i = 0; i < 26; i++) {
    int x = cx - 65 + fleck(i + 18) % 155, h = 4 + fleck(i + 4) % 11;
    art_box(p, x, ground - h, 2, h, ink);
    if (i % 4 == 0)
      art_box(p, x - 1, ground - h, 3, 2, sky.sun);
  }
  jetty(p,
        TALL      ? 83
        : compact ? 212
                  : 153,
        base - (compact ? 7 : 14), ink, lamp, ms);
  base = ground;
  uint16_t snow = mix565(sky.sun, display_color(1), 100);
  // Log cabin, light in the panes and a slowly rising, wind-bent plume.
  uint16_t wood = mix565(ink, display_color(7), 112);
  for (int i = 0; i < 5; i++) {
    int age = (int)((ms / 150 + i * 7) % 35);
    int x = cx + 17 + age / 4 + (age / 6) % 3, y = base - 68 - age;
    if (y >= 0)
      art_box(p, x, y, 5 + age / 5, 3,
              mix565(p[y * w + x], snow, 150 - 3 * age));
  }
  art_box(p, cx - 35, base - 37, 70, 37, wood);
  for (int j = 4; j < 35; j += 5)
    art_box(p, cx - 35, base - j, 70, 1, mix565(wood, ink, 90));
  art_box(p, cx + 16, base - 65, 9, 25, ink);
  art_box(p, cx + 14, base - 66, 13, 3, snow);
  for (int j = 0; j < 11; j++) {
    int r = 5 + j * 4;
    art_box(p, cx - r, base - 61 + j * 3, r * 2, 6, ink);
    art_box(p, cx - r, base - 63 + j * 3, r * 2, 4, snow);
    art_box(p, cx - r + 6, base - 63 + j * 3, 2 * r - 12, 4,
            mix565(wood, ink, 96));
    if (j > 2)
      art_box(p, cx - r + 7, base - 63 + j * 3, 2 * r - 14, 1, wood);
  }
  art_box(p, cx - 4, base - 47, 8, 7, lamp);
  art_box(p, cx - 1, base - 47, 2, 7, ink);
  art_box(p, cx - 7, base - 24, 14, 24, ink);
  art_box(p, cx + 2, base - 12, 2, 2, lamp);
  for (int x = cx - 21; x <= cx + 21; x += 42) {
    art_box(p, x - 9, base - 26, 18, 18, ink);
    art_box(p, x - 7, base - 24, 14, 14, night ? lamp : sky.sun);
    art_box(p, x - 1, base - 24, 2, 14, wood);
    art_box(p, x - 7, base - 18, 14, 2, wood);
    art_box(p, x - 10, base - 9, 20, 2, snow);
  }
  // Keep the sky continuous across the clock. Only the very top of the
  // sky fades towards ink, evenly across the width, for the status icons.
  for (int y = 0; y < 46; y++) {
    int fade = (46 - y) * (46 - y) / 14;
    for (int x = 0; x < w; x++)
      p[y * w + x] = mix565(p[y * w + x], ink, fade);
  }
}

static void landscape_draw(uint16_t *out, const uint8_t *src, int hour, uint32_t ms) {
  if (landscape == WINTER)
    winter(out, src, hour);
  else
    lakeside(out, hour, ms);
}
