// Run the firmware renderer against a bounds-checked display, without USB.
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "receiver/theme.h"
#define TALL tall
#define BIT(i) (1u << (i))
#define atomic_get(p) (*(p))
#define snprintk snprintf
typedef int atomic_t;
static bool tall, native_pad;
atomic_t secure_ms[2] = {35, 38}, discover_ms[2] = {60, 140}, subscribe_ms[2] = {18, 29};
atomic_t connect_ms[2], ready_ms[2] = {120, -1}, timing_requests[2], timing_rc[2] = {0, -16};
static unsigned menu, links, latency;
static int lines, values;
atomic_t link_timing[2], frames[2], presses_by_side[2], remembered[2];
static atomic_t key_sub[2], agent_stamp, clock_stamp, skipped_batches, transfer_us, transfer_count;
unsigned panel_latency(void) { return 60; }
unsigned panel_mv(unsigned side) { return side == 1 ? 3900 : 0; }
#include "receiver/latency.h"
static bool timing_active;
void lat_run(bool on) { timing_active = on; }
unsigned lat_remaining(void) { return timing_active ? 60 : 0; }
void lat_read(unsigned stream, struct lat_summary *out, uint16_t *error) {
  *out = (struct lat_summary){128,12,8,18,28,44};
  if (stream == LAT_RIGHT) out->count = 0;
  *error = 78;
}
int panel_counter(unsigned index) { assert(index < 18); return -123; }
static unsigned panel_links(void) { return links; }
static int panel_signal(int side) { return side ? -105 : 127; }
#include "receiver/connections.h"
unsigned host_output_slot(void) { return 0; }
uint8_t bt_mouse_slots;
bool host_pad_ready(void) { return false; }
bool host_mouse_ready(void) { return false; }
static bool usb_connected(void) { return true; }
static unsigned k_uptime_get_32(void) { return 123456; }
static unsigned k_uptime_get(void) { return 123456; }
static void box(int x, int y, int w, int h, int color) {
  (void)color;
  assert(x >= 0 && y >= 44 && x+w <= PANEL_W && y+h <= PANEL_H);
}
static void text(int x, int y, const char *s, int scale, int color) {
  int w = (int)strlen(s) * 6 * scale;
  box(x, y, w, scale*7, color);
  if (x == 12) {
    if (menu == 5 && y == PANEL_H - 18) assert(x + w <= PANEL_W - 48);
    else assert(x + w <= (tall ? (menu <= 5 || menu == 10 ? 103 : 162) : 180));
    lines++;
  } else {
    if (menu == 4 && !strcmp(s, latency == 60 ? "457.50" : "232.50")) values++;
  }
}
#include <stdlib.h>
#define MIN(a,b) ((a)<(b)?(a):(b))
static int panel_battery(unsigned side) { return side == 1 ? 80 : 90; }
static atomic_t activity;
typedef int (*settings_read_cb)(void *,void *,size_t);
static int settings_save_one(const char *key, void *data, size_t len) {
  (void)key; (void)data; (void)len; return 0;
}
static bool panel_sleeping(unsigned i) { (void)i; return false; }
#include "receiver/nerds.inc"
// Exercise history wrap and the real Adaptive schedule for 60 powered days.
#include "receiver/adaptive.h"
static void long_run(void) {
  struct battery_log log;
  struct battery_run samples[2] = {0};
  struct adaptive_state state = {0};
  battery_init(&log);
  uint32_t last = UINT32_MAX - 90000u, now = last, presses = 0;
  for (unsigned minute = 0; minute < 60 * 1440; ++minute) {
    now += 60000u;
    unsigned quiet = minute % 180;
    if (!quiet) ++presses;
    unsigned skip = adaptive_target(&state, now, presses, 0);
    assert(skip == (quiet < 5 ? 30u : quiet < 30 ? 60u : 120u));
    assert(arm_custom(now - state.last, 7200) == (quiet >= 120));
    assert(battery_due(&log, samples, &last, now));
    assert(!battery_due(&log, samples, &last, now));
    for (unsigned i = 0; i < 2; ++i)
      battery_sample(&log, &samples[i], i, quiet >= 120 ? BAT_GAP : 80 - i,
                     skip, !quiet);
    assert(battery_valid(&log));
    assert(log.head == ((minute + 1) / 30) % BAT_COLUMNS);
    assert(log.phase == (minute + 1) % 30);
  }
}
int main(void) {
  long_run();
  battery_init(&history);
  assert(battery_valid(&history));
  for (int m = 0; m < 2880; m++) {
    if (++history.phase == 30) battery_column(&history);
    battery_sample(&history, &runs[0], 0, 100 - m/100, 30, m % 2);
    battery_sample(&history, &runs[1], 1, 100 - m/200, 60, false);
  }
  assert(history.head == 0 && runs[0].active == 1440);
  assert(history.rate[0][0].points == 25 && history.rate[1][1].points == 10);
  assert(!history.rate[0][1].points && !history.rate[1][0].points);
  battery_sample(&history, &runs[0], 0, 98, 30, false);
  assert(!runs[0].rising);
  battery_sample(&history, &runs[0], 0, 98, 30, false);
  assert(runs[0].rising && !runs[0].minutes);
  battery_sample(&history, &runs[0], 0, BAT_GAP, 30, false);
  assert(!runs[0].valid && history.plot[0][0] == BAT_GAP);
  history.head = BAT_COLUMNS;
  assert(!battery_valid(&history));
  history.head = 0;
  (void)load_history;
  record_battery();
  for (int t = 0; t < 2; t++) {
    tall = t;
    for (links = 0; links <= 3; links++) {
      for (latency = 30; latency <= 60; latency += 30) {
        key_sub[0] = 1; key_sub[1] = -101;
        link_timing[0] = link_timing[1] = 6 | (latency << 16);
        presses_by_side[0] = 1234567890;
        for (menu = 4; menu <= 14; menu++) {
          if (menu == 9 || (menu > 10 && menu < 14)) continue;
          lines = values = 0;
          stats_view();
          assert(lines == (menu == 5 ? 7 : 10));
          if (menu == 4) assert(values == (int)((links & 1) + (links >> 1)));
        }
      }
    }
  }
}
