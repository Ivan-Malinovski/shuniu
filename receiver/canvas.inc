// Shared by the real panel and native simulator. No device I/O.
#include "dirty.h"
static struct tile_cache cache;
static _Alignas(4) uint8_t pixels[480 * 272 / 2];
static const uint16_t palette[16] = {THEME_PALETTE, 0x0000, 0xffff,
                                     0xad55,        0xc488, 0xfdfd,
                                     0xd42b,        0xf249, 0xfe29};
// Only map semantic colors at output; native sprite shades stay unchanged.
static uint16_t display_color(unsigned slot) {
  static const uint16_t variants[2][8] = {
    {0x08e4,0xe7bf,0x672f,0x6e9f,0x11a7,0xa658,0x5413,0xfb51},
    {0x1905,0xff3f,0xb6df,0xfcf6,0x31aa,0xe5dc,0x9356,0xf34f},
  };
  return prefs.theme && slot < 8 ? variants[prefs.theme-1][slot] : palette[slot];
}
static void mirror(int x, int y, int w, int h, uint16_t rgb) {

  unsigned color = 0;
  while (color < ARRAY_SIZE(palette) && palette[color] != rgb)
    color++;
  if (color == 16)
    color = 0;
  for (int row = y; row < y + h; row++) {
    uint8_t *p = &pixels[(row * 480 + x) / 2];
    int n = w;
    if (x & 1) {
      *p = (*p & 15) | (color << 4);
      p++;
      n--;
    }
    if (n >= 2) memset(p, color * 17, n / 2);
    if (n & 1)
      p[n / 2] = (p[n / 2] & 240) | color;
  }
}
static int content_dx;
// Logical-coordinate clip, enabled only while rolling the Home footer.
static int footer_clip;
static void box(int x, int y, int w, int h, uint16_t rgb) {
  if (footer_clip) {
    int bottom = MIN(y + h, footer_clip + 16);
    y = MAX(y, footer_clip);
    h = bottom - y;
    if (h <= 0) return;
  }
  if (content_dx) {
    x += content_dx;
    int right = MIN(PANEL_W, x + w);
    x = MAX(0, x);
    w = right - x;
    if (w <= 0)
      return;
  }
  native_rect(turn, &x, &y, &w, &h);
  if (x < 0 || y < 0 || w <= 0 || h <= 0 || x + w > 480 || y + h > 272)
    return;
  mirror(x, y, w, h, rgb);
  touch_rect(&cache, x, y, w, h);
}
#include "lettering.h"
static void text(int x, int y, const char *s, int scale, int color) {
  for (; *s; s++, x += 6 * scale) {
    unsigned ch = (unsigned char)*s;
    if (ch >= ARRAY_SIZE(glyphs))
      continue;
    // One rectangle per horizontal run. At the viewport edge retain the
    // original per-cell rejection rule (slides clip after translation).
    bool inside = content_dx || (x >= 0 && x + 5 * scale <= PANEL_W);
    for (int j = 0; j < 7; j++) {
      unsigned row = glyphs[ch][j];
      for (int i = 0; row && i < 5; i++) {
        if (!(row & BIT(4 - i))) continue;
        int first = i;
        while (inside && i < 4 && (row & BIT(3 - i))) i++;
        box(x + first * scale, y + j * scale, (1 + i - first) * scale, scale, color);
      }
    }
  }
}
