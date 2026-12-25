#include "receiver/theme.h"
#include "receiver/clock.h"
#include "receiver/dashboard_state.h"
#include <assert.h>
int main(void) {
  assert(ambient_delay(0) == 45000 && ambient_delay(60000) == 30000);
  assert(ambient_delay(600000) == 45000);
  assert(!fresh(1, 0, 9000) && fresh(9000, 1, 9000) && !fresh(9001, 1, 9000));
  assert(fresh(4, UINT32_MAX - 5, 9000));
  assert(fresh(75000, 1, 75000) && !fresh(75001, 1, 75000));
  assert(display_minutes(-1) == 0 && display_minutes(-1441) == 0);
  assert(display_minutes(-1440) == 1439 && display_minutes((7 << 14) | 62) == 62);
  unsigned local[] = {PAGE_HOME, PAGE_LAYERS, PAGE_TYPING, PAGE_PAD};
  assert(page_count(false) == 4 && page_count(true) == PAGE_COUNT);
  for (unsigned i = 0; i < PAGE_COUNT; i++) {
    assert(page_at(i, true) == sequence[i]);
    assert(page_at(i, false) == (i < 4 ? local[i] : PAGE_HOME));
  }
  struct agent_watch w = {0};
  uint8_t sample[22] = {1};
  sample[4] = 6;
  assert(agent_transition(&w, sample, 2000) == QUIET);
  sample[4]++;
  assert(agent_transition(&w, sample, 4000) == FINISHED);
  assert(agent_transition(&w, sample, 6000) == QUIET);
  sample[9]++;
  sample[16]++;
  assert(agent_transition(&w, sample, 8000) == BLOCKED);
  sample[9]--;
  assert(agent_transition(&w, sample, 10000) == QUIET);
  sample[9]++;
  assert(agent_transition(&w, sample, 21000) == QUIET);
  sample[0] = 0;
  sample[4] = 0;
  assert(agent_transition(&w, sample, 23000) == QUIET);
  sample[0] = 1;
  sample[4] = 7;
  assert(agent_transition(&w, sample, 25000) == QUIET);
  sample[18] = 2;
  assert(agent_transition(&w, sample, 27000) == QUIET);
}
