#pragma once
// The legacy display1 settings record is deliberately unchanged.
enum landscape { WINTER, LAKESIDE };
static enum landscape landscape = WINTER;
static bool colour_enabled;
// Volatile UI preference, not part of the persisted display record.
static bool orbit_on;
static uint32_t orbit_start;
static inline void orbit_toggle(uint32_t now) {
  orbit_on = colour_enabled && !orbit_on;
  orbit_start = now;
}
