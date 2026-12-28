// SPDX-License-Identifier: MIT
// Painters receive logical coordinates; never deal with rotations or I/O.
struct face_frame {
  uint16_t *pixels;
  int w, bottom; // [0, bottom); the first HEADER_ROWS form the header underlay
  uint16_t bg, fg, dim, accent;
  uint32_t ms;
  bool timer;
  unsigned minutes, progress; // wall/uptime minutes, elapsed timer fraction / 1000
  char clock[6], date[18], label[18];
};
// These are the same one-bit glyphs used on the packed Settings canvas.
static void face_label(const struct face_frame *f, int x, int y, const char *s,
                       int step, uint16_t color) {
  if (y < HEADER_ROWS || y + 14 > f->bottom) return;
  x += (step - 8)/2;
  for (; *s; s++, x += step) {
    unsigned code = (unsigned char)*s;
    if (code <= 32 || code >= 96 || x < 0 || x + 8 > f->w) continue;
    const uint8_t *rows = face_letters + (code - 32)*12;
    for (int j = 0; j < 12; ++j)
      for (int i = 0; i < 8; ++i)
        if (rows[j] & BIT(7-i)) f->pixels[(y+j+1)*f->w+x+i] = color;
  }
}

// Native tabular faces, largest first. No fractional advances or resizing.
enum numeral_size { FORM_WIDE, FORM_TALL, FORM_TRAY, DIVE_TALL, DIVE_WIDE, DIVE_TRAY };
static void face_time(const struct face_frame *f, int cx, int cy, enum numeral_size size) {
  // width, height, inter-digit gap, colon advance. See make_art.py:SIZES.
  static const struct { int w, h, gap, colon; } fonts[] = {
    {90,112,12,52}, {52,79,6,30}, {52,68,8,36},
    {20,29,3,14}, {18,25,2,12}, {10,16,2,8}
  };
  int w = fonts[size].w, h = fonts[size].h, gap = fonts[size].gap;
  int x = cx - (2*w + gap + fonts[size].colon/2), y = cy - h/2;
  if (x < 0 || 2*cx-x > f->w || y < HEADER_ROWS || y+h > f->bottom) return;
  const uint8_t *font = face_digits;
  for (int i = 0; i < (int)size; i++) font += 11*fonts[i].w*fonts[i].h/2;
  bool aa = use_aa();
  for (int k = 0; k < 5; k++) {
    int n = f->clock[k] - '0';
    if (n < 0 || n > 10) return;
    int left = k == 2 ? cx - w/2 : x;
    const uint8_t *src = font + n*w*h/2;
    for (int j = 0; j < h; ++j) {
      uint16_t *dst = f->pixels + (y+j)*f->w + left;
      for (int i = 0; i < w; ++i) {
        unsigned a = i & 1 ? src[i/2] & 15 : src[i/2] >> 4;
        if (a == 15 || (!aa && a >= 8)) dst[i] = f->fg;
        else if (aa && a) dst[i] = mix565(dst[i], f->fg, a*17);
      }
      src += w/2;
    }
    x += k == 2 ? fonts[size].colon : w + (k == 0 || k == 3 ? gap : 0);
  }
}
#include "noir.inc"
#include "lagoon.inc"

static void draw_face(uint16_t *out, uint32_t ms) {
  static const char *const days[] = {"MONDAY", "TUESDAY", "WEDNESDAY", "THURSDAY",
                                     "FRIDAY", "SATURDAY", "SUNDAY", ""};
  static const char *const months[] = {"", "JANUARY", "FEBRUARY", "MARCH", "APRIL", "MAY",
      "JUNE", "JULY", "AUGUST", "SEPTEMBER", "OCTOBER", "NOVEMBER", "DECEMBER"};
  int now = display_time();
  struct face_frame f = {.pixels = out, .w = PANEL_W, .bottom = CONTENT_END - 56,
      .fg = display_color(1), .bg = display_color(0), .dim = display_color(5),
      .accent = display_color(2), .ms = prefs.still ? 0 : supply.portable ? ms - ms%500 : ms,
      .minutes = display_minutes(now), .timer = timer_stamp() != 0};
  clock_text(f.clock, f.timer ? focus_left(countdown) : f.minutes);
  if (f.timer) {
    strcpy(f.label, timer_label());
    unsigned total = countdown.total_ms / 1000;
    if (total) f.progress = 1000 - MIN(1000u, (unsigned)countdown.left_ms / total);
    if (countdown.round)
      snprintk(f.date, sizeof f.date, "%u / %u", countdown.round, timer_prefs.rounds);
    else if (now >= 0) clock_text(f.date, f.minutes);
  } else if (now < 0) time_label(f.label, now);
  else if (estimated_time(now)) strcpy(f.label, "ESTIMATED");
  else {
    strcpy(f.label, days[(now >> 11) & 7]);
    unsigned m = (now >> 19) & 15;
    if (m && m < ARRAY_SIZE(months))
      snprintk(f.date, sizeof f.date, "%02d %s", (now >> 14) & 31, months[m]);
  }
  current_theme()->paint(&f);
}
