#include "receiver/dirty.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
static struct tile_cache cache;
static unsigned char image[480 * 272 / 2], panel[sizeof image];
static unsigned written;
static void send(int x, int y, int w, int h) {
  assert(x >= 0 && y >= 0 && x + w <= 480 && y + h <= 272 && w > 0 && h > 0);
  for (int j = y; j < y + h; j++)
    memcpy(panel + j * 240 + x / 2, image + j * 240 + x / 2, w / 2);
  written += w * h;
}
static unsigned check(void) {
  written = 0;
  unsigned n = present_tiles(&cache, image, send);
  assert(written == n && !memcmp(panel, image, sizeof image) && !cache.pending);
  return n;
}
int main(void) {
  touch_rect(&cache, 0, 0, 480, 272);
  assert(check() == 480 * 272);
  touch_rect(&cache, 0, 0, 480, 272);
  assert(check() == 0);
  touch_rect(&cache, 9, 112, 112, 40);
  for (int y = 112; y < 152; y++)
    memset(image + y * 240 + 5, 0xff, 55);
  printf("single modifier fixture: %u pixels\n", check());
  assert(written == 5120);
  for (int i = 0; i < 500; i++) {
    for (int j = 0; j < 20; j++) {
      int x = rand() % 480, y = rand() % 272, w = 1 + rand() % (480 - x),
          h = 1 + rand() % (272 - y);
      touch_rect(&cache, x, y, w, h);
      image[(y * 480 + x) / 2] ^= 1 << (4 * (x & 1));
      image[((y + h - 1) * 480 + x + w - 1) / 2] ^= 1
                                                    << (4 * ((x + w - 1) & 1));
    }
    check();
  }
}
