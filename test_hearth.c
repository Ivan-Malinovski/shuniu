#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include "receiver/theme.h"
#include "receiver/receiver_power.h"
static struct receiver_power supply;
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
static int TALL, tray, draws, smoke_only;
static struct { int still; } prefs;
static uint32_t tick;
static uint32_t k_uptime_get_32(void) { return tick; }
static void box(int x, int y, int w, int h, int color) {
  (void)color;
  assert(x >= 0 && x + w <= PANEL_W && w > 0);
  assert(y >= 39 && y + h <= CONTENT_END - 53 && h > 0);
  if (smoke_only) {
    int left = (TALL ? 146 : 368) + 13;
    assert(x >= left && x + w <= left + 22);
    assert(y >= CONTENT_END - 151 && y + h <= CONTENT_END - 121);
  }
  draws++;
}
#include "receiver/themes/cabin.inc"
int main(void) {
  assert(light_at(-1) == NIGHT && light_at(6) == DAWN && light_at(8) == DAY);
  assert(light_at(17) == SUNSET && light_at(20) == NIGHT);
  for (TALL = 0; TALL <= 1; TALL++)
    for (tray = 0; tray <= 1; tray++)
      for (int hour = -1; hour < 24; hour++) {
        int now = hour < 0 ? -1 : (1 << 14) + hour * 60;
        int ground = CONTENT_END - 56;
        smoke_only = prefs.still = 0;
        assert(living_hearth(ground, now, true));
        smoke_only = 1;
        draws = 0;
        tick += 900;
        assert(!living_hearth(ground, now, false));
        assert(draws == (light_at(hour) == DAY ? 0 : 6));
        prefs.still = 1;
        living_hearth(ground, now, false);
        draws = 0;
        tick += 900;
        living_hearth(ground, now, false);
        assert(!draws);
      }
}
