#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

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
