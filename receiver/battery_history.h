#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

// One call per powered minute. Each column covers 30 minutes; 255 means gap.
#define BAT_COLUMNS 96
#define BAT_GAP 255
struct drain {
  uint32_t minutes, points;
};
struct battery_log {
  struct drain rate[2][2]; // physical side, then negotiated latency 30/60
  uint8_t plot[2][BAT_COLUMNS];
  uint8_t head, phase;
};
struct battery_run {
  unsigned minutes, active, segment, sample_age;
  uint8_t start, low, previous, older, mode;
  bool valid, rising;
};
static inline void battery_init(struct battery_log *log) {
  memset(log, 0, sizeof *log);
  memset(log->plot, BAT_GAP, sizeof log->plot);
}
static inline bool battery_valid(const struct battery_log *log) {
  if (log->head >= BAT_COLUMNS || log->phase >= 30) return false;
  for (int i = 0; i < 2; i++) {
    for (int j = 0; j < BAT_COLUMNS; j++)
      if (log->plot[i][j] > 100 && log->plot[i][j] != BAT_GAP) return false;
    for (int j = 0; j < 2; j++) {
      struct drain d = log->rate[i][j];
      if (d.minutes > 100000 || d.points > 10000) return false;
    }
  }
  return true;
}
static inline void battery_column(struct battery_log *log) {
  log->head = (log->head + 1) % BAT_COLUMNS;
  log->phase = 0;
  log->plot[0][log->head] = log->plot[1][log->head] = BAT_GAP;
}
static inline int battery_mode(unsigned latency) {
  return latency == 30 ? 0 : latency == 60 ? 1 : -1;
}
static inline unsigned battery_median(unsigned a, unsigned b, unsigned c) {
  if (a > b) { unsigned t = a; a = b; b = t; }
  return b < c ? b : a > c ? a : c;
}
static inline void battery_sample(struct battery_log *log, struct battery_run *r,
                                  unsigned side, unsigned level, unsigned latency,
                                  bool active) {
  int mode = battery_mode(latency);
  // No calibrated 120 bucket in the persisted v1 log. Retain the graph
  // without treating the new phase as a disconnect or learned 60 sample.
  if (latency == 120 && level <= 100) {
    *r = (struct battery_run){0};
    log->plot[side][log->head] = level;
    return;
  }
  if (level > 100 || mode < 0) {
    *r = (struct battery_run){0};
    log->plot[side][log->head] = BAT_GAP;
    return;
  }
  if (!r->valid || r->mode != mode) {
    *r = (struct battery_run){.valid = true, .mode = mode, .start = level,
        .low = level, .previous = level, .older = level};
    log->plot[side][log->head] = level;
    return;
  }
  unsigned pct = battery_median(level, r->previous, r->older);
  r->older = r->previous;
  r->previous = level;
  log->plot[side][log->head] = pct;
  r->minutes++;
  r->active += active;
  r->segment++;
  r->sample_age++;
  // Treat sustained upward movement as a possible charge, not negative drain.
  if (pct >= r->low + 4u || (r->rising && pct > r->start)) {
    r->rising = true;
    r->minutes = r->active = r->segment = r->sample_age = 0;
    r->start = r->low = pct;
    return;
  }
  if (pct >= r->low) return;
  r->low = pct;
  r->sample_age = 0;
  if (r->start - pct >= 2) r->rising = false;
  unsigned drop = r->start - pct;
  // Never extrapolate from a single noisy step or an unconfirmed flat tail.
  if (drop < 5 || r->segment < 360) return;
  struct drain *d = &log->rate[side][mode];
  if (r->segment <= 43200 && drop <= 50) {
    if (d->minutes >= 14400 || d->points >= 100) {
      d->minutes /= 2;
      d->points /= 2;
    }
    d->minutes += r->segment;
    d->points += drop;
  }
  r->segment = 0;
  r->start = pct;
}

// Advance wall time once. A stalled worker cannot reconstruct missing samples.
static inline bool battery_due(struct battery_log *log, struct battery_run runs[2],
                               uint32_t *last, uint32_t now) {
  uint32_t minutes = (now - *last) / 60000u;
  if (!minutes) return false;
  *last += minutes * 60000u;
  if (minutes > 1) memset(runs, 0, 2 * sizeof *runs);
  unsigned total = log->phase + minutes;
  unsigned columns = total / 30;
  if (columns >= BAT_COLUMNS) {
    memset(log->plot, BAT_GAP, sizeof log->plot);
    log->head = (log->head + columns) % BAT_COLUMNS;
  } else {
    while (columns--) battery_column(log);
  }
  log->phase = total % 30;
  return true;
}
