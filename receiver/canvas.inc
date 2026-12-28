// Shared by the real panel and native simulator. No device I/O.
#include "dirty.h"
static struct tile_cache cache;
static _Alignas(4) uint8_t pixels[480 * 272 / 2];
static const uint16_t palette[16] = {THEME_PALETTE, 0x0000, 0xffff,
                                     0xad55,        0xc488, 0xfdfd,
                                     0xd42b,        0xf249, 0xfe29};
// Only map semantic colors at output; native sprite shades stay unchanged.
#if defined(CONFIG_SHUNIU_COLOUR) || defined(SHUNIU_SIMULATOR)
#define SHUNIU_FACES
#endif
#include "themes/registry.inc"
#ifdef SHUNIU_FACES
#include "themes/assets.inc"
#endif
static uint16_t display_color(unsigned slot) {
  return slot < 8 ? current_theme()->colors[slot] : palette[slot];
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
// Optional logical viewport [top, bottom), before rotation. Zero disables it.
static int clip_top, clip_bottom;
static void box(int x, int y, int w, int h, uint16_t rgb) {
  if (clip_bottom) {
    int bottom = MIN(y + h, clip_bottom);
    y = MAX(y, clip_top);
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
#ifdef SHUNIU_FACES
    // Preserve the 12px advance, all hit targets and the built-in icon glyphs.
    if (scale == 2 && custom_face() && ch >= 32 && ch < 96) {
      const uint8_t *mask = face_letters + (ch - 32) * 12;
      for (int j = 0; j < 12; j++) {
        unsigned row = mask[j];
        for (int i = 0; i < 8; i++) {
          if (!(row & BIT(7-i))) continue;
          int first = i;
          while (i < 7 && (row & BIT(6-i))) i++;
          box(x + 2 + first, y + j + 1, i - first + 1, 1, color);
        }
      }
      continue;
    }
#endif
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
