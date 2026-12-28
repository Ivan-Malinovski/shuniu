#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Values shared with the host's O/1 feature report. All times are monotonic ms.
enum focus_command {
  FT_STATUS,
  FT_START,
  FT_POMODORO,
  FT_PAUSE,
  FT_RESUME,
  FT_SKIP,
  FT_CANCEL,
  FT_TOGGLE
};
enum focus_phase { FT_IDLE, FT_COUNTDOWN, FT_WORK, FT_SHORT, FT_LONG, FT_DONE };
enum focus_option {
  FT_AUTO_BREAK = 1,
  FT_AUTO_WORK = 2,
  FT_AMBIENT = 4,
  FT_QUIET = 8,
  FT_DESKTOP = 16,
  FT_FULLSCREEN = 32
};
enum { FT_PRESETS = 5 };
struct focus_options {
  uint8_t work, short_rest, long_rest, rounds, flags;
  uint8_t presets[FT_PRESETS]; // minutes; keep the original settings prefix
  uint8_t preset_seconds[FT_PRESETS];
};
#define FOCUS_DEFAULTS                                                         \
  {25,                                                                         \
   5,                                                                          \
   15,                                                                         \
   4,                                                                          \
   FT_AUTO_BREAK | FT_AMBIENT | FT_DESKTOP | FT_FULLSCREEN,                    \
   {1, 5, 10, 15, 30},                                                         \
   {0}}
static inline bool focus_valid(struct focus_options o) {
  for (int i = 0; i < FT_PRESETS; i++)
    if ((!o.presets[i] && !o.preset_seconds[i]) || o.presets[i] > 99 ||
        o.preset_seconds[i] > 59)
      return false;
  return o.work && o.work <= 99 && o.short_rest && o.short_rest <= 99 &&
         o.long_rest && o.long_rest <= 99 && o.rounds && o.rounds <= 8 &&
         o.flags < 64;
}
struct focus_state {
  int64_t deadline;   // zero while paused or waiting for the next phase
  int64_t finished_at; // Actual countdown deadline, even when polled late
  int64_t done_until; // Subtle alert deadline; zero after dismissal
  uint32_t left_ms, total_ms;
  uint16_t last_seconds; // zero selects Pomodoro
  uint8_t phase, round;
  bool waiting;
};
static inline bool focus_active(struct focus_state s) {
  return s.phase != FT_IDLE && s.phase != FT_DONE;
}
static inline unsigned focus_left(struct focus_state s) {
  return (s.left_ms + 999) / 1000;
}
static inline void focus_begin(struct focus_state *s, uint8_t phase,
                               unsigned seconds, int64_t now, bool run) {
  s->phase = phase;
  s->left_ms = s->total_ms = seconds * 1000;
  s->deadline = run ? now + s->left_ms : 0;
  s->waiting = !run;
}
static inline void focus_next(struct focus_state *s, struct focus_options o,
                              int64_t at) {
  if (s->phase == FT_WORK) {
    bool last = s->round >= o.rounds;
    focus_begin(s, last ? FT_LONG : FT_SHORT,
                60u * (last ? o.long_rest : o.short_rest), at,
                o.flags & FT_AUTO_BREAK);
  } else {
    s->round = s->phase == FT_LONG || s->round >= o.rounds ? 1 : s->round + 1;
    focus_begin(s, FT_WORK, 60u * o.work, at, o.flags & FT_AUTO_WORK);
  }
}
static inline bool focus_apply(struct focus_state *s, struct focus_options o,
                               int64_t now, unsigned op, unsigned sec) {
  // Advance from the old deadline, not the next render time. Bound catch-up
  // even after a long scheduling gap (USB and key handlers share this path).
  while (s->deadline && now >= s->deadline) {
    if (s->phase == FT_COUNTDOWN) {
      s->phase = FT_DONE;
      s->finished_at = s->deadline;
      s->done_until = now + 10000;
      s->deadline = s->left_ms = 0;
      break;
    }
    if (s->phase == FT_LONG && (o.flags & 3) == 3) {
      int64_t cycle =
          (o.work * o.rounds + o.short_rest * (o.rounds - 1) + o.long_rest) *
          60000;
      s->deadline += (now - s->deadline) / cycle * cycle;
    }
    focus_next(s, o, s->deadline);
  }
  if (s->deadline)
    s->left_ms = s->deadline - now;
  if (op == FT_TOGGLE) {
    op = focus_active(*s) ? (s->deadline ? FT_PAUSE : FT_RESUME)
                          : (s->last_seconds ? FT_START : FT_POMODORO);
    sec = s->last_seconds;
  }
  switch (op) {
  case FT_STATUS:
    return true;
  case FT_START:
  case FT_POMODORO:
    if (focus_active(*s) || (op == FT_START && (!sec || sec > 5999)))
      return false;
    s->last_seconds = op == FT_START ? sec : 0;
    s->round = op == FT_START ? 0 : 1;
    focus_begin(s, op == FT_START ? FT_COUNTDOWN : FT_WORK,
                op == FT_START ? sec : 60u * o.work, now, true);
    return true;
  case FT_PAUSE:
    if (!s->deadline)
      return false;
    s->deadline = 0;
    return true;
  case FT_RESUME:
    if (!focus_active(*s) || s->deadline)
      return false;
    s->deadline = now + s->left_ms;
    s->waiting = false;
    return true;
  case FT_SKIP:
    if (!s->round)
      return false;
    focus_next(s, o, now);
    return true;
  case FT_CANCEL:
    *s = (struct focus_state){.last_seconds = s->last_seconds};
    return true;
  default:
    return false;
  }
}
