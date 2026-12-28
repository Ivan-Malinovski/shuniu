// SPDX-License-Identifier: MIT
// Pixel-aligned controls for custom faces. The shell still owns hit testing,
// swipe clipping and the 26px thumb animation. Draw in packed palette slots.
#ifdef SHUNIU_FACES
static void theme_icon(int x, int y, int id, int tint) {
  const uint8_t *row = face_icons + id*36;
  for (int j = 0; j < 18; ++j, row += 2) {
    unsigned mask = (row[0] << 8) | row[1];
    for (int i = 0; i < 16; ++i) {
      if (!(mask & BIT(15-i))) continue;
      int start = i;
      while (i < 15 && (mask & BIT(14-i))) ++i;
      box(x+start, y+j, i-start+1, 1, tint);
    }
  }
}
#endif
static void theme_indicator(int cx, int cy, bool open, int tint) {
  if (open) {
    for (int j = -8; j <= 8; ++j) box(cx+3-abs(j), cy+j, 3, 1, tint);
  } else {
    for (int i = -6; i <= 6; ++i) {
      int dy = 9-abs(i);
      box(cx+i, cy-dy-1, 1, 3, tint);
      box(cx+i, cy+dy-1, 1, 3, tint);
    }
  }
}
// Caps sampled at pixel centres so the top/bottom edges have a real run,
// not the isolated single pixel of a circle sampled at its mathematical pole.
static void theme_pill(int cx, int cy, int r, int stretch, int tint) {
  int dx = r;
  for (int j = 0; j < r; ++j) {
    while ((2*dx-1)*(2*dx-1) + (2*j+1)*(2*j+1) > 4*r*r) --dx;
    box(cx-dx, cy-j-1, 2*dx+stretch, 1, tint);
    box(cx-dx, cy+j, 2*dx+stretch, 1, tint);
  }
}
static void theme_switch(int x, int cy, int thumb, bool on) {
  int track = on ? MINT : SKY, knob_color = on ? BG : INK;
  if (current_theme()->finish == FLAT) {
    box(x+1, cy-12, 52, 24, track);
    box(x+thumb-9, cy-9, 18, 18, knob_color);
  } else {
    theme_pill(x+14, cy, 14, 26, track);
    theme_pill(x+thumb, cy, 10, 0, knob_color);
    box(x+thumb-4, cy-6, 8, 2, on ? SKY : DIM);
  }
}
static void theme_slider(int cx, int cy, int step) {
  int span = light_span(TALL);
  box(30, cy-1, span, 3, SKY);
  if (cx > 30) box(30, cy-1, cx-30, 3, AMBER);
  if (step >= 0) {
    for (int i = 0; i <= 4; ++i)
      box(29+span*i/4, cy-4, 3, 9, i <= step ? AMBER : DIM);
  }
  if (current_theme()->finish == FLAT) {
    box(cx-5, cy-10, 11, 21, AMBER);
    box(cx-1, cy-5, 3, 11, TILE);
  } else {
    theme_pill(cx, cy, 10, 0, AMBER);
    theme_pill(cx, cy, 5, 0, TILE);
  }
}
