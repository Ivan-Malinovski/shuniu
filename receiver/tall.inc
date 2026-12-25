static void portrait_cards(void) {
  static uint8_t prior[DASHBOARD_BYTES];
  char buf[24];
  uint8_t data[DASHBOARD_BYTES];
  bool usage = dashboard_read(data, prior);
  const char *names[] = {"HERDR", "CLAUDE", "CODEX"},
             *meters[] = {"CPU", "RAM", "GPU"};
  for (int i = 0; i < 3; i++) {
    unsigned mask = page == PAGE_AGENTS ? data[PROVIDERS] : SHOW_ALL;
    if (!(mask & (1u << i))) continue;
    const uint8_t *r = data + 1 + i * 6;
    if (!repaint &&
        (page == 2 ? data[19 + i] == prior[19 + i]
                   : same_agent(prior, data, i, usage)))
      continue;
    struct agent_tile tile = agent_tile(mask, i, true, tray, usage);
    int y = tile.y, height = tile.h, v = data[19 + i], col = AMBER;
    bool banked = usage && i == 2 && data[CODEX_BANK];
    if (page == 2) {
      if (v > 100)
        strcpy(buf, "--");
      else
        snprintk(buf, sizeof buf, "%d%%", v);
      col = v > 90 ? AMBER : MINT;
    } else if (!i && !data[0])
      strcpy(buf, "OFFLINE");
    else if (!r[0]) {
      strcpy(buf, r[5] == 2 ? (banked ? "ACTIVE" : "CPU ACTIVE") : r[5] ? "OPEN" : "OFF");
      col = r[5] == 2 ? MINT : DIM;
    } else if (r[2])
      snprintk(buf, sizeof buf, "%d WAIT", r[2]);
    else if (r[1]) {
      snprintk(buf, sizeof buf, "%d RUN", r[1]);
      col = MINT;
    } else {
      col = INK;
      if (r[3])
        snprintk(buf, sizeof buf, "%d DONE", r[3]);
      else
        strcpy(buf, r[4] ? "UNKNOWN" : "IDLE");
    }
    box(10, y, 252, height, TILE);
    text(18, y + 9, page == 2 ? meters[i] : names[i], 2, INK);
    if (banked) reset_badge(data[CODEX_BANK], 148, y + 13);
    text(254 - 12 * (int)strlen(buf), y + 9, buf, 2, col);
    if (page == 2 && v <= 100)
      box(18, y + 34, 236 * v / 100, 5, col);
    if (usage && !i) quota_hint(data, 18, y + height - 15);
    if (usage && i)
      quota_rows(data, i, 18, y + (tray ? 27 : 32), 236);
    else if (page == 1 && r[0]) {
      snprintk(buf, sizeof buf, "%d TOTAL  %d RUN", r[0], r[1]);
      text(18, y + 32, buf, 1, DIM);
    }
  }
  memcpy(prior, data, sizeof prior);
}
