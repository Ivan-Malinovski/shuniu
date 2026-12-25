#include "receiver/pad.h"
#include <assert.h>
int main(void) {
  struct pad_state s = {0};
#define SAMPLE(n, x, y, t) pad_sample(&s, n, x, y, t)
  for (int level=0; level<3; level++) {
    int carry=0, total=0;
    for(int i=0;i<5;i++) total+=pad_gain(-1,level,&carry);
    assert(total == -4-level && carry == 0);
  }
  int fraction = 0, distance = 0;
  for (int i = 0; i < 4; i++) distance += pad_slow(1, &fraction);
  assert(distance == 5 && fraction == 0);
  assert(pad_slow(-4, &fraction) == -5);
  SAMPLE(1, 70, 80, 0);
  assert(SAMPLE(1, 71, 79, 10).dx == 0);
  assert(SAMPLE(0, 0, 0, 50).button == 1);
  SAMPLE(1, 70, 80, 160);
  assert(SAMPLE(1, 70, 80, 275).button == 1);
  struct pad_event e = SAMPLE(1, 80, 75, 310);
  assert(e.button == 1 && e.dx == 20 && e.dy == -10);
  assert(!SAMPLE(0, 0, 0, 410).button);
  SAMPLE(1, 40, 40, 500);
  SAMPLE(2, 80, 80, 530);
  SAMPLE(1, 110, 110, 615);
  assert(SAMPLE(0, 0, 0, 620).button == 2);
  SAMPLE(2, 80, 80, 800);
  assert(SAMPLE(2, 80, 70, 810).sy == 0);
  assert(SAMPLE(2, 80, 59, 820).sy == 1);
  assert(SAMPLE(2, 120, 59, 840).sx == 2);
  assert(!SAMPLE(0, 0, 0, 850).click);
  SAMPLE(3, 120, 50, 900);
  assert(SAMPLE(3, 50, 60, 970).page == 7);
  assert(!SAMPLE(3, 20, 60, 980).page);
  assert(!SAMPLE(0, 0, 0, 990).click);
  SAMPLE(4, 20, 40, 1010);
  assert(!SAMPLE(0, 0, 0, 1020).click);
}
