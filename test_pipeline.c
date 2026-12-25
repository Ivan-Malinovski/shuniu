#include "receiver/battery_history.h"
#include "receiver/burst.h"
#include "receiver/policy_retry.h"
#include <assert.h>
#include <stdint.h>
static uint8_t frame[240 * 272];
#include "receiver/adaptive.h"
#include "receiver/wake.h"
#include "receiver/latency.h"
int main(void) {
  assert(!lat_seconds(0,0) && lat_seconds(42,60042) == 60);
  assert(lat_seconds(60041,60042)==1 && !lat_seconds(60042,60042));
  assert(!lat_seconds(4294967297LL,60042));
  struct lat_window w = {0};
  assert(!lat_summarize(&w).count);
  for (int i=0; i<=128; i++) lat_push(&w,i);
  struct lat_summary stats = lat_summarize(&w);
  assert(stats.count == 128 && stats.last == 128 && stats.median == 64);
  assert(stats.p95 == 122 && stats.p99 == 127 && stats.worst == 128);
  struct lat_clock c = {0}; uint32_t delay,err;
  assert(!lat_estimate(&c,0,0,&delay,&err));
  assert(!lat_sync(&c,0,501,0));
  assert(lat_sync(&c,UINT32_MAX-49,50,0xfffff0));
  assert(lat_estimate(&c,140,84,&delay,&err) && delay == 40 && err == 53);
  assert(!lat_estimate(&c,150001,84,&delay,&err));
  // Opposite asymmetric delays narrow the interval; slow reads cannot replace it.
  c = (struct lat_clock){0};
  assert(lat_sync(&c,1000,1200,4000));
  assert(lat_sync(&c,1630,1830,4500) && c.radius < 45);
  assert(lat_sync(&c,2000,2450,5000) && c.radius < 48);
  assert(lat_estimate(&c,2250,5050,&delay,&err) && delay < 50);
  assert(!lat_sync(&c,2900,3000,5500) && !c.valid);
  assert(setup_skip(true,true,false,120)==0);
  assert(setup_skip(false,true,true,120)==120);
  assert(setup_skip(false,false,true,120)==60);
  assert(setup_skip(false,false,true,30)==30);
  assert(!sleep_duration(1) && sleep_duration(2) == 3600000 && sleep_duration(3) == 900000);
  assert(!sleep_duration(policy_word(2,60,false,1800) | (1u<<28)));
  assert(sleep_duration(policy_word(3,120,true,1800) | (2u<<28)) == 30000);
  assert(sleep_expected(64400, 30000, 30000));
  assert(!sleep_expected(50000, 30000, 30000));
  assert(!sleep_expected(80000, 30000, 30000));
  assert(!sleep_expected(30000, 0, 0));
  assert(sleep_expected(25000, UINT32_MAX-9000, 30000));
  assert(valid_sleep(0) && valid_sleep(30) && valid_sleep(86400));
  assert(!valid_sleep(29) && !valid_sleep(86401));
  assert(!arm_custom(29999,60) && arm_custom(30000,60));
  assert(!arm_custom(UINT32_MAX,0) && arm_custom(0,30));
  assert(!arm_custom(1769999,1800) && arm_custom(1770000,1800));
  assert(policy_word(3,120,true,30) == (30u<<11 | 1024 | 480 | 3));
  struct adaptive_state a = {0}, fast = {.fast=true, .active=true};
  assert(test_live(10, UINT32_MAX-10) && !test_live(1,0));
  assert(test_live(TEST_MS,1) && !test_live(TEST_MS+1,1));
  assert(adaptive_target(&fast,9999,0,0)==30);
  assert(adaptive_target(&fast,10000,0,0)==60);
  assert(adaptive_target(&fast,20000,0,0)==120 && !fast.armed);
  assert(adaptive_target(&fast,30000,0,0)==120 && fast.armed);
  assert(adaptive_target(&fast,30001,0,1)==30 && !fast.armed);
  assert(half_policy(4, false) == 2 && half_policy(4, true) == 3);
  for (int i = 1; i <= 3; i++) {
    assert(half_policy(i, false) == (unsigned)i);
    assert(half_policy(i, true) == (unsigned)i);
  }
  for (unsigned next = 0; next < 2; next++) {
    assert(wake_pick(0, 0, next, false, false) == next);
    assert(wake_pick(0, 0, next, true, false) == WAKE_LISTEN);
    assert(wake_pick(0, 0, next, true, true) == next);
    assert(wake_pick(0, 1, next, true, false) == 0);
    assert(wake_pick(0, 2, next, true, false) == 1);
    assert(wake_pick(1, 1, next, true, false) == WAKE_LISTEN);
    assert(wake_pick(2, 3, next, true, false) == 0);
    assert(wake_pick(1, 0, next, true, true) == 1);
    assert(wake_pick(3, 3, next, true, true) == WAKE_LISTEN);
  }
  assert(policy_gap(1100, 1000, true) == 700);
  assert(policy_gap(1100, 1000, false) == 0);
  assert(policy_gap(1800, 1000, true) == 0);
  assert(policy_gap(100, UINT32_MAX-99, true) == 600);
  assert(wake_delta(120, 100) == UINT16_MAX && wake_delta(120, 300) == 180);
  for (int flags = 0; flags < 8; flags++)
    assert(wake_fast(flags & 1, flags & 2, flags & 4) == (flags == 1));
  assert(wake_delta(0,100) == UINT16_MAX && wake_delta(200,100) == UINT16_MAX);
  assert(wake_delta(100,100) == 0 && wake_delta(100,65635) == UINT16_MAX);
  assert(wake_delta(UINT32_MAX-50, 49) == 100);
  assert(!wake_trial_live(10, 0, true));
  assert(!wake_trial_live(10, 1, false));
  assert(wake_trial_live(50, UINT32_MAX-100, true));
  assert(!wake_trial_live(120001, 1, true));
  assert(!wake_trial_pick(0, true, true));
  assert(!wake_trial_pick(1, false, true));
  assert(!wake_trial_pick(1, true, false));
  assert(wake_trial_pick(1, true, true));
  assert(!wake_trial_recover(22000, 2000, 0, true));
  assert(!wake_trial_recover(22000, 2000, 20000, false));
  assert(!wake_trial_recover(21999, 2000, 0, false));
  assert(wake_trial_recover(22000, 2000, 17000, false));
  assert(timing_max(6, 30, true) == 6);
  assert(timing_matches(8, 120, 6, 120, true));
  assert(!timing_matches(8, 120, 6, 120, false));
  assert(!timing_matches(6, 60, 6, 120, true));
  assert(!timing_matches(8, 30, 6, 30, true));
  assert(121 * timing_max(6, 120, true) < 400 * 4);
  assert(adaptive_target(&a, 123, 0, 0) == 60);
  assert(adaptive_target(&a, UINT32_MAX-2000, 1, 0) == 30);
  assert(adaptive_target(&a, 5000, 1, 0) == 30);
  assert(adaptive_target(&a, 57000, 1, 1) == 30);
  assert(adaptive_target(&a, 356999, 1, 1) == 30);
  assert(adaptive_target(&a, 357000, 1, 1) == 60);
  assert(adaptive_target(&a, 956999, 1, 1) == 60 && !a.armed);
  assert(adaptive_target(&a, 957000, 1, 1) == 60 && a.armed);
  assert(adaptive_target(&a, 1856999, 1, 1) == 60);
  assert(adaptive_target(&a, 1857000, 1, 1) == 120);
  assert(!arm_custom(7169999,7200) && arm_custom(7170000,7200));
  struct policy_retry rescue = {.mode=1234, .delay=10000};
  assert(rescue_timing(&rescue,1234,1234,0,30));
  assert(!rescue_timing(&rescue,1234,1234,30,30));
  assert(!rescue_timing(&rescue,1234,0,0,30));
  assert(!rescue_timing(&rescue,1235,1234,0,30));
  rescue.delay=20000;
  assert(!rescue_timing(&rescue,1234,1234,0,30));
  assert(adaptive_target(&a, 57001, 1, 1) == 120 && a.armed);
  assert(adaptive_target(&a, 57002, 2, 1) == 30);
  assert(!a.armed);
  struct battery_log idle_log;
  struct battery_run idle_run = {.valid=true};
  battery_init(&idle_log);
  battery_sample(&idle_log, &idle_run, 1, 77, 120, false);
  assert(idle_log.plot[1][0] == 77 && !idle_run.valid);
  assert(!idle_log.rate[1][0].minutes && !idle_log.rate[1][1].minutes);
  battery_sample(&idle_log, &idle_run, 1, BAT_GAP, 120, false);
  assert(idle_log.plot[1][0] == BAT_GAP);
  // Exercise every start column and width, ending exactly at the frame edge.
  for (int x = 0; x < 480; x += 16)
    for (int w = 16; w <= 480 - x; w += 16)
      for (int h = 8; h <= 272; h += 8) {
        int offset = (272 - h) * 240 + x / 2;
        struct burst_cursor c = {frame + offset, w / 2, w / 2};
        int blocks = 0;
        for (int row = 0; row < h; row++)
          for (int dx = 0; dx < w; dx += 16) {
            assert(burst_block(&c) == frame + offset + row * 240 + dx / 2);
            blocks++;
          }
        assert(blocks % 2 == 0 && blocks / 2 == w * h / 32);
      }
  struct battery_log log;
  battery_init(&log);
  struct battery_run runs[2] = {{.valid = true}, {.valid = true}};
  uint32_t last = UINT32_MAX - 40000, now = last + 60000;
  assert(battery_due(&log, runs, &last, now) && runs[0].valid);
  assert(!battery_due(&log, runs, &last, now));
  log.plot[0][0] = 80;
  now += 93 * 60000 + 125;
  assert(battery_due(&log, runs, &last, now));
  assert(last == now - 125 && log.phase == 4 && log.head == 3);
  assert(!runs[0].valid && !runs[1].valid && log.plot[0][1] == BAT_GAP);
  assert(!battery_due(&log, runs, &last, now));
  assert(battery_due(&log, runs, &last, now + 96 * 30 * 60000));
  assert(log.plot[0][0] == BAT_GAP && log.head == 3 && log.phase == 4);
  struct policy_retry retry = {0};
  now = UINT32_MAX - 2000;
  assert(policy_due(&retry, now, 1, 1, 0));
  assert(policy_due(&retry, now + 5000, 1, 1, -1));
  assert(!policy_due(&retry, now + 10000, 1, 1, -1));
  assert(policy_due(&retry, now + 10000, 1, 2, -1));
  assert(policy_due(&retry, now + 10001, 2, 2, -1));
  for (int n = 1; n < 12; n++)
    assert(policy_due(&retry, now + 10001 + n * 60000, 2, 2, -1));
  assert(retry.delay == 60000);
  assert(!policy_due(&retry, now + 800000, 2, 2, 2));
  return 0;
}
