// The two battery tiles and bottom controls remain active on every page.
extern void panel_host(uint8_t *dst);
extern atomic_t agent_stamp, page_request;

static bool repaint = true;
#include "usage.inc"
static void pages(void) {
  static uint8_t prior[DASHBOARD_BYTES];
  uint8_t data[DASHBOARD_BYTES];
  bool usage = dashboard_read(data, prior);
  if (!repaint && !memcmp(data, prior, usage ? DASHBOARD_BYTES : page == 1 ? 19 : 22))
    return;
  const char *names[] = {"HERDR", "CLAUDE", "CODEX"};
  const char *meters[] = {"CPU", "RAM", "GPU"};
  for (int i = 0; i < 3; i++) {
    unsigned mask = page == PAGE_AGENTS ? data[PROVIDERS] : SHOW_ALL;
    if (!(mask & (1u << i))) continue;
    struct agent_tile tile = agent_tile(mask, i, false, tray, usage);
    int x = tile.x, dy = tile.y - 109;
    const uint8_t *r = data + 1 + i * 6;
    if (!repaint && (page == 1 ? same_agent(prior, data, i, usage)
                   : prior[19 + i] == data[19 + i]))
      continue;
    box(x, tile.y, tile.w, tile.h, TILE);
    text(x + 8, 115 + dy, page == 1 ? names[i] : meters[i], 2, DIM);
    if (usage && i == 2) reset_badge(data[CODEX_BANK], x + tile.w - 8, tile.y + 10);
    char buf[24];
    if (page == 2) {
      int v = data[19 + i];
      if (v > 100) {
        text(x + 8, 144 + dy, "--", 3, DIM);
        continue;
      }
      snprintk(buf, sizeof buf, "%d%%", v);
      text(x + 8, 138 + dy, buf, 3, INK);
      box(x + 8, 170 + dy, 128, 5, BG);
      box(x + 8, 170 + dy, 128 * v / 100, 5, v > 90 ? AMBER : MINT);
    } else if (!i && !data[0])
      text(x + 8, 144 + dy, "OFFLINE", 2, AMBER);
    else if (!r[0]) {
      text(x + 8, 140 + dy,
           r[5] == 2 ? "CPU ACTIVE"
           : r[5]    ? "OPEN"
           : i       ? "OFF"
                     : "EMPTY",
           2, r[5] == 2 ? MINT : DIM);
      if (i && r[5] && !usage)
        text(x + 8, 170 + dy, "PROCESS", 1, DIM);
    } else {
      int col = r[2] ? AMBER : r[1] ? MINT : INK;
      if (r[2])
        snprintk(buf, sizeof buf, "%d WAIT", r[2]);
      else if (r[1])
        snprintk(buf, sizeof buf, "%d RUN", r[1]);
      else if (r[3])
        snprintk(buf, sizeof buf, "%d DONE", r[3]);
      else
        strcpy(buf, r[4] ? "UNKNOWN" : "IDLE");
      text(x + 8, 140 + dy, buf, 2, col);
      snprintk(buf, sizeof buf, "%d TOTAL  %d RUN", r[0], r[1]);
      if (!usage || !i) text(x + 8, 169 + dy, buf, 1, DIM);
    }
    if (usage && !i) quota_hint(data, x + 8, 109 + dy + (tray ? 79 : 112));
    if (usage && i)
      quota_rows(data, i, x + 8, 109 + dy + (tray ? 51 : 61), tile.w - 16);
  }
  memcpy(prior, data, sizeof(data));
}
