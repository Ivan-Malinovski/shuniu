#pragma once
#include <stdbool.h>
#include <stdint.h>

// Bit 0 = left, bit 1 = right. Listen continuously for known peers.
// Direct initiation is reserved for provisioning or scanner failure.
static inline uint32_t policy_gap(uint32_t now, uint32_t sent, bool other) {
  uint32_t age = now - sent;
  return other && sent && age < 800u ? 800u - age : 0;
}
#define WAKE_LISTEN 2u
static inline unsigned wake_pick(unsigned connected, unsigned seen, unsigned next,
                                 bool listen, bool expired) {
  unsigned available = seen & ~connected & 3u;
  if (!available && listen && !expired) return WAKE_LISTEN;
  if (!available) available = 3u & ~connected;
  if (!available) return WAKE_LISTEN;
  return available & (1u << next) ? next : (next ^ 1u);
}

// Only accelerate bonded starts and observed wakes. Recovery is sticky for
// that side until receiver reboot: never loop through idle disconnects.
static inline bool wake_fast(bool bonded, bool probe, bool fallback) {
  return bonded && !probe && !fallback;
}
static inline uint16_t wake_delta(uint32_t from, uint32_t to) {
  uint32_t ms = to - from;
  return from && to && ms < UINT16_MAX ? (uint16_t)ms : UINT16_MAX;
}
// Retain the right-only measurement command for older test clients.
static inline bool wake_trial_live(uint32_t now, uint32_t armed, bool testing) {
  return testing && armed && now - armed < 120000u;
}
static inline bool wake_trial_pick(unsigned side, bool advertised, bool live) {
  return live && side == 1 && advertised;
}
static inline bool wake_trial_recover(uint32_t now, uint32_t since, uint32_t last,
                                      bool held) {
  return since && now - since >= 20000u && now - last >= 5000u && !held;
}

// Acknowledged sleep timer plus BLE supervision/worker slack, never
// a claim of connectivity. Identical radio retries do not restart the timer.
static inline unsigned sleep_duration(unsigned word) {
  unsigned shared = word >> 28;
  if (shared) return shared == 2 ? 30000u : 0u;
  if (word <= 3) return word == 2 ? 3600000u : word == 3 ? 900000u : 0u;
  return ((word >> 11) & 0x1ffffu) * 1000u;
}
static inline bool sleep_expected(uint32_t now, uint32_t last, uint32_t duration) {
  uint32_t elapsed = now - last;
  return duration && elapsed + 1000u >= duration && elapsed <= duration + 15000u;
}
