#pragma once
#include <stdbool.h>
#include <stdint.h>

// Profile 4 is a central-only strategy. Existing halves understand 1..3.
#define ADAPTIVE 4
#define QUIET_MS 300000u
#define IDLE_MS 1800000u
#define ARM_MS 900000u // V1 only; V2 uses arm_custom independently
// V2 wire format (LE): legacy profile:2, latency:8, temporary:1, seconds:17, shared standby/armed:2.
static inline bool valid_sleep(uint32_t seconds) {
  return !seconds || (seconds >= 30 && seconds <= 86400);
}
static inline uint32_t policy_word(unsigned profile, unsigned latency,
                                   bool temporary, uint32_t seconds) {
  return profile | (latency << 2) | ((uint32_t)temporary << 10) | (seconds << 11);
}
// With custom Adaptive timers use the receiver for shared inactivity and the
// peripheral for the final 30 seconds. Zero always means stay awake.
static inline bool arm_custom(uint32_t elapsed, uint32_t seconds) {
  return seconds >= 30 && elapsed >= (seconds - 30) * 1000u;
}
// Receiver-only accelerated test. Absolute session length, not extended by keys.
#define TEST_MS 1200000u
static inline bool test_live(uint32_t now, uint32_t started) {
  return started && now - started < TEST_MS;
}
// Balanced prevents early sleep. After fifteen quiet minutes, a real switch
// to Endurance starts the existing peripheral's 15-minute policy_since guard.
static inline unsigned half_policy(unsigned mode, bool armed) {
  return mode == ADAPTIVE ? (armed ? 3 : 2) : mode;
}
// Do not keep resending an identical request rejected by the controller.
// First try the exact interval. The alternative keeps the minimum unchanged
// and lets idle links use 7.5..10 ms. At 120 skips even 10 ms fits 4 s.
static inline unsigned timing_max(unsigned interval, unsigned target, bool alternate) {
  return alternate && target >= 60 && interval == 6 ? 8 : interval;
}
static inline bool timing_matches(unsigned interval, unsigned latency,
                                  unsigned base, unsigned target, bool alternate) {
  return latency == target && interval >= base && interval <= timing_max(base, target, alternate);
}
struct adaptive_state { uint32_t last, left, right; bool active, idle, armed, fast; };
// One owner (signal worker). Use counters, not key identities or wall time.
static inline unsigned adaptive_target(struct adaptive_state *s, uint32_t now,
                                       uint32_t left, uint32_t right) {
  if (s->left != left || s->right != right) {
    s->left = left;
    s->right = right;
    s->active = true;
    s->idle = false;
    s->armed = false;
    s->last = now;
  } else if (now - s->last >= (s->fast ? 10000u : QUIET_MS)) {
    s->active = false;
    // Latch the quietest phase across the 32-bit uptime wrap.
    if (now - s->last >= (s->fast ? 20000u : IDLE_MS)) s->idle = true;
    if (now - s->last >= (s->fast ? 30000u : ARM_MS)) s->armed = true;
  }
  return s->active ? 30 : s->idle ? 120 : 60;
}

// Temporary receiver-only override. Cold starts still use the normal cap;
// only a bonded recovery after zero-latency setup may start at 120.
static inline unsigned setup_skip(bool fast, bool fixed, bool recovery, unsigned target) {
  if (fast) return 0;
  if (fixed && recovery) return 120;
  return target > 60 ? 60 : target;
}
