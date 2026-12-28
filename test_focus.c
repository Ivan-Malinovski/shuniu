#include "receiver/focus.h"
#include <assert.h>
#include <stdio.h>

int main(void) {
  struct focus_options o = FOCUS_DEFAULTS;
  assert(focus_valid(o));
  o.presets[2] = 100;
  assert(!focus_valid(o));
  o.presets[2] = 0;
  assert(!focus_valid(o));
  o.preset_seconds[2] = 1;
  assert(focus_valid(o));
  o.preset_seconds[2] = 60;
  assert(!focus_valid(o));
  o.preset_seconds[2] = 0;
  o.presets[2] = 10;
  o.rounds = 0;
  assert(!focus_valid(o));
  o.rounds = 4;
  struct focus_state s = {0};
  int64_t t = UINT32_MAX - 1000;
#define act(op, sec) focus_apply(&s, o, t, op, sec)
  assert(!act(FT_RESUME, 0) && !act(FT_PAUSE, 0) && !act(FT_SKIP, 0));
  assert(!act(FT_START, 6000) && !act(FT_START, 0));
  assert(act(FT_START, 5999));
  assert(!act(FT_POMODORO, 0) && !act(FT_START, 1));
  t += 1543;
  assert(act(FT_PAUSE, 0) && s.left_ms == 5997457 && focus_left(s) == 5998);
  t += 6000000;
  assert(act(FT_RESUME, 0));
  t += 5997456;
  assert(act(FT_STATUS, 0) && focus_left(s) == 1);
  t++;
  assert(act(FT_STATUS, 0) && s.phase == FT_DONE && !s.deadline && !s.left_ms);
  assert(s.finished_at == t);
  assert(act(FT_TOGGLE, 0) && focus_left(s) == 5999);
  int64_t expiry = s.deadline;
  t = expiry + 3210;
  assert(act(FT_STATUS, 0) && s.finished_at == expiry && s.phase == FT_DONE);
  assert(act(FT_CANCEL, 0) && !focus_active(s));
  assert(act(FT_POMODORO, 0));
  for (int i = 1; i <= 4; i++) {
    assert(s.phase == FT_WORK && s.round == i && focus_left(s) == 1500);
    t += 1500123;
    assert(act(FT_STATUS, 0) && s.phase == (i == 4 ? FT_LONG : FT_SHORT));
    assert(s.left_ms == (i == 4 ? 900000 : 300000) - 123);
    t += 901000;
    assert(act(FT_STATUS, 0) && s.waiting && !s.deadline && s.phase == FT_WORK);
    assert(act(FT_TOGGLE, 0) && !s.waiting);
  }
  assert(s.round == 1);
  o.flags = FT_AUTO_WORK;
  assert(act(FT_SKIP, 0) && s.waiting && s.phase == FT_SHORT);
  assert(act(FT_SKIP, 0) && s.deadline && s.round == 2);
  assert(act(FT_CANCEL, 0));
  o.flags |= FT_AUTO_BREAK;
  assert(act(FT_TOGGLE, 0) && s.round == 1 && s.phase == FT_WORK);
  t += 130LL * 60000 * 10000 + 4;
  assert(act(FT_STATUS, 0) && s.round == 1 && s.phase == FT_WORK &&
         s.left_ms == 1499996);
  assert(act(FT_TOGGLE, 0) && !s.deadline);
  puts("Timer and Pomodoro transitions passed");
}
