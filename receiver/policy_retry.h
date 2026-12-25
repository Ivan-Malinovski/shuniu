#pragma once
#include <stdint.h>
#include <stdbool.h>
// Owned by signal_loop. Failed ATT writes back off independently per side;
// never exhaust a permanent quota on a temporary radio error.
struct policy_retry { uint32_t sent, connection, delay; unsigned mode; };
static inline bool policy_due(struct policy_retry *r, uint32_t now, uint32_t connection,
                              unsigned mode, int ack) {
  if (ack == (int)mode) { r->delay = 0; return false; }
  if (r->mode != mode || r->connection != connection || !ack) r->delay = 0;
  if (now - r->sent < r->delay) return false;
  r->mode = mode;
  r->connection = connection;
  r->sent = now;
  r->delay = !r->delay ? 5000 : r->delay >= 30000 ? 60000 : 2 * r->delay;
  return true;
}

// A V2 half queues its first radio change for up to five seconds. Only
// substitute a central update for the third already-acknowledged write.
// A new sleep word, unacknowledged write or successful match never qualifies.
static inline bool rescue_timing(const struct policy_retry *r, unsigned word,
                                  unsigned ack, unsigned measured, unsigned target) {
  return r->delay == 10000u && r->mode == word && ack == word && measured != target;
}
