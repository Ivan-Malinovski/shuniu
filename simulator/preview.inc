// Preview uses the same scene compositor and swipe geometry as the receiver.
#include "header_fade.h"
static struct header_sky sky_strip;
static struct header_sky *header_sky(void) { return &sky_strip; }
#include "colour.inc"
#include "orbit_view.inc"
static uint16_t orbit_depth[ORBIT_SIZE * ORBIT_SIZE];
#define SIM_PIXELS (480 * 272)
static bool preview;
static uint16_t surface[SIM_PIXELS], neighbor[SIM_PIXELS];
static uint8_t slots[SIM_PIXELS];
static void render_preview(uint16_t *out) {
  compose_colour(out, slots, feed ? hour : 0, now - 600000);
  if (orbit_visible()) orbit_draw(out, orbit_depth, now);
}
static void swipe_prepare(unsigned target, bool first) {
  unsigned origin = page;
  if (first) render_preview(surface);
  page = target;
  paint();
  render_preview(neighbor);
  page = origin;
  paint();
}
#include "swipe.inc"
static void swipe_end(void) {
  if (swipe.to) page = swipe.target;
  swipe_clear();
  paint();
}
// Consumed events return true. A stationary tap is handed back on release at
// its original coordinates; the pad body, menus and tray keep their own input.
static bool swipe_input(int *key, int *x, int *y) {
  static uint32_t down_time;
  int k = *key;
  if (!k) down_time = now;
  if (k > 2 && (swipe.down || swipe.settling)) {
    if (swipe.settling)
      swipe_end();
    else
      swipe_clear();
  }
  if (ambient || menu || timer_celebrating())
    return false;
  if (k == '<' || k == '>') {
    swipe_move(k == '>' ? -1 : 1);
    if (swipe.dragging)
      swipe_release(true);
    else
      swipe_clear();
    return true;
  }
  if (k > 2)
    return false;
  if (swipe.settling) {
    if (k != 0)
      return true;
    swipe_end();
  }
  if (k == 0) {
    if (*y >= CONTENT_END || (page == PAGE_PAD && *y >= 60))
      return false;
    swipe.down = true;
    swipe.x = *x;
    swipe.y = *y;
    return true;
  }
  if (!swipe.down)
    return false;
  int dx = *x - swipe.x, dy = *y - swipe.y;
  if (!swipe.dragging && abs(dy) > 10 && abs(dy) >= abs(dx))
    swipe.cancelled = true;
  if (!swipe.cancelled &&
      (swipe.dragging || (abs(dx) > 8 && abs(dx) >= 2 * abs(dy))))
    swipe_move(dx);
  if (k != 2)
    return true;
  if (swipe.dragging) {
    swipe_release(swipe_commit(dx));
    return true;
  }
  bool tap = !swipe.cancelled && abs(dx) <= 8 && abs(dy) <= 10;
  *key = 0;
  *x = swipe.x;
  *y = swipe.y;
  swipe_clear();
  if (tap && page == PAGE_TYPING && now - down_time >= HOLD_MS &&
      dashboard_hit(TALL, *x, *y, tray, true) == 13) *key = 'o';
  return !tap;
}
static void preview_rgb(uint8_t *dst) {
  bool move = swipe.dragging && !prefs.still;
  if (!move)
    render_preview(surface);
  int w = PANEL_W;
  bool fade = move && ((page == PAGE_HOME) != (swipe.target == PAGE_HOME));
  unsigned opacity = fade ? header_opacity(page == PAGE_HOME, abs(swipe.offset), w) : 0;
  int shift = menu && !ambient && !timer_celebrating() ? motion.offset : 0;
  for (int y = 0; y < PANEL_H; y++)
    for (int x = 0; x < w; x++) {
      int sx = swipe_source(x, y, move ? swipe.offset : 0);
      if (shift && y >= 44) sx -= shift;
      unsigned c = shift && (unsigned)sx >= (unsigned)w ? display_color(0)
                   : sx < 0    ? neighbor[y * w + sx + w]
                   : sx >= w ? neighbor[y * w + sx - w]
                             : surface[y * w + sx];
      if (fade && y < HEADER_ROWS) {
        int a = x, b = y, u = 1, v = 1;
        native_rect(turn, &a, &b, &u, &v);
        if (((pixels[b * 240 + a / 2] >> ((a & 1) * 4)) & 15) == 4)
          c = mix565(sky_strip.rgb[y * w + x], display_color(0), opacity);
      }
      *dst++ = (c >> 11) * 255 / 31;
      *dst++ = ((c >> 5) & 63) * 255 / 63;
      *dst++ = (c & 31) * 255 / 31;
    }
}
