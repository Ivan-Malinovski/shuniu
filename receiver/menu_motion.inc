static int row_height(void);
static int scroll_limit(void);
static bool scroll_to(int offset);
static int category_scroll;
static int settings_hit(int x, int y);
static void toggle_card(int n, const char *label, bool on);
// Settings only. One owner (panel/SDL thread), no timers, work items or sleeps.
// Shift the composited body rather than rasterizing all controls every frame.
enum { MENU_SLIDE_MS = 72, MENU_SWITCH_MS = 64, MENU_COAST_MS = 320 };
static struct {
  int offset, slide, travel, origin, scroll_from, velocity, last_y, duration;
  uint32_t started, sample, moved;
  bool back, scrolling, braking;
} motion;
static int remaining_px(int distance, uint32_t age, int duration) {
  if (age >= (uint32_t)duration) return 0;
  int left = duration - (int)age;
  return distance * left * left / (duration * duration);
}
// A coast is paced from the start of its paint, not the end of DMA.
// A touch IRQ can still interrupt the wait. Avoid spinning on slow frames.
static inline unsigned menu_coast_wait(uint32_t elapsed) {
  return elapsed >= 16 ? 1 : 17 - elapsed;
}
static void menu_slide(int distance) {
  motion.offset = motion.slide = distance;
  motion.started = k_uptime_get_32();
}
static void menu_scroll_sample(int y, uint32_t now) {
  uint32_t dt = now - motion.sample;
  if (y == motion.last_y) return;
  // Pixels/s from contact timestamps, not frame cadence. Smooth the last
  // few samples so a one-pixel tail does not erase the flick on lift.
  int delta = motion.last_y - y;
  int v = dt > 64 ? 0 : delta * 1000 / MAX(7, (int)dt);
  v = MAX(-2000, MIN(2000, v));
  if (motion.velocity && v && (v < 0) == (motion.velocity < 0))
    v = (2 * motion.velocity + v) / 3;
  motion.velocity = v;
  motion.last_y = y;
  motion.sample = motion.moved = now;
}
static void menu_scroll_release(uint32_t now) {
  motion.scrolling = false;
  int speed = abs(motion.velocity);
  if (prefs.still || now - motion.moved > 55 || speed < 200) return;
  // Quadratic ease-out starts at release speed. Let scroll_to clamp the
  // position, not the projected distance: near an edge, stop early rather
  // than stretching the last few pixels over the entire coast.
  motion.duration = MIN(MENU_COAST_MS, 120 + speed / 7);
  motion.travel = motion.velocity * motion.duration / 2000;
  motion.origin = category_scroll;
  motion.started = now;
}
static bool menu_motion_tick(void) {
  uint32_t age = k_uptime_get_32() - motion.started;
  if (motion.slide) {
    motion.offset = remaining_px(motion.slide, age, MENU_SLIDE_MS);
    if (!motion.offset) motion.slide = 0;
  }
  if (!motion.travel) return false;
  int left = remaining_px(motion.travel, age, motion.duration);
  bool changed = scroll_to(motion.origin + motion.travel - left);
  if (!left || !category_scroll || category_scroll == scroll_limit()) motion.travel = 0;
  return changed;
}
// Remember only the visible tile bounds. Press feedback tints the final RGB
// background, never the canvas, labels or the masked pairing keypad.
struct menu_tile { short x, y, w, h; };
static struct menu_tile menu_tiles[44], pressed_tile;
static unsigned tile_count;
static void dirty_press(void) {
  int x = pressed_tile.x, y = pressed_tile.y, w = pressed_tile.w, h = pressed_tile.h;
  native_rect(turn, &x, &y, &w, &h);
  touch_rect(&cache, x, y, w, h);
}
static void menu_unpress(void) {
  if (!pressed_tile.w) return;
  dirty_press();
  pressed_tile.w = 0;
}
static void menu_press(int x, int y) {
  if (y < 48 || (menu == CONNECTIONS_MENU && host_status().phase == HOST_PIN) ||
      settings_hit(x, y) < 20) return;
  for (int i = (int)tile_count - 1; i >= 0; --i) {
    struct menu_tile r = menu_tiles[i];
    if (x < r.x || x >= r.x + r.w || y < r.y || y >= r.y + r.h) continue;
    int bottom = MIN(PANEL_H, r.y + r.h);
    r.y = MAX(48, r.y);
    r.h = bottom - r.y;
    pressed_tile = r;
    dirty_press();
    return;
  }
}
// The switch redraws just its own card. Labels are static strings. Animation
// is armed only by a real value change, not by painting or loading a page.
static struct {
  unsigned owner;
  int index, shift;
  const char *label;
  bool on;
  uint32_t start;
} knob;
static unsigned toggle_mask, toggle_present;
static bool recording_tiles;
static void menu_tile_record(int x, int y, int w, int h) {
  if (!recording_tiles || w < 24 || h < 22 || x < 0 || x + w > PANEL_W ||
      tile_count == ARRAY_SIZE(menu_tiles)) return;
  menu_tiles[tile_count++] = (struct menu_tile){x,y,w,h};
}
static void menu_transition(unsigned before, bool back) {
  memset(&motion, 0, sizeof motion);
  if (colour_enabled && !prefs.still && before && menu && before != menu &&
      before != TIMER_PANEL && menu != TIMER_PANEL)
    menu_slide(back ? -16 : 16);
}
// Start the knob at its previously rendered position, only after the actual
// stored value flips. A failed save or disabled control never animates.
static int knob_position(int n, const char *label, bool on) {
  unsigned bit = BIT(n);
  if (recording_tiles) {
    if (!prefs.still && (toggle_present & bit) && !!(toggle_mask & bit) != on && !knob.owner) {
      knob.owner = menu;
      knob.index = n;
      knob.label = label;
      knob.on = on;
      knob.start = k_uptime_get_32();
      knob.shift = on ? -26 : 26;
    }
    toggle_present |= bit;
    toggle_mask = (toggle_mask & ~bit) | (on ? bit : 0);
  }
  return (on ? 40 : 14) + (knob.owner == menu && knob.index == n ? knob.shift : 0);
}
static void menu_interrupt(void) {
  menu_unpress();
  memset(&motion, 0, sizeof motion);
  if (knob.owner && knob.owner == menu) {
    knob.shift = 0;
    toggle_card(knob.index, knob.label, knob.on);
  }
  knob.owner = 0;
}
// A touch that brakes the list may immediately drag it again, but its
// release must not open whatever row happened to slide under the finger.
static void menu_contact_begin(void) {
  bool coasting = motion.travel != 0;
  menu_interrupt();
  motion.braking = coasting;
}
static bool menu_animating(void) {
  return motion.slide || motion.travel || knob.owner;
}
static void menu_knob_tick(void) {
  if (!knob.owner) return;
  if (knob.owner != menu) { knob.owner = 0; return; }
  int shift = remaining_px(knob.on ? -26 : 26, k_uptime_get_32() - knob.start, MENU_SWITCH_MS);
  if (shift != knob.shift) {
    knob.shift = shift;
    toggle_card(knob.index, knob.label, knob.on);
  }
  if (!shift) knob.owner = 0;
}
static void menu_gesture_begin(int x, int y, uint32_t sampled) {
  motion.scroll_from = category_scroll;
  motion.last_y = y;
  motion.sample = sampled;
  if (y < 48) motion.braking = false;
  if (!motion.braking) menu_press(x, y);
}
static bool menu_gesture_move(int y, int dx, int dy, uint32_t sampled) {
  if (abs(dx) >= 8 || abs(dy) >= 8) menu_unpress();
  if (menu == 1 && y >= 48 && !motion.back &&
      (motion.scrolling || (abs(dy) >= 8 && abs(dy) > abs(dx)))) {
    motion.scrolling = true;
    menu_scroll_sample(y + dy, sampled);
    scroll_to(motion.scroll_from - dy);
    return true;
  }
  if (!prefs.still && (motion.back || (dx > 8 && dx * 2 >= 3 * abs(dy)))) {
    motion.back = true;
    motion.offset = MIN(56, MAX(0, dx));
    return true;
  }
  return false;
}
// Return -1 for a consumed gesture, zero for an ordinary tap.
static int menu_gesture_end(int x, int dx, int dy, uint32_t sampled) {
  menu_unpress();
  if (motion.scrolling) { menu_scroll_release(sampled); return -1; }
  if (motion.back) {
    motion.back = false;
    if (settings_back(x, dx, dy)) return 20;
    menu_slide(motion.offset);
    return -1;
  }
  return motion.braking ? -1 : 0;
}
