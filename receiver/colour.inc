// Both targets render from the logical packed canvas, never from an already
// smoothed image. Keep art, glyph coverage and transparent status ink identical.
#include "scenery.inc"
#include "themes/faces.inc"
static bool colour_home(void) {
  return page == PAGE_HOME && !ambient && !menu && !timer_celebrating();
}
// Give bitmap corners partial coverage without blurring one-pixel stems,
// straight edges or the clock. Read all neighbors from the unmodified source.
static uint16_t soften(const uint8_t *slots, int at, int w, uint16_t tile) {
  const uint8_t *s = slots + at;
  uint16_t c = display_color(*s);
  if (*s >= 8 || (s[-1] == *s && s[1] == *s))
    return c; // sprite ink or a horizontal interior: no corner can match
  int coverage = 0;
  uint16_t edge = c;
  for (int dy = -w; dy <= w; dy += 2 * w)
    for (int dx = -1; dx <= 1; dx += 2) {
      if (s[dx] == *s || s[dx] != s[dy] || s[-dx] != *s || s[-dy] != *s)
        continue;
      if (s[dx + dy] != *s && s[dx + dy] != s[dx])
        continue;
      edge = s[dx] == 4 ? tile : display_color(s[dx]);
      coverage = s[dx + dy] == *s ? 78 : 42;
    }
  return coverage ? mix565(c, edge, coverage) : c;
}
// Partial updates outside Home include a one-pixel source halo for smoothing.
static void colour_rows(uint16_t *out, uint8_t *slots, unsigned hour, uint32_t ms,
                        int first, int end, int x0, int x1) {
  int w = PANEL_W, h = PANEL_H;
  bool home = colour_home(), aa = use_aa();
  bool dashboard = !menu && !ambient && !timer_celebrating();
  // Unpack a halo around the output. Four-pixel groups preserve aligned
  // stores in landscape and include both neighbours of every smoothed edge.
  int from = x0 ? (x0 - 1) & ~3 : 0, to = MIN(w, (x1 + 4) & ~3);
  int begin = MAX(0, first - 1), stop = MIN(h, end + 1);
#ifdef CONFIG_SHUNIU_TWIN
  if (!from && to == w && twin_slots(slots, begin, stop)) begin = stop;
#endif
  for (int y = begin; y < stop; y++) {
    if (!turn) {
      // Native landscape: unpack once per pair instead of transforming
      // each pixel separately. A single word store avoids PSRAM byte writes.
      for (int x = from; x < to; x += 4) {
        unsigned lo = pixels[y * 240 + x / 2], hi = pixels[y * 240 + x / 2 + 1];
        uint8_t four[] = {lo & 15, lo >> 4, hi & 15, hi >> 4};
        memcpy(slots + y * 480 + x, four, 4);
      }
      continue;
    }
    for (int x = from; x < to; x++) {
      int a = x, b = y, u = 1, v = 1;
      native_rect(turn, &a, &b, &u, &v);
      slots[y * w + x] = pixels[b * 240 + a / 2] >> ((a & 1) * 4) & 15;
    }
  }
  bool themed = home && custom_face();
  if (themed) {
    draw_face(out, ms);
    memcpy(header_sky()->rgb, out, w * HEADER_ROWS * sizeof(*out));
  } else if (home && landscape == WINTER && end <= HEADER_ROWS) {
    // Restore bare sky underneath changing header text, never old ink.
    memcpy(out + first*w, header_sky()->rgb + first*w, (end-first)*w*sizeof(*out));
  } else if (home && first < CONTENT_END - 56) {
    // Other UI changes can force composition between scenery updates.
    if (supply.portable) ms -= ms % 500u;
    landscape_draw(out, slots, hour % 24, prefs.still ? 0 : ms);
    memcpy(header_sky()->rgb, out, w * HEADER_ROWS * sizeof(*out));
  }
  // Use the receiver's actual clock, date and timer ink over the new sky.
  bool timer = timer_stamp() != 0;
  int scale = TALL ? 8 : timer && tray ? 6 : 7;
  int left = TALL ? 20 : 14, top = TALL ? 66 : 46;
  int date = top + scale * 7 + (scale == 6 ? 8 : 6);
  // Edge just the lettering, leaving the sky between digits untouched. Both
  // receiver text rectangles have a one-pixel margin inside the scene.
  if (home && !themed && landscape == LAKESIDE) {
    for (int row = 0; row < 2; row++) {
      int y0 = row ? date : top, y1 = y0 + (row ? 14 : 7 * scale);
      int right = left + (row && !timer ? 144 : 29 * scale);
      for (int y = y0 - 1; y <= y1; y++)
        for (int x = left - 1; x <= right; x++) {
          int at = y * w + x;
          bool edge = (x > left && y >= y0 && y < y1 && slots[at - 1] != 4) ||
                      (x < right - 1 && y >= y0 && y < y1 && slots[at + 1] != 4) ||
                      (y > y0 && x >= left && x < right && slots[at - w] != 4) ||
                      (y < y1 - 1 && x >= left && x < right && slots[at + w] != 4);
          if (edge)
            out[at] = mix565(out[at], display_color(0), row ? 192 : 102);
        }
    }
  }
  uint16_t ink[16];
  for (int i = 0; i < 16; ++i) ink[i] = display_color(i);
  for (int y = first; y < end; y++) {
    if (home && (themed || landscape == WINTER) && y >= 39 && y < CONTENT_END - 56)
      continue; // already composed, including the clock
    // Most non-scene rows are solid runs. Only their ends can need corner
    // coverage. A pressed tile can use the same shortcut as long as
    // the whole run is either inside or outside the tint rectangle.
    bool plain = !home && y >= 39;
    bool tint_row = menu && pressed_tile.w && y >= pressed_tile.y &&
                    y < pressed_tile.y + pressed_tile.h;
    for (int x = x0; x < x1; x++) {
      int at = y * w + x;
      unsigned slot = slots[at];
      if (plain && x && x + 8 < x1 && slots[at-1] == slot && slots[at+8] == slot) {
        uint32_t a, b;
        memcpy(&a, slots + at, 4);
        memcpy(&b, slots + at + 4, 4);
        bool tint = tint_row && slot == 4 && x < pressed_tile.x + pressed_tile.w &&
                    x + 8 > pressed_tile.x;
        bool split = tint && (x < pressed_tile.x || x + 8 > pressed_tile.x + pressed_tile.w);
        if (!split && a == slot * 0x01010101u && a == b) {
          uint16_t rgb = tint ? mix565(ink[slot], ink[2], 44) : ink[slot];
          for (int j = 0; j < 8; ++j) out[at+j] = rgb;
          x += 7;
          continue;
        }
      }
      bool smooth = aa && x && y && x + 1 < w && y + 1 < h;
      // The header's TILE pixels are transparent, including the cutouts in
      // the cog and battery icons. Blend edge pixels into the same underlay.
      uint16_t tile = ink[4];
      if (dashboard && y < 39) {
        tile = home ? out[at] : display_color(0);
        if (slot == 4) {
          out[at] = tile;
          continue;
        }
      }
      if (home && y >= 39 && y < CONTENT_END - 56) {
        if (landscape == WINTER)
          continue; // Already includes native clock, timer and artwork.
        tile = out[at];
        if (x < left || x >= left + 29 * scale || y < top || y >= date + 14 ||
            slot == 4)
          continue;
        if (!timer && y >= top + 7 * scale && (x >= left + 144 || y < date))
          continue;
        if (y < date)
          smooth = false;
      }
      if (page == PAGE_TYPING && !menu && !ambient && y >= 39 &&
          y < CONTENT_END - 31 && (TALL ? y >= 140 : x >= 246))
        smooth = false;
      out[at] = smooth ? soften(slots, at, w, tile) : display_color(slot);
      if (menu && pressed_tile.w && slot == 4 &&
          x >= pressed_tile.x && x < pressed_tile.x + pressed_tile.w &&
          y >= pressed_tile.y && y < pressed_tile.y + pressed_tile.h)
        out[at] = mix565(out[at], display_color(2), 44);
    }
  }
  if (menu && current_theme()->finish == GLASS) {
    // Bevels move with their cards, including partially visible scrolling rows.
    for (unsigned n = 0; n < tile_count; ++n) {
      struct menu_tile t = menu_tiles[n];
      for (int y = MAX(MAX(first, 48), t.y); y < MIN(end, t.y + t.h); ++y) {
        int v = (y - t.y)*256/t.h;
        int shine = v < 114 ? 82 - v/2 : (v - 114)/3;
        for (int x = MAX(x0, t.x); x < MIN(x1, t.x+t.w); ++x) {
          int at = y*w+x;
          if (slots[at] == 4) out[at] = mix565(out[at], 0x9fff, shine);
        }
      }
    }
  }
}
static void compose_colour(uint16_t *out, uint8_t *slots, unsigned hour, uint32_t ms) {
  colour_rows(out, slots, hour, ms, 0, PANEL_H, 0, PANEL_W);
}
