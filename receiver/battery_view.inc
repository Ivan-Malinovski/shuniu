static void battery_chart(void) {
  int top = stats_y(6) + 2, h = PANEL_H - top - 26, w = PANEL_W - 24;
  box(0, top, PANEL_W, PANEL_H - top, BG);
  for (int j = 0; j <= 2; j++) box(12, top + j * h / 2, w, 1, SKY);
  for (int side = 0; side < 2; side++) {
    int last = -1;
    for (int j = 0; j < BAT_COLUMNS; j++) {
      int n = (history.head + 1 + j) % BAT_COLUMNS;
      unsigned pct = history.plot[side][n];
      if (pct > 100) { last = -1; continue; }
      int y = top + (100 - pct) * (h - 3) / 100 + side;
      int x = 12 + j * w / BAT_COLUMNS, right = 12 + (j + 1) * w / BAT_COLUMNS;
      int color = side ? AMBER : MINT;
      if (last >= 0 && last != y) box(x, MIN(last, y), 1, abs(last - y) + 1, color);
      box(x, y, right - x, 2, color);
      last = y;
    }
  }
  text(12, PANEL_H - 18, history_error ? "SAVE ERROR" : "48H HISTORY", 2,
       history_error ? AMBER : DIM);
  text(PANEL_W - 48, PANEL_H - 18, "NOW", 2, DIM);
}
static void battery_view(void) {
  static const char *const labels[] = {"HALF", "LEVEL", "ETA", "DAY USE", "LEARNED", "QUALITY"};
  for (int row = 0; row < 6; row++) stats_label(row, labels[row]);
  for (int i = 0; i < 2; i++) {
    int end = PANEL_W - 12 - (1 - i) * (TALL ? 81 : 150), width = TALL ? 76 : 142;
    int color = i ? AMBER : MINT;
    stats_text(0, end, width, i ? "RIGHT" : "LEFT", color);
    int pct = panel_battery(BIT(i));
    bool up = (panel_links() & BIT(i)) && atomic_get(&key_sub[i]) == 1;
    const struct battery_run *r = &runs[i];
    int mode = battery_mode((uint32_t)atomic_get(&link_timing[i]) >> 16);
    char s[20];
    if (!up || pct < 0 || pct > 100) {
      stats_text(1, end, width, up ? "WAIT" : panel_sleeping(i) ? "ZZZ" : "OFF", DIM);
      continue;
    }
    snprintk(s, sizeof s, "%d%%", pct);
    stats_text(1, end, width, s, color);
    if (mode < 0 && ((uint32_t)atomic_get(&link_timing[i]) >> 16) == 120) {
      stats_text(2, end, width, "IDLE", DIM);
      continue;
    }
    if (!r->valid || mode != r->mode) {
      stats_text(2, end, width, "LEARNING", DIM);
      continue;
    }
    const struct drain *d = &history.rate[i][mode];
    unsigned fresh_drop = r->start - r->low;
    if (r->rising) stats_text(2, end, width, "RISING", AMBER);
    else if (!d->points || !d->minutes) stats_text(2, end, width, "LEARNING", DIM);
    else if (r->sample_age > 1440) stats_text(2, end, width, "STALE", DIM);
    else if (r->minutes < 60 || (!fresh_drop && r->minutes < 360))
      stats_text(2, end, width, "CHECKING", DIM);
    else {
      unsigned hours = (pct * d->minutes / d->points + 30) / 60;
      if (hours >= 48) snprintk(s, sizeof s, "%uD %uH", hours / 24, hours % 24);
      else snprintk(s, sizeof s, "%uH", hours);
      stats_text(2, end, width, s, color);
    }
    if (d->minutes) {
      unsigned rate = (d->points * 14400 + d->minutes / 2) / d->minutes;
      snprintk(s, sizeof s, "%u.%u%%", rate / 10, rate % 10);
      stats_text(3, end, width, s, INK);
    } else stats_text(3, end, width, "LEARNING", DIM);
    snprintk(s, sizeof s, "%uH %u%%", d->minutes / 60, d->points);
    stats_text(4, end, width, s, INK);
    const char *quality = r->rising || r->sample_age > 1440 ? "PAUSED" :
        !d->points ? "LEARNING" : r->minutes < 360 ? "LOW" :
        d->points >= 20 && d->minutes >= 1440 ? "BETTER" : "EARLY";
    stats_text(5, end, width, quality, DIM);
  }
  battery_chart();
}
