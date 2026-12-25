static bool dashboard_read(uint8_t *data, const uint8_t *prior) {
  panel_host(data);
  if (page != PAGE_AGENTS) return false;
  unsigned mask = visible_agents();
  data[PROVIDERS] = mask;
  // H/v1 byte 54: 0 = unknown, 1 = empty, 2..101 = one or more resets.
  // Only a usable reset warrants a badge or a shorter activity label.
  if (data[CODEX_BANK] < 2 || data[CODEX_BANK] > 101) data[CODEX_BANK] = 0;
  if (usage_hidden || !(mask & (SHOW_CLAUDE | SHOW_CODEX))) data[USAGE_VERSION] = 0;
  bool usage = data[USAGE_VERSION] == 1;
  if ((prior[USAGE_VERSION] == 1) != usage || prior[PROVIDERS] != mask) {
    int top = TALL ? 96 : 68;
    box(0, top, PANEL_W, CONTENT_END - 22 - top, BG);
    repaint = true;
  }
  if (!mask && repaint)
    text((PANEL_W - 120) / 2, TALL ? 195 : 117, "AGENTS OFF", 2, DIM);
  return usage;
}

// Both orientations use the same H/v1 extension. Keep the two 5-byte rows
// per provider together; never infer a missing session from another limit.
static const uint8_t *quota_pair(const uint8_t *data, int i) {
  return data + USAGE_VERSION + 1 + (i - 1) * USAGE_PAIR;
}
static bool same_agent(const uint8_t *prior, const uint8_t *data, int i, bool usage) {
  if (usage && i == 2 && prior[CODEX_BANK] != data[CODEX_BANK]) return false;
  int offset = 1 + 6 * i;
  return prior[0] == data[0] && !memcmp(prior + offset, data + offset, 6) &&
      (!usage || (!i ? prior[USAGE_BUSY] == data[USAGE_BUSY] :
          !memcmp(quota_pair(prior, i), quota_pair(data, i), USAGE_PAIR)));
}
static void reset_badge(uint8_t bank, int right, int y) {
  if (!bank) return;
  char value[12];
  if (bank == 101) strcpy(value, "RESETS 99+");
  else snprintk(value, sizeof value, "RESETS %d", bank - 1);
  text(right - 6 * (int)strlen(value), y, value, 1, MINT);
}
static void quota_hint(const uint8_t *data, int x, int y) {
  if (!(data[PROVIDERS] & SHOW_CODEX)) {
    text(x, y, "STATUS LINE", 1, DIM);
    return;
  }
  bool busy = data[USAGE_BUSY] == 2;
  text(x, y, busy ? "REFRESHING" : atomic_get(&usage_mode) == AUTO_ONLY ? "AUTO 5M" :
       atomic_get(&usage_mode) == MANUAL_ONLY ? "TAP TO REFRESH" : "AUTO 5M + TAP",
       1, busy ? MINT : DIM);
}
static void quota_rows(const uint8_t *data, int i, int x, int y, int width) {
  const uint8_t *pair = quota_pair(data, i);
  int rows = 0;
  for (int j = 0; j < 2; j++) {
    const uint8_t *r = pair + USAGE_ROW * j;
    int span = r[0] | (r[1] << 8), left = r[2], reset = r[3] | (r[4] << 8);
    if (!span || left > 100) continue;
    char label[10], value[12], time[12];
    int unit = !(span % 1440) ? 1440 : !(span % 60) ? 60 : 1;
    snprintk(label, sizeof label, "%d%s", span / unit,
             unit == 1440 ? "D" : unit == 60 ? "H" : "M");
    snprintk(value, sizeof value, "%d%% LEFT", left);
    if (reset >= 1440)
      snprintk(time, sizeof time, "%dD%02dH", reset / 1440, reset / 60 % 24);
    else if (reset >= 60)
      snprintk(time, sizeof time, "%dH%02dM", reset / 60, reset % 60);
    else if (reset)
      snprintk(time, sizeof time, "%dM", reset);
    else
      strcpy(time, "--");
    // A tick shows how much budget would remain at a steady pace.
    bool pace = reset && reset <= span;
    int color = left <= 10 || (pace && (left + 15) * span < reset * 100) ? AMBER : MINT;
    int scale = !tray && TALL ? 2 : 1;
    int bar = y + (tray ? 10 : 18);
    text(x, y, label, 1, DIM);
    text(x + (width - 6 * scale * (int)strlen(value)) / 2, y, value, scale, color);
    text(x + width - 6 * (int)strlen(time), y, time, 1, INK);
    box(x, bar, width, 4, BG);
    if (left) box(x, bar, MAX(1, width * left / 100), 4, color);
    if (pace) box(x + (width - 2) * reset / span, bar - 1, 2, 6, INK);
    y += tray ? 20 : 32;
    rows++;
  }
  if (!rows) text(x, y, "NO QUOTA DATA", 1, DIM);
}
