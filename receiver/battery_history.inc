#include "battery_history.h"
static struct battery_log history;
static struct battery_run runs[2];
static bool history_error;
static int load_history(const char *key, size_t len, settings_read_cb read,
                        void *arg, void *unused) {
  (void)unused;
  if ((!key || !*key) && len == sizeof history &&
      read(arg, &history, len) == (int)len && battery_valid(&history)) {
    // Receiver uptime cannot tell us how long power was lost. Break the line.
    battery_column(&history);
    battery_column(&history);
  } else battery_init(&history);
  return 0;
}
static void record_battery(void) {
  static uint32_t last;
  static int prior[2];
  static unsigned checkpoint;
  uint32_t now = k_uptime_get_32();
  if (!battery_due(&history, runs, &last, now)) return;
  unsigned links = panel_links();
  for (int i = 0; i < 2; i++) {
    bool up = (links & BIT(i)) && atomic_get(&key_sub[i]) == 1;
    int count = atomic_get(&presses_by_side[i]);
    unsigned latency = (uint32_t)atomic_get(&link_timing[i]) >> 16;
    battery_sample(&history, &runs[i], i, up ? panel_battery(BIT(i)) : BAT_GAP,
                   latency, count != prior[i]);
    prior[i] = count;
  }
  // At most eight checkpoints per powered day. Avoid writes during typing.
  if (++checkpoint >= 180 && now - (uint32_t)atomic_get(&activity) > 5000) {
    history_error = settings_save_one("panel/battery1", &history, sizeof history) != 0;
    checkpoint = 0;
  }
}
