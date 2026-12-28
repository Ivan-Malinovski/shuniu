// Single owner for the live timer. The renderer uses panel-thread snapshots,
// never holding the lock across LCD, USB or settings I/O.
#include "focus.h"
static struct focus_options focus_config = FOCUS_DEFAULTS;
static struct focus_state focus_live = {.last_seconds = 1500};
static struct focus_state countdown;
static struct focus_options timer_prefs = FOCUS_DEFAULTS;
static int64_t desktop_until;
static unsigned extra_seconds =
    300; // Panel-only selection, reset for each alarm.

#ifdef __ZEPHYR__
static struct k_spinlock focus_lock;
#define FOCUS_LOCK() k_spinlock_key_t key = k_spin_lock(&focus_lock)
#define FOCUS_UNLOCK() k_spin_unlock(&focus_lock, key)
#else
#define FOCUS_LOCK() ((void)0)
#define FOCUS_UNLOCK() ((void)0)
#endif
static bool focus_control(unsigned op, unsigned sec, struct focus_state *out) {
  FOCUS_LOCK();
  int64_t now = k_uptime_get();
  bool done = focus_live.phase == FT_DONE;
  bool ok = focus_apply(&focus_live, focus_config, now, op, sec);
  if (focus_live.phase != FT_DONE)
    desktop_until = 0;
  else if (!done && (focus_config.flags & FT_DESKTOP))
    desktop_until = focus_live.done_until;
  if (out)
    *out = focus_live;
  FOCUS_UNLOCK();
  return ok;
}
static void timer_action(unsigned op, unsigned sec) {
  int64_t previous_alarm = countdown.done_until;
  focus_control(op, sec, &countdown);
  if (countdown.phase == FT_DONE && countdown.done_until != previous_alarm)
    extra_seconds = 300;
  // Acknowledgment hides the alert without clearing DONE for scripts.
  if (countdown.phase == FT_DONE &&
      (!countdown.done_until || (!(timer_prefs.flags & FT_FULLSCREEN) &&
                                 k_uptime_get() >= countdown.done_until)))
    countdown = (struct focus_state){.last_seconds = countdown.last_seconds};
}
static bool timer_celebrating(void) {
  return countdown.phase == FT_DONE && (timer_prefs.flags & FT_FULLSCREEN);
}
enum finish_choice {
  FINISH_NONE,
  FINISH_MORE,
  FINISH_DISMISS,
  FINISH_MINUS,
  FINISH_PLUS
};
static void timer_finish(enum finish_choice choice) {
  if (choice == FINISH_MINUS || choice == FINISH_PLUS) {
    if (choice == FINISH_MINUS && extra_seconds > 15)
      extra_seconds -= extra_seconds <= 60 ? 15 : 60;
    if (choice == FINISH_PLUS && extra_seconds < 99 * 60)
      extra_seconds += extra_seconds < 60 ? 15 : 60;
    return;
  }
  if (choice != FINISH_MORE && choice != FINISH_DISMISS)
    return;
  // Ignore a lift from a previous alarm if a key or CLI changed the timer.
  FOCUS_LOCK();
  if (focus_live.phase == FT_DONE && focus_live.done_until &&
      focus_live.done_until == countdown.done_until) {
    if (choice == FINISH_MORE)
      focus_apply(&focus_live, focus_config, k_uptime_get(), FT_START,
                  extra_seconds);
    focus_live.done_until = desktop_until = 0;
  }
  FOCUS_UNLOCK();
  timer_action(FT_STATUS, 0);
}
static void timer_configure(struct focus_options o) {
  timer_action(FT_STATUS, 0);
  FOCUS_LOCK();
  timer_prefs = focus_config = o;
  if (!(o.flags & FT_DESKTOP))
    desktop_until = 0;
  FOCUS_UNLOCK();
}
bool timer_notice(void) {
  FOCUS_LOCK();
  bool notify = k_uptime_get() < desktop_until;
  desktop_until = 0;
  FOCUS_UNLOCK();
  return notify;
}
bool timer_report(unsigned op, unsigned seconds, uint8_t *dst) {
  struct focus_state s;
  bool ok = focus_control(op, seconds, &s);
  dst[0] = 1;
  dst[1] = op;
  dst[2] = ok;
  dst[3] = s.phase;
  dst[4] = s.deadline ? 1 : s.waiting ? 2 : 0;
  dst[5] = s.round;
  sys_put_le16(focus_left(s), dst + 6);
  sys_put_le16(s.total_ms / 1000, dst + 8);
  return ok;
}
enum { TIMER_PANEL = 16, TIMER_SETTINGS, TIMER_OPTIONS };
enum {
  TIMER_OPEN = 38,
  TIMER_QUICK,
  TIMER_MINUS,
  TIMER_PLUS,
  TIMER_DOWN,
  TIMER_UP,
  TIMER_SINGLE,
  TIMER_POMO,
  TIMER_GO,
  TIMER_STOP,
  TIMER_NEXT,
  TIMER_PICK,
  TIMER_MINUTES,
  TIMER_SECONDS,
  TIMER_PRESET,
  TIMER_STORE = TIMER_PRESET + FT_PRESETS
};
static bool custom_face(void);
static bool timer_hit(int x, int y) {
  if (custom_face()) return x >= 0 && x < PANEL_W && y >= 39 && y < CONTENT_END - 56;
  return x >= (TALL ? 12 : 6) && x < (TALL ? 260 : 222) &&
         y >= (TALL ? 56 : 42) && y < (TALL ? 147 : 116);
}
static bool timer_pomo, picking_preset, editing_seconds;
static int timer_seconds = 1500;
static void timer_open(void) {
  picking_preset = editing_seconds = false;
  timer_pomo = !countdown.last_seconds;
  if (!timer_pomo)
    timer_seconds = countdown.last_seconds;
  menu = TIMER_PANEL;
}
// Token for dirty checks; never poll the host or repaint on every ms.
static unsigned timer_controls(void) {
  return countdown.phase | countdown.round << 3 | (!!countdown.deadline << 7) |
         (countdown.waiting << 8);
}
static unsigned timer_stamp(void) {
  return focus_left(countdown) | timer_controls() << 13;
}
static const char *timer_label(void) {
  if (countdown.waiting)
    return "READY";
  if (focus_active(countdown) && !countdown.deadline)
    return "PAUSED";
  static const char *const phases[] = {"TIMER", "TIMER", "FOCUS",
                                       "BREAK", "LONG",  "DONE"};
  return phases[countdown.phase];
}
static int timer_ink(void) {
  return !countdown.deadline ? AMBER : countdown.phase >= FT_SHORT ? DIM : MINT;
}
