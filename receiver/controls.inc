static const char *const labels[6] = {"PREV", "PLAY", "NEXT", "MUTE", "VOL-", "VOL+"};
static int key_x(int i) { return TALL ? 10 + 86 * (i % 3) : 16 + 76 * i; }
static int key_y(int i) { return TALL ? 342 + 68 * (i / 3) : 197; }
static void highlight(int i, int color) {
  box(key_x(i), key_y(i) + (TALL ? 58 : 60), TALL ? 80 : 68, 4, color);
}
static void controls(void) {
  for (int i = 0; i < 6; i++) {
    const char *s = labels[i];
    int x = key_x(i), y = key_y(i), w = TALL ? 80 : 68;
    box(x, y, w, TALL ? 62 : 64, i == 1 ? AMBER : TILE);
    text(x + w / 2 - 6 * (int)strlen(s), y + 24, s, 2, i == 1 ? BG : INK);
  }
}
