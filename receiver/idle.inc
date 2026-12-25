#include "dashboard_state.h"

// A narrow strip avoids covering digits, controls, or touchpad feedback.
static void notify_agents(bool idle) {
  static struct agent_watch watch;
  static enum alert_kind kind;
  static uint32_t since;
  static bool painted;
  uint32_t stamp = atomic_get(&agent_stamp);
  uint32_t now = k_uptime_get_32();
  if (stamp && stamp != watch.stamp) {
    uint8_t data[DASHBOARD_BYTES];
    panel_host(data);
    enum alert_kind event = agent_transition(&watch, data, stamp);
    if (event != QUIET && now - stamp < 9000) {
      kind = event;
      since = now;
    }
  }
  uint32_t age = now - since;
  bool visible = kind != QUIET && age < 3200;
  if (visible || painted) {
    int bg = idle || menu ? BG : TILE;
    int color = kind == BLOCKED ? AMBER : MINT;
    int center = PANEL_W / 2;
    box(center - 60, 0, 120, 4, bg);
    if (visible) {
      int half = prefs.still ? 48 : 60 - abs((int)(age % 1600) - 800) / 16;
      box(center - half, 0, half * 2, 4, color);
    }
  }
  painted = visible;
  if (!visible)
    kind = QUIET;
}

static void ambient_view(void) {
  int cx = PANEL_W / 2, cy = PANEL_H / 2;
  int scale = TALL ? 8 : 11;
  int now = display_time();
  char value[16];
  clock_text(value, display_minutes(now));
  box(0, cy - 88, PANEL_W, 160, BG);
  text(cx - 29 * scale / 2, cy - 60, value, scale, INK);
  if (now < 0) {
    time_label(value, now);
    text(cx - 6 * (int)strlen(value), cy - 84, value, 2, AMBER);
  }
  for (int i = 0; i < 2; i++) {
    int level = (panel_links() & BIT(i)) && atomic_get(&key_sub[i]) == 1
                    ? panel_battery(BIT(i))
                    : -1;
    int x = cx - 108 + 122 * i;
    battery_badge(x, level, i, 2, cy + 28);
    if (level < 0 || level > 100)
      strcpy(value, (panel_links() & BIT(i)) ? "WAIT" : panel_sleeping(i) ? "ZZZ" : "OFF");
    else
      snprintk(value, sizeof value, "%d%%", level);
    text(x + 44, cy + 40, value, 2, DIM);
  }
}
