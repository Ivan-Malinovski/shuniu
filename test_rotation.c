#include "receiver/preferences.h"
#include "receiver/clock.h"
#include "receiver/orientation.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(void) {
  assert(brightness == 100);
  for (int tall=0; tall<2; tall++) {
    int y = tall ? 100 : 92;
    assert(light_hit(tall, 30, y) && light_hit(tall, 30+light_span(tall), y));
    assert(!light_hit(tall, 12, y-24) && !light_hit(tall, 30, y+24));
    assert(!light_hit(tall, 265, y));
    assert(light_value(tall, -200) == 5 && light_value(tall, 999) == 100);
    for (int pct=5; pct<=100; pct++) assert(light_value(tall,light_x(tall,pct)) == pct);
  }
  assert(!valid_angles(0) && !valid_angles(16));
  for (unsigned mask = 1; mask < 16; mask++) {
    assert(valid_angles(mask));
    for (int start = 0; start < 4; start++) {
      unsigned seen = 0;
      int angle = start;
      for (int step = 0; step < 4; step++) {
        angle = next_angle(angle, mask);
        seen |= 1u << angle;
      }
      assert(seen == mask);
    }
  }
  assert(next_angle(2, 12) == 3 && next_angle(3, 12) == 2);
  for (int t = 0; t < 1440; t++) {
    char actual[6], expected[12];
    clock_text(actual, t);
    snprintf(expected, sizeof expected, "%02d:%02d", t / 60, t % 60);
    assert(!strcmp(actual, expected));
  }
  for (int r = 0; r < 4; r++) {
    int tall = r & 1;
    assert(prefs_valid((struct preferences){2,4,2,1,30}));
    assert(!prefs_valid((struct preferences){.hidden=1}));
    assert(!prefs_valid((struct preferences){.theme=3}));
    for (int i=0;i<6;i++) {
      int x = tall ? 132 : 120 + 234*(i%2);
      int y = tall ? 88 + 70*i : 81 + 72*(i/2);
      assert(menu_hit(tall,x,y,false)==21+i);
    }
    assert(menu_hit(tall,tall?220:430,22,false)==20);
    assert(menu_hit(tall,10,10,false)==-1);
    for (int slot = 0; slot < 4; slot++) {
      int x = tall ? 132 : 120 + 234 * (slot % 2);
      int y = tall ? 105 + 105 * slot : 98 + 108 * (slot / 2);
      assert(menu_hit(tall, x, y, true) == 21 + slot);
      assert(menu_hit(tall, x, y + 52, true) == -1);
    }
    for (int y = 0; y < (tall ? 480 : 272); y++)
      for (int x = 0; x < (tall ? 272 : 480); x++) {
        int a = x, b = y, w = 1, h = 1;
        native_rect(r, &a, &b, &w, &h);
        assert(a >= 0 && a < 480 && b >= 0 && b < 272);
        logical_point(r, &a, &b);
        assert(a == x && b == y);
      }
    for (int i = 0; i < 6; i++)
      assert(hit(tall, tall ? 50 + i % 3 * 86 : 50 + 76 * i,
                 tall ? 373 + 68 * (i / 3) : 229) == i);
    for (int y = 0; y < (tall ? 480 : 272); y++)
      for (int x = 0; x < (tall ? 272 : 480); x++) {
        int i = dashboard_hit(tall, x, y, 0, 1);
        assert(i < 0 || i >= 6);
      }
    assert(dashboard_hit(tall, tall ? 136 : 362, tall ? 180 : 90, 1, 1) == 13);
    assert(dashboard_hit(tall, 100, tall ? 469 : 265, 0, 0) == 11);
    assert(dashboard_hit(tall, 100, tall ? 330 : 185, 1, 0) == 12);
    assert(dashboard_hit(tall, tall ? 240 : 445, 18, 0, 0) == 14);
    assert(dashboard_hit(tall, tall ? 203 : 396, 18, 1, 0) == 14);
    for (int x = (tall ? 230 : 438); x < (tall ? 272 : 480); x++)
      for (int open = 0; open <= 1; open++)
        assert(dashboard_hit(tall, x, 18, open, 0) == 14);
    for (int x = 0; x < (tall ? 272 : 480); x++)
      assert(dashboard_hit(tall, x, 18, 1, 0) == dashboard_hit(tall, x, 18, 0, 0));
    assert(hit(tall, 22, 22) == 9);
    assert(hit(tall, tall ? 220 : 400, 20) == -1);
  }
}
