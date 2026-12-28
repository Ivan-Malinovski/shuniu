// A gesture owns two frozen pages. Only the body moves. Fade the sky behind
// stationary status ink; controls change on settle. No taps during drag.
static struct {
  bool down, dragging, settling, cancelled;
  int x, y, offset, from, to;
  uint32_t started;
  unsigned target;
} swipe;
static void swipe_clear(void) { memset(&swipe, 0, sizeof swipe); }
static void swipe_end(void);
static void swipe_move(int dx) {
  unsigned other = adjacent(dx < 0);
  if (other == page) {
    swipe.cancelled = true;
    return;
  }
  if (!swipe.dragging || (dx && other != swipe.target)) {
    swipe_prepare(other, !swipe.dragging);
    swipe.target = other;
  }
  swipe.dragging = true;
  swipe.offset = MAX(-PANEL_W, MIN(PANEL_W, dx));
}
static bool swipe_commit(int dx) {
  return abs(dx) >= (page == PAGE_PAD ? 32 : 61);
}
static void swipe_release(bool commit) {
  swipe.down = false;
  swipe.settling = true;
  swipe.started = k_uptime_get_32();
  swipe.from = swipe.offset;
  swipe.to = commit ? (swipe.from < 0 ? -PANEL_W : PANEL_W) : 0;
  if (prefs.still || swipe.from == swipe.to)
    swipe_end();
}
static void swipe_tick(void) {
  if (!swipe.settling)
    return;
  uint32_t t = k_uptime_get_32() - swipe.started;
  enum { settle_ms = 108 };
  if (t >= settle_ms) {
    swipe_end();
    return;
  }
  int64_t u = settle_ms - (int)t;
  swipe.offset =
      swipe.to + (swipe.from - swipe.to) * u * u * u / (settle_ms * settle_ms * settle_ms);
}
static inline int swipe_source(int x, int y, int offset) {
  return x - (y >= 39 && y < CONTENT_END - 31 ? offset : 0);
}
