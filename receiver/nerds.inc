// Read existing counters only. No flash reads, controller requests or device IDs.
extern atomic_t link_timing[2], frames[2], presses_by_side[2], remembered[2];
extern unsigned panel_latency(void), panel_mv(unsigned side);
extern int panel_counter(unsigned index);
static uint32_t stats_stamp;
static int stats_y(int row) { return 46 + row * (TALL ? 43 : 22); }
static void stats_text(int row, int end, int width, const char *s, int color) {
  int scale = (int)strlen(s) * 12 <= width ? 2 : 1;
  int y = stats_y(row), h = TALL ? 40 : 20;
  box(end - width, y, width, h, row & 1 ? TILE : BG);
  text(end - (int)strlen(s) * 6 * scale, y + (h - 7 * scale) / 2, s, scale, color);
}
static void stats_label(int row, const char *label) {
  int y = stats_y(row), h = TALL ? 40 : 20;
  box(6, y, PANEL_W - 12, h, row & 1 ? TILE : BG);
  text(12, y + (h - 14) / 2, label, 2, row ? DIM : AMBER);
}
static void stats_number(int row, int end, int width, int value, int color) {
  char s[16];
  snprintk(s, sizeof s, "%d", value);
  stats_text(row, end, width, s, color);
}
#include "battery_history.inc"
#include "battery_view.inc"
static void stats_links(void) {
  static const char *const labels[] = {"LINKS", "KEY SUB", "DBM", "MV", "INT MS",
                                       "BLE SKIP", "IDLE MS", "FRAMES", "PRESSES", "BONDED"};
  for (int row = 0; row < 10; row++) stats_label(row, TALL && row == 5 ? "SKIP" : labels[row]);
  unsigned links = panel_links();
  for (int i = 0; i < 2; i++) {
    int end = PANEL_W - 12 - (1 - i) * (TALL ? 81 : 150), width = TALL ? 76 : 142;
    bool up = links & BIT(i);
    int sub = atomic_get(&key_sub[i]);
    int color = up && sub == 1 ? MINT : AMBER;
    stats_text(0, end, width, i ? "RIGHT" : "LEFT", color);
    if (!up) stats_text(1, end, width, "OFF", DIM);
    else if (sub == 1) stats_text(1, end, width, "READY", color);
    else if (!sub) stats_text(1, end, width, "WAIT", color);
    else stats_number(1, end, width, sub, color);
    int dbm = panel_signal(i), mv = panel_mv(BIT(i));
    if (up && dbm != 127) stats_number(2, end, width, dbm, INK);
    else stats_text(2, end, width, "-", DIM);
    if (up && mv) stats_number(3, end, width, mv, INK);
    else stats_text(3, end, width, "-", DIM);
    uint32_t timing = atomic_get(&link_timing[i]);
    unsigned interval = timing & 65535, latency = timing >> 16;
    if (up && interval) {
      for (int row = 4; row <= 6; row += 2) {
        unsigned quarters = interval * 5 * (row == 4 ? 1 : latency + 1);
        char s[16];
        snprintk(s, sizeof s, "%u.%s", quarters / 4,
                 ((const char *[]){"00", "25", "50", "75"})[quarters % 4]);
        stats_text(row, end, width, s, INK);
      }
      stats_number(5, end, width, latency, latency == panel_latency() ? MINT : AMBER);
    } else for (int row = 4; row <= 6; row++) stats_text(row, end, width, "-", DIM);
    stats_number(7, end, width, atomic_get(&frames[i]), INK);
    stats_number(8, end, width, atomic_get(&presses_by_side[i]), INK);
    stats_text(9, end, width, atomic_get(&remembered[i]) ? "YES" : "NO", INK);
  }
}
extern atomic_t connect_ms[2], ready_ms[2], timing_requests[2], timing_rc[2];
extern atomic_t secure_ms[2], discover_ms[2], subscribe_ms[2];
static void timing_view(void) {
  static const char *const labels[] = {"TIMING", "LINK MS", "KEYS MS", "TARGET", "BLE SKIP", "UPDATES", "LAST RC", "ENC MS", "GATT MS", "CCC MS"};
  for (int row = 0; row < 10; row++) stats_label(row, TALL && row == 4 ? "SKIP" : labels[row]);
  for (int i = 0; i < 2; i++) {
    int end = PANEL_W - 12 - (1 - i) * (TALL ? 81 : 150), width = TALL ? 76 : 142;
    stats_text(0, end, width, i ? "RIGHT" : "LEFT", i ? AMBER : MINT);
    if (!(panel_links() & BIT(i))) { stats_text(1, end, width, "OFF", DIM); continue; }
    stats_number(1, end, width, atomic_get(&connect_ms[i]), INK);
    int ready = atomic_get(&ready_ms[i]);
    if (ready < 0) stats_text(2, end, width, "WAIT", DIM);
    else stats_number(2, end, width, ready, INK);
    stats_number(3, end, width, panel_latency(), INK);
    unsigned timing = atomic_get(&link_timing[i]);
    if (timing) stats_number(4, end, width, timing >> 16, (timing >> 16) == panel_latency() ? MINT : AMBER);
    else stats_text(4, end, width, "WAIT", DIM);
    stats_number(5, end, width, atomic_get(&timing_requests[i]), INK);
    int rc = atomic_get(&timing_rc[i]);
    stats_number(6, end, width, rc, rc ? AMBER : INK);
    atomic_t *phases[] = {secure_ms, discover_ms, subscribe_ms};
    for (int j = 0; j < 3; j++) {
      int elapsed = atomic_get(&phases[j][i]);
      if (elapsed < 0) stats_text(7+j, end, width, "WAIT", DIM);
      else stats_number(7+j, end, width, elapsed, INK);
    }
  }
}
#include "latency_view.inc"
static void stats_view(void) {
  stats_stamp = k_uptime_get_32();
  if (menu == 14) { latency_view(); return; }
  if (menu == 10) { timing_view(); return; }
  if (menu == 4) { stats_links(); return; }
  if (menu == 5) { battery_view(); return; }
  static const char *const labels[][10] = {
    {"RECEIVER", "UPTIME SEC", "USB", "USB RETRIES", "PAD MODE", "FEED AGE S",
     "CLOCK AGE S", "SKIPPED", "LAST US", "SENT"},
    {"BLUETOOTH", "SKIP GOAL", "RADIO INIT", "SCAN STAGE", "SCAN ERROR", "LINK ERROR",
     "FIRST DROP", "ATTEMPTS", "LEFT SUB", "RIGHT SUB"},
    {"STORAGE", "RECORDS", "MALFORMED", "LOADED", "PERSISTED", "SAVE RETRIES",
     "LOAD RC", "PROBE LEN", "STORE RC", "RETRY RC"}};
  int end = PANEL_W - 12, width = TALL ? 98 : 190;
  for (int row = 0; row < 10; row++) stats_label(row, labels[menu - 6][row]);
  stats_text(0, end, width, menu == 8 ? "BOOT" : "LIVE", DIM);
  if (menu == 6) {
    stats_number(1, end, width, k_uptime_get() / 1000, INK);
    stats_text(2, end, width, usb_connected() ? "READY" : "OFF", usb_connected() ? MINT : AMBER);
    stats_number(3, end, width, panel_counter(0), INK);
    stats_text(4, end, width, pad_route(native_pad) == BT_NATIVE ? "BT NATIVE" : pad_route(native_pad) == USB_NATIVE ? "NATIVE" : pad_route(native_pad) == BT_KEYS_ONLY ? "OFF" : "MOUSE", INK);
    for (int row = 5; row <= 6; row++) {
      uint32_t stamp = atomic_get(row == 5 ? &agent_stamp : &clock_stamp);
      if (stamp) stats_number(row, end, width, (k_uptime_get_32() - stamp) / 1000, INK);
      else stats_text(row, end, width, "NEVER", DIM);
    }
    stats_number(7, end, width, skipped_batches, INK);
    stats_number(8, end, width, atomic_get(&transfer_us), INK);
    stats_number(9, end, width, atomic_get(&transfer_count), INK);
  } else {
    for (int row = 1; row <= 9; row++) {
      int value = menu == 8 ? panel_counter(8 + row) :
                  row == 1 ? (int)panel_latency() : panel_counter(row - 1);
      stats_number(row, end, width, value, value < 0 ? AMBER : INK);
    }
  }
}
