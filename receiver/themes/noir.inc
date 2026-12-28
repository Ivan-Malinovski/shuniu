// SPDX-License-Identifier: MIT
// Form: the same geometry for both polarities. No ticking or idle animation.
static void noir_face(const struct face_frame *f) {
  int w = f->w, bottom = f->bottom;
  int left = w == 272 ? 12 : 17, span = w - 2*left;
  uint16_t rule = display_color(6);
  for (int i = 0; i < w*bottom; ++i) f->pixels[i] = f->bg;
  int cy = (HEADER_ROWS + bottom) / 2;
  bool compact = bottom - HEADER_ROWS < 130;
  int h = compact ? 68 : w == 272 ? 79 : 112;
  if (compact) {
    // With media controls open the date moves beside the clock, not above it.
    cy -= 8;
    face_time(f, left + 134, cy, FORM_TRAY);
    face_label(f, 310, cy-19, f->label, 11, f->fg);
    face_label(f, 310, cy+5, f->date, 11, f->dim);
  } else {
    int head = cy - h/2 - 23;
    int step = w == 272 ? 10 : 12;
    art_box(f->pixels, left, head-7, span, 1, rule);
    face_label(f, left, head, f->label, step, f->fg);
    face_label(f, w-left-step*(int)strlen(f->date), head, f->date, step, f->dim);
    face_time(f, w/2, cy, w == 272 ? FORM_TALL : FORM_WIDE);
  }
  // The host gives minutes, not seconds. Mark the current minute rather than
  // inventing a running seconds hand. Timer progress uses the real countdown.
  int base = cy + h/2 + 19;
  for (int i = 0; i < 60; i++) {
    int x = left + i*(span-4)/59;
    bool active = f->timer ? (unsigned)i*1000 < 60*f->progress : (unsigned)i == f->minutes%60;
    int tick = f->timer || i%5 == 0 ? 10 : 5;
    if (active) tick = 14;
    art_box(f->pixels, x, base-tick, active ? 3 : f->timer ? 2 : 1, tick, active ? f->fg : rule);
  }
}
