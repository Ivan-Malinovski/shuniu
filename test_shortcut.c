#include "receiver/shortcut.h"
#include <assert.h>
int main(void) {
  struct pad_shortcut s = {0};
  uint8_t b[25] = {[1] = 0, [2] = 20, [9] = 2, [10] = 90, [17] = 4, [18] = 180};
#define TOUCH(n, t) shortcut_sample(&s, b, n, t)
  assert(!TOUCH(1, 0) && !TOUCH(2, 30) && !TOUCH(3, 60));
  assert(!TOUCH(2, 100) && !TOUCH(1, 120) && TOUCH(0, 140));
  assert(!TOUCH(0, 150));
  assert(!TOUCH(3, 200) && TOUCH(0, 310));
  assert(!TOUCH(2, 0) && !TOUCH(0, 60));
  assert(!TOUCH(3, 0) && !TOUCH(4, 20) && !TOUCH(0, 50));
  assert(!TOUCH(3, 0) && !TOUCH(0, 400));
  assert(!TOUCH(1, 0) && !TOUCH(3, 180) && !TOUCH(0, 220));
  assert(!TOUCH(3, 0));
  b[10] += 35;
  assert(!TOUCH(3, 50) && !TOUCH(0, 90));
  assert(!TOUCH(3, UINT32_MAX - 40) && TOUCH(0, 45));
}
