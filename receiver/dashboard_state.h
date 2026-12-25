#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

// H/v1 data begins at HID byte 9. The original 22 bytes are unchanged.
// A zero-filled tail from older hosts disables the optional usage layout.
enum { USAGE_VERSION = 22, USAGE_ROW = 5, USAGE_PAIR = 2 * USAGE_ROW,
       USAGE_BUSY = USAGE_VERSION + 1 + 2 * USAGE_PAIR,
       PROVIDERS = USAGE_BUSY + 1, CODEX_BANK = PROVIDERS + 1,
       DASHBOARD_BYTES = CODEX_BANK + 1 };
enum { AUTO_TAP, MANUAL_ONLY, AUTO_ONLY, MODE_LOADING };

enum { SHOW_HERDR = 1, SHOW_CLAUDE = 2, SHOW_CODEX = 4, SHOW_ALL = 7 };
// Zero padding from older hosts is not an explicit "hide all" selection.
static inline unsigned provider_mask(uint8_t tag) {
  return (tag & 0xf8) == 0x80 ? tag & SHOW_ALL : SHOW_ALL;
}
static inline int provider_count(unsigned mask) {
  return (mask & 1) + ((mask >> 1) & 1) + ((mask >> 2) & 1);
}
// Keep the tap targets and the painted tiles in the same coordinate system.
struct agent_tile { int x, y, w, h; };
static inline struct agent_tile agent_tile(unsigned mask, int i, bool tall, bool tray, bool usage) {
  int count = provider_count(mask), slot = provider_count(mask & ((1u << i) - 1));
  if (tall) {
    int height = usage ? (tray ? 66 : 100) : 48;
    int top = usage ? (tray ? 100 : 119) : (tray ? 122 : 185);
    return (struct agent_tile){10, top + (2 * slot + 3 - count) * (height + 8) / 2, 252, height};
  }
  int w = count == 3 ? 144 : count == 2 ? 220 : 296;
  int top = usage ? (tray ? 74 : 89) : (tray ? 77 : 109);
  return (struct agent_tile){(count == 1 ? 92 : 16) + slot * (w + 8), top, w,
                             usage ? (tray ? 94 : 134) : 76};
}
// Panel actions, dispatched only after a stationary single-finger release.
enum { TOGGLE_USAGE = 36, REFRESH_USAGE = 37 };
static inline int usage_gesture(unsigned mask, bool tall, bool tray, bool hidden,
                                int x, int y, uint32_t held_ms) {
  if (!(mask & (SHOW_CLAUDE | SHOW_CODEX))) return -1;
  for (int i = 0; i < 3; i++) {
    if (!(mask & (1u << i))) continue;
    struct agent_tile r = agent_tile(mask, i, tall, tray, !hidden);
    if (x < r.x || x >= r.x+r.w || y < r.y || y >= r.y+r.h) continue;
    if (held_ms >= 600) return TOGGLE_USAGE;
    // Only an expanded quota tile can request a Codex refresh.
    if (!hidden && i && (mask & SHOW_CODEX)) return REFRESH_USAGE;
  }
  return -1;
}

static inline bool fresh(uint32_t now, uint32_t stamp, uint32_t limit) {
  return stamp && now - stamp < limit;
}

struct return_view {
  unsigned page, menu;
  bool tray;
};

static inline uint32_t ambient_delay(uint32_t sleep_ms) {
  return sleep_ms && sleep_ms < 90000 ? sleep_ms / 2 : 45000;
}

enum alert_kind { QUIET, FINISHED, BLOCKED };
struct agent_watch {
  uint32_t stamp;
  uint8_t prior[19];
};
// Aggregate Herdr and its Claude/Codex subsets overlap. Coalesce each sample
// into one pulse, never interpreting CPU activity or a reconnect as an event.
static inline enum alert_kind agent_transition(struct agent_watch *watch,
                                               const uint8_t *data,
                                               uint32_t stamp) {
  enum alert_kind alert = QUIET;
  if (watch->stamp && stamp - watch->stamp < 9000 &&
      data[0] == watch->prior[0]) {
    for (int i = 0; i < 3; i++) {
      int row = 1 + 6 * i;
      if (data[row + 2] > watch->prior[row + 2])
        alert = BLOCKED;
      if (alert == QUIET && data[row + 3] > watch->prior[row + 3])
        alert = FINISHED;
    }
  }
  memcpy(watch->prior, data, sizeof watch->prior);
  watch->stamp = stamp;
  return alert;
}
