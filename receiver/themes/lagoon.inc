// SPDX-License-Identifier: MIT
// Blue Lagoon+. The baked reef and bezel live in flash; only the hands,
// reflections on bubbles, digital readout and countdown need dynamic ink.
#include "orbit.h"
static void lagoon_water(const struct face_frame *f) {
  for (int y = 0; y < f->bottom; y++) {
    uint16_t *row = f->pixels + y*f->w;
    if (f->w == 480) {
      memcpy(row, reef_pixels + y * 480, 480 * sizeof(*row));
    } else {
      // Portrait: crop around the fish, not through the blank left third.
      const uint16_t *src = reef_pixels + (y*272/480)*480 + 250;
      for (int x = 0; x < f->w; x++) row[x] = src[x*272/480];
    }
    if (y < 58) {
      unsigned shade = y < HEADER_ROWS ? 174 : (58-y)*9;
      for (int x = 0; x < f->w; x++) row[x] = mix565(row[x], f->bg, shade);
    }
  }
  for (unsigned i = 0; i < 13; i++) {
    unsigned seed = fleck(71*i + 3);
    int r = 3 + seed%8;
    int x = 14 + (seed >> 5)%(f->w-28);
    int y = f->bottom + 12 - (seed/13 + f->ms/(60+i*4))%(f->bottom-24);
    for (int j = -r; j <= r; j++) {
      if (y+j < HEADER_ROWS || y+j >= f->bottom) continue;
      for (int k = -r; k <= r; k++) {
        int d = j*j+k*k;
        if (d > r*r) continue;
        int a = d > (r-1)*(r-1) ? 108 : 16;
        if ((2*j+r)*(2*j+r)+(2*k+r)*(2*k+r) <= r) a = 225;
        uint16_t *p = f->pixels + (y+j)*f->w+x+k;
        *p = mix565(*p, 0xffff, a);
      }
    }
  }
}
static void lagoon_hand(const struct face_frame *f, int cx, int cy, int angle,
                        int len, int half, uint16_t ink) {
  int dx = orbit_sin(angle), dy = -orbit_sin(angle+256);
  for (int i = -4; i <= len; ++i) {
    int x = cx + orbit_scale(i, dx), y = cy + orbit_scale(i, dy);
    int r = half - MAX(0, i)*half/len;
    art_box(f->pixels, x-r, y-r, 2*r+1, 2*r+1, ink);
  }
}
static void lagoon_face(const struct face_frame *f) {
  lagoon_water(f);
  bool compact = f->bottom < 160, tall = f->w == 272;
  int r = compact ? 48 : tall ? 89 : 75;
  int cx = compact ? 78 : tall ? 136 : 125;
  int cy = HEADER_ROWS + r + (tall ? 10 : 2);
  const uint16_t *dial = dial_pixels + (compact ? 0 : 97*97 + (tall ? 151*151 : 0));
  bool aa = use_aa();
  // Boundary at r + 1/2: even the unsmoothed rim stays a full pixel wide.
  for (int j = -r; j <= r; ++j) {
    const uint16_t *row = dial + (j+r)*(2*r+1);
    for (int i = -r; i <= r; ++i) {
      int d = i*i+j*j;
      if (d > r*r+r) continue;
      uint16_t *dst = f->pixels + (cy+j)*f->w+cx+i;
      uint16_t src = row[i+r];
      *dst = aa && d > r*r-r ? mix565(*dst, src, (r*r+r-d)*127/r) : src;
    }
  }
  if (f->timer) {
    for (unsigned i = 0; i < 60; ++i) {
      int a = i*1024/60;
      int x = cx + orbit_scale(r*2/3, orbit_sin(a));
      int y = cy - orbit_scale(r*2/3, orbit_sin(a+256));
      art_box(f->pixels, x-1, y-1, 3, 3, i*1000 < 60*f->progress ? f->accent : 0x242f);
    }
    face_time(f, cx, cy, compact ? DIVE_TRAY : tall ? DIVE_TALL : DIVE_WIDE);
  } else {
    if (!compact) {
      int radius = r*3/5;
      face_label(f, cx-11, cy-radius-7, "12", 11, f->fg);
      face_label(f, cx-5, cy+radius-7, "6", 11, f->fg);
      face_label(f, cx-radius-5, cy-7, "9", 11, f->fg);
      face_label(f, cx+radius-5, cy-7, "3", 11, f->fg);
    }
    lagoon_hand(f, cx, cy, f->minutes%720*1024/720, r*5/10, 3, 0xffff);
    lagoon_hand(f, cx, cy, f->minutes%60*1024/60, r*7/10, 2, 0xdfff);
    for (int j = -4; j <= 4; ++j) {
      int half = abs(j) == 4 ? 1 : abs(j) > 1 ? 3 : 4;
      art_box(f->pixels, cx-half, cy+j, 2*half+1, 1, 0xfd00);
    }
    art_box(f->pixels, cx-1, cy-1, 3, 3, 0xffd0);
  }
  // Keep the digital readout clear of hands at every angle.
  char line[26];
  if (f->timer) snprintk(line, sizeof line, "%.8s  %.8s", f->label, f->date);
  else if (*f->date) snprintk(line, sizeof line, "%s  %.3s %.6s", f->clock, f->label, f->date);
  else snprintk(line, sizeof line, "%s  %s", f->clock, f->label);
  int mid = compact ? 245 : cx, y = compact ? cy : cy+r+13;
  int half = (int)strlen(line)*5+13;
  for (int j = -10; j <= 10; j++) {
    int w = half - j*j/14;
    uint16_t color = mix565(0xffff, 0x865f, j < 0 ? (j+10)*11 : 205-j*13);
    art_box(f->pixels, mid-w, y+j, w*2, 1, abs(j)==10 ? 0xffff : color);
  }
  face_label(f, mid-half+13, y-7, line, 10, 0x0129);
}
