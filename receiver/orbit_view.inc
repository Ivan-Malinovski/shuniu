// Panel/simulator only. Draw directly into the current logical page. Depth is
// disposable and never aliases either frozen swipe surface or a USB snapshot.
#include "orbit.h"
static bool orbit_visible(void) {
  return orbit_on && page == PAGE_TYPING && !ambient && !menu && !timer_celebrating();
}
struct orbit_box { int x, y, size; };
static struct orbit_box orbit_bounds(void) {
  int n = TALL ? (tray ? 160 : 192) : (tray ? 120 : 192);
  int x = TALL ? 136 : 362, top = TALL ? 142 : 42;
  return (struct orbit_box){x - n / 2, (top + CONTENT_END - 31 - n) / 2, n};
}
static int orbit_press(uint32_t now, uint32_t stamp) {
  unsigned age = now - stamp;
  if (!stamp || age >= 168) return 0;
  return age < 48 ? 12 : (168 - age) / 10;
}
// A quiet pet is a fixed pose, not an animation which keeps redrawing the
// same pixels. The initial spin gets its full time even after a long idle.
static bool orbit_asleep(uint32_t now) {
  return !prefs.still && now - orbit_start >= SLAP_NAP && now - play.last >= SLAP_NAP;
}
static unsigned orbit_draw(uint16_t *out, uint16_t *depth, uint32_t now) {
  struct orbit_box b = orbit_bounds();
  struct orbit_scene scene = {.size = b.size, .stride = PANEL_W, .depth = depth,
      .pixels = out + b.y * PANEL_W + b.x};
  bool nap = orbit_asleep(now);
  uint32_t elapsed = (prefs.still || nap) ? 0 : now - orbit_start;
  // One introductory revolution. Face the typist afterwards; keep paws
  // independent of animation phase, including across uptime rollover.
  int yaw = -52 + (elapsed < 4096 ? (int)(elapsed / 4) :
                   supply.portable ? 0 : orbit_scale(24, orbit_sin((elapsed - 4096) / 6)));
  int l = orbit_press(now, play.hit[0].stamp), r = orbit_press(now, play.hit[1].stamp);
#ifdef CONFIG_SHUNIU_TWIN
  struct twin_pose pose = {yaw, (elapsed / 3) & 1023, b.size, l, r, silver,
                           nap || elapsed % 3700 > 3580};
  if (!prefs.still && !nap && twin_draw(&scene, pose, display_color(0))) return scene.triangles;
#endif
  orbit_render(&scene, yaw, 46, (elapsed / 3) & 1023, prefs.still ? 0 : l,
               prefs.still ? 0 : r, silver, nap || elapsed % 3700 > 3580, display_color(0));
  return scene.triangles;
}
