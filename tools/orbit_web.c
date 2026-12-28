// Standalone preview ABI. No host imports, keyboard data or files.
#include "../receiver/orbit.h"
#define SIDE 512
static uint16_t rgb[SIDE * SIDE], depth[SIDE * SIDE];
static uint32_t rgba[SIDE * SIDE];
static struct orbit_scene scene = {.pixels = rgb, .depth = depth};
unsigned triangles(void) { return scene.triangles; }
unsigned fragments(void) { return scene.shaded; }
uint32_t *draw(int size, int yaw, int pitch, int phase, int left, int right, unsigned flags) {
  if (size < 64 || size > SIDE || (unsigned)left > 12 || (unsigned)right > 12) return 0;
  scene.size = scene.stride = size;
  scene.wire = flags & 4;
  orbit_render(&scene, yaw & 1023, pitch & 1023, phase & 1023, left, right, flags & 1, flags & 2, 0);
  for (int i = 0; i < size * size; ++i) {
    unsigned c = rgb[i];
    rgba[i] = !depth[i] ? 0 : 0xff000000u | ((c & 31) * 255 / 31 << 16) |
        ((c >> 5 & 63) * 255 / 63 << 8) | ((c >> 11) * 255 / 31);
  }
  return rgba;
}
