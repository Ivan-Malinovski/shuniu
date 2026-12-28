// A short visual alarm. No random state, allocations or delays:
// drawing the same elapsed time produces the same frame in the simulator.
static void finish_spark(int x, int y, int r, int color) {
  box(x - 1, y - r, 3, 2 * r + 1, color);
  box(x - r, y - 1, 2 * r + 1, 3, color);
  if (r >= 6)
    box(x - 3, y - 3, 7, 7, color);
}
// A twin-bell clock. Tilt the rows a few pixels in alternating directions
// for two short rings, then leave the clock resting on both feet.
static void finish_clock(int cx, int cy, int scale, unsigned age) {
  static const char *const face[] = {
      "...aaaa...www...aaaa...", "..awaaaa...d...aaaaaa..",
      ".awaaaa....d....aaaaaa.", ".aaaaa...mmmmm...aaaaa.",
      ".aaaa..mmmmmmmmm..aaaa.", "..aa..mmmwwwwwmmm..aa..",
      ".....mmwwwwbwwwwmm.....", ".....mwwwwwbwwwwwm.....",
      "....mmwbwwwbwwwbwmm....", "....mwwwbwwbwwbwwwm....",
      "...mmwwwwbwwwbwwwwmm...", "...mmwbwwwbabwwwbwmm...",
      "...mmwwwwwwwwwwwwwmm...", "....mwwwwwwwwwwwwwm....",
      "....mmwwwwwwwwwwwmm....", ".....mwwwwwbwwwwwm.....",
      ".....mmwwwwbwwwwmm.....", "......mmmwwwwwmmm......",
      "......dammmmmmmad......", ".....aa..mmmmm..aa.....",
      "....aa...........aa....",
  };
  int t = age % 560;
  int tilt = age < 1120 && t < 400 ? ((t / 80) % 2 ? 1 : -1) : 0;
  int shine = age < 560 ? -5 : (int)((age - 560) % 3400) / 24 - 2;
  for (int j = 0; j < (int)ARRAY_SIZE(face); j++) {
    int shift = tilt * (10 - j) * scale / 8;
    for (int i = 0; face[j][i]; i++) {
      char c = face[j][i];
      if (c == '.')
        continue;
      int color = c == 'a'   ? AMBER
                  : c == 'm' ? MINT
                  : c == 'd' ? DUSK
                  : c == 'b' ? BG
                             : INK;
      if ((c == 'm' || c == 'a') &&
          (i + j / 2 == shine || i + j / 2 == shine + 1))
        color = 0xffff;
      box(cx - 23 * scale / 2 + i * scale + shift,
          cy - 21 * scale / 2 + j * scale, scale, scale, color);
    }
  }
  if (tilt)
    for (int side = -1; side <= 1; side += 2) {
      int x = cx + side * 13 * scale;
      box(x - 2, cy - 8 * scale, 4, 3 * scale, AMBER);
      box(x - 2 + side * scale, cy - 7 * scale, 4, scale, INK);
    }
}
// Keep elapsed time live even when animation is disabled or has settled.
struct finish_time {
  unsigned frame, seconds;
};
static struct finish_time finish_time(void) {
  int64_t elapsed = k_uptime_get() - countdown.finished_at;
  int64_t animation = k_uptime_get() - (countdown.done_until - 10000);
  return (struct finish_time){
      prefs.still ? 2500 / 40 : MIN(animation, 30000) / 40, elapsed / 1000};
}
static void elapsed_text(char *dst, unsigned seconds) {
  *dst++ = '+';
  if (seconds >= 3600)
    dst += snprintk(dst, 10, "%u:", seconds / 3600);
  clock_text(dst, seconds % 3600);
}
static int finish_top(void) { return TALL ? 326 : 202; }
static enum finish_choice finish_buttons(int px, int py) {
  struct timer_ui ui = {px, py, FINISH_NONE};
  int x = 16, h = TALL ? 58 : 52;
  int y = finish_top() + (TALL ? 70 : 0);
  char label[16];
  if (extra_seconds < 60)
    snprintk(label, sizeof label, "+%u SEC", extra_seconds);
  else
    snprintk(label, sizeof label, "+%u MIN", extra_seconds / 60);
  timer_control(&ui, FINISH_MINUS, x, y, 52, h, "-",
                extra_seconds == 15 ? SKY : INK, TILE);
  timer_control(&ui, FINISH_MORE, x + 58, y, 124, h, label, INK, TILE);
  timer_control(&ui, FINISH_PLUS, x + 188, y, 52, h, "+",
                extra_seconds == 99 * 60 ? SKY : INK, TILE);
  timer_control(&ui, FINISH_DISMISS, TALL ? x : 272, finish_top(),
                TALL ? 240 : 192, h, "DISMISS", BG, MINT);
  return ui.hit;
}
static void finish_view(struct finish_time time) {
  unsigned age = time.frame * 40;
  int cx = PANEL_W / 2, cy = TALL ? 132 : 70;
  int scale = TALL ? 6 : 4;
  box(0, 0, PANEL_W, PANEL_H, BG);
  // A stepped halo expands, then contracts on landing. Only the small
  // glints move after the first two seconds, never the entire background.
  static const int bounce[] = {12, 8, 2, -7, -12, -12, -9,
                               -5, 0, 4, 0,  -3,  -2,  0};
  int lift = age / 40 < ARRAY_SIZE(bounce) ? bounce[age / 40] : 0;
  int radius = (TALL ? 100 : 64) - lift / 2;
  for (int y = -radius; y < radius; y += 4) {
    int w = radius - MAX(0, abs(y) - radius / 2);
    box(cx - w, cy + y, 2 * w, 4, TILE);
  }
  // Twin fountains: launch outward, flip, fall behind the clock and clear
  // the title and buttons. A few four-point stars remain at rest.
  static const uint16_t colors[] = {AMBER, MINT, DUSK, INK, DIM};
  for (int side = -1; side <= 1; side += 2) {
    for (int n = 0; n < 18 && age < 2100; n++) {
      int t = (int)age - ((n * 137 + side * 41 + 41) % 410);
      if (t < 0)
        continue;
      int dx = (TALL ? 24 : 42) + (48 + n * 37 % 160) * t / 1000;
      int dy = (TALL ? 48 : 30) + t * (t - 960 - n * 113 % 380) / 4000;
      int x = cx + side * dx, y = cy + dy;
      if (y > cy + (TALL ? 78 : 45))
        continue;
      int flip = (t / 100 + n) & 1;
      box(x, y, flip ? 4 : 9, flip ? 9 : 4, colors[n % 5]);
    }
    for (int n = 0; n < 4; n++) {
      int x = cx + side * (TALL ? 80 + n * 12 : 84 + n * 29);
      int y = cy + (int[]){-37, 23, -12, 39}[n] * (TALL ? 2 : 1) + side * 6;
      int pulse = abs((int)((age / 100 + 5 * n + side * 3 + 3) % 20) - 10);
      finish_spark(x, y, 2 + pulse / 2, n % 2 ? MINT : AMBER);
    }
  }
  finish_clock(cx, cy + lift, scale, age);
  int size = TALL ? 3 : 4, title = TALL ? 248 : 140;
  int left = cx - 83 * size / 2;
  text(left, title + 3, "TIMER COMPLETE", size, SKY);
  text(left, title, "TIMER COMPLETE", size, INK);
  int line = TALL ? 288 : 178;
  char elapsed[16];
  elapsed_text(elapsed, time.seconds);
  int half = 6 * (int)strlen(elapsed) - 1;
  text(cx - half, line, elapsed, 2, AMBER);
  for (int side = -1; side <= 1; side += 2)
    box(cx + side * (half + 32) - 16, line + 6, 32, 2, SKY);
  finish_buttons(-1, -1);
}
