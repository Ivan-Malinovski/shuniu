// SPDX-License-Identifier: MIT
// Shunya / Orbit. An integer, orthographic miniature for the Typing page.
// Local model coordinates: +Y up, +Z toward us. One turn is 1024 units.
// No heap, libc, trigonometric library, mutable globals or RTOS dependencies.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#ifndef ORBIT_CONST
#define ORBIT_CONST
#endif
enum { ORBIT_SIZE = 192 };
struct orbit_point {
  int x, y, z;
};
struct orbit_scene {
  uint16_t *pixels, *depth;
  int stride, size, sin_y, cos_y, sin_p, cos_p;
  unsigned triangles, shaded;
  bool wire;
};
// Quarter wave, Q10, linearly interpolated. Negative angles wrap too.
static inline int orbit_sin(int angle) {
  static const int16_t table[] ORBIT_CONST = {0,   100, 200, 297, 392, 483,  569,  650, 724,
                                  792, 851, 903, 946, 980, 1004, 1019, 1024};
  unsigned u = (unsigned)angle & 511;
  if (u > 256)
    u = 512 - u;
  int i = u >> 4;
  int s = table[i];
  if (u & 15)
    s += ((table[i + 1] - s) * (int)(u & 15) + 8) >> 4;
  return (angle & 512) ? -s : s;
}
static inline int orbit_scale(int x, int n) { return (x * n + 512) >> 10; }
// Input in sixteenths of a model unit. Round projected positions only once.
static inline struct orbit_point orbit_project(const struct orbit_scene *s,
                                               int x, int y, int z) {
  int a = (x * s->cos_y + z * s->sin_y) >> 10;
  int b = (z * s->cos_y - x * s->sin_y) >> 10;
  int v = (y * s->cos_p - b * s->sin_p) >> 10;
  int d = (b * s->cos_p + y * s->sin_p) >> 10;
  const int unit = ORBIT_SIZE * 16;
  return (struct orbit_point){
      s->size / 2 + ((a + unit) * s->size + unit / 2) / unit - s->size,
      s->size / 2 + ((unit - v) * s->size + unit / 2) / unit - s->size,
      4096 + d};
}
static inline uint16_t orbit_paint(unsigned rgb, int light) {
  unsigned r = (rgb >> 16) * light >> 8, g = (rgb >> 8 & 255) * light >> 8,
           b = (rgb & 255) * light >> 8;
  if (r > 255)
    r = 255;
  if (g > 255)
    g = 255;
  if (b > 255)
    b = 255;
  return (r >> 3) << 11 | (g >> 2) << 5 | (b >> 3);
}
// The split renderer shares the same geometry and fill rules. Core 1 can
// publish sorted triangles with their edge slopes, never surface pointers.
struct orbit_face {
  int16_t ax, ay, az, bx, by, bz, cx, cy, cz;
  uint16_t colour;
  int dx, dz, ex[2], ez[2];
};
#ifdef ORBIT_PRODUCER
static void orbit_emit(const struct orbit_face *face);
#else
// Triangles use half-open edges. Depth is interpolated along both edges,
// then along the span; no divides or function calls inside the pixel loop.
static void orbit_fill(struct orbit_scene *s, const struct orbit_face *f) {
  struct orbit_point a = {f->ax, f->ay, f->az}, b = {f->bx, f->by, f->bz},
                     c = {f->cx, f->cy, f->cz};
  int dx = f->dx, dz = f->dz;
  uint16_t colour = f->colour;
  int lx = a.x * 1024 + 512, lz = a.z * 1024;
  for (int half = 0; half < 2; half++) {
    struct orbit_point p = half ? b : a, q = half ? c : b;
    int h = q.y - p.y;
    if (!h)
      continue;
    int ex = f->ex[half], ez = f->ez[half];
    int rx = p.x * 1024 + 512, rz = p.z * 1024;
    for (int y = p.y; y < q.y; y++, lx += dx, lz += dz, rx += ex, rz += ez) {
      if ((unsigned)y >= (unsigned)s->size)
        continue;
      int x = lx >> 10, end = rx >> 10, z = lz, r = rz;
      if (x > end) {
        int k = x;
        x = end;
        end = k;
        z = rz;
        r = lz;
      }
      if (x == end || end <= 0 || x >= s->size)
        continue;
      int step = (r - z) / (end - x);
      if (x < 0) {
        z -= step * x;
        x = 0;
      }
      if (end > s->size)
        end = s->size;
      uint16_t *depth = s->depth + y * s->size,
               *out = s->pixels + y * s->stride;
      int start = x;
      for (; x < end; x++, z += step) {
        if ((z >> 10) < depth[x])
          continue;
        depth[x] = z >> 10;
        out[x] = s->wire
                     ? (x == start || x == end - 1 || y == a.y || y == c.y - 1
                            ? 0x9ffb
                            : 0x11a9)
                     : colour;
      }
      s->shaded += end - start;
    }
  }
}
#endif
static void orbit_triangle(struct orbit_scene *s, struct orbit_point a,
                           struct orbit_point b, struct orbit_point c,
                           uint16_t colour, bool both) {
  int winding = (b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y);
  if (!winding || (!both && winding < 0))
    return;
  ++s->triangles;
  struct orbit_point t;
  if (a.y > b.y) {
    t = a;
    a = b;
    b = t;
  }
  if (a.y > c.y) {
    t = a;
    a = c;
    c = t;
  }
  if (b.y > c.y) {
    t = b;
    b = c;
    c = t;
  }
  struct orbit_face f = {.ax=a.x, .ay=a.y, .az=a.z, .bx=b.x, .by=b.y, .bz=b.z,
                         .cx=c.x, .cy=c.y, .cz=c.z, .colour=colour,
                         .dx=(c.x-a.x)*1024/(c.y-a.y), .dz=(c.z-a.z)*1024/(c.y-a.y)};
  for (int i = 0; i < 2; i++) {
    struct orbit_point p = i ? b : a, q = i ? c : b;
    int h = q.y - p.y;
    if (!h) continue;
    f.ex[i] = (q.x - p.x) * 1024 / h;
    f.ez[i] = (q.z - p.z) * 1024 / h;
  }
#ifdef ORBIT_PRODUCER
  orbit_emit(&f);
#else
  orbit_fill(s, &f);
#endif
}
static inline void orbit_quad(struct orbit_scene *s, struct orbit_point a,
                              struct orbit_point b, struct orbit_point c,
                              struct orbit_point d, uint16_t colour) {
  orbit_triangle(s, a, b, c, colour, true);
  orbit_triangle(s, a, c, d, colour, true);
}
// Closed latitude rings, with directional key light from camera upper left.
// Only the previous ring is kept; no transformed scene lives on the stack.
static void orbit_ball(struct orbit_scene *s, int x, int y, int z, int w, int h,
                       int d, unsigned rgb, int sides) {
  struct orbit_point prev[16];
  int bands = sides / 2;
  int light_x = (-84 * s->cos_y - 54 * s->sin_y) >> 10;
  int light_z = (54 * s->cos_y - 84 * s->sin_y) >> 10;
  // Every latitude reuses the same directions and horizontal light term.
  // Compute them once per solid rather than per vertex and per quad.
  struct { int16_t x, z, key; } meridian[16];
  for (int i = 0; i < sides; ++i) {
    int u = i * 1024 / sides;
    int az = (i + 1) * 1024 / sides - 512 / sides;
    meridian[i].x = orbit_sin(u);
    meridian[i].z = orbit_sin(u + 256);
    meridian[i].key = orbit_scale(light_x, orbit_sin(az)) +
                      orbit_scale(light_z, orbit_sin(az + 256));
  }
  for (int j = 0; j <= bands; ++j) {
    int lat = j * 512 / bands - 256;
    int vy = orbit_sin(lat), rad = orbit_sin(lat + 256);
    int rx = orbit_scale(w * 16, rad), rz = orbit_scale(d * 16, rad);
    int height = y * 16 + orbit_scale(h * 16, vy);
    struct orbit_point left = {0}, first = {0}, old = {0};
    int mid = lat - 256 / bands, horiz = orbit_sin(mid + 256);
    int fill = orbit_scale(98, orbit_sin(mid));
    for (int i = 0; i <= sides; ++i) {
      struct orbit_point cur = i == sides ? first :
          orbit_project(s, x * 16 + orbit_scale(rx, meridian[i].x), height,
                        z * 16 + orbit_scale(rz, meridian[i].z));
      if (!i)
        first = cur;
      struct orbit_point down = {0};
      if (j) {
        down = i == sides ? old : prev[i];
        if (i) {
          int nl = orbit_scale(horiz, meridian[i - 1].key) + fill;
          int light = nl < 0 ? 202 + nl / 4 : 202 + nl * 3 / 5;
          uint16_t colour = orbit_paint(rgb, light);
          orbit_triangle(s, left, cur, down, colour, false);
          orbit_triangle(s, left, down, prev[i - 1], colour, false);
        }
      }
      if (!i)
        old = down;
      if (i)
        prev[i - 1] = left;
      left = cur;
    }
  }
}
static inline struct orbit_point orbit_xyz(struct orbit_scene *s, int x, int y,
                                           int z) {
  return orbit_project(s, x * 16, y * 16, z * 16);
}
// Slightly tapered keycaps. Tops and side walls have separate material tones.
static void orbit_key(struct orbit_scene *s, int x, int y, int z, int w, int h,
                      int d, unsigned rgb) {
  struct orbit_point top[4], bottom[4];
  for (int i = 0; i < 4; i++) {
    int a = i == 0 || i == 3 ? -1 : 1, b = i < 2 ? -1 : 1;
    top[i] = orbit_xyz(s, x + a * (w - 1), y + h, z + b * (d - 1));
    bottom[i] = orbit_xyz(s, x + a * w, y, z + b * d);
  }
  orbit_quad(s, top[0], top[1], top[2], top[3], orbit_paint(rgb, 265));
  for (int i = 0; i < 4; ++i) {
    int k = (i + 1) % 4;
    orbit_quad(s, bottom[i], bottom[k], top[k], top[i],
               orbit_paint(rgb, 135 + 20 * i));
  }
  orbit_quad(s, bottom[3], bottom[2], bottom[1], bottom[0],
             orbit_paint(rgb, 120));
}
static void orbit_ear(struct orbit_scene *s, int sign, int dy, unsigned fur,
                      unsigned ginger) {
  struct orbit_point a = orbit_xyz(s, sign * 11, 47 + dy, 17),
                     b = orbit_xyz(s, sign * 49, 30 + dy, 11),
                     c = orbit_xyz(s, sign * 43, 76 + dy, 3),
                     back = orbit_xyz(s, sign * 30, 39 + dy, -19),
                     e = orbit_xyz(s, sign * 21, 48 + dy, 15),
                     f = orbit_xyz(s, sign * 44, 40 + dy, 12),
                     g = orbit_xyz(s, sign * 41, 68 + dy, 8);
  orbit_triangle(s, a, c, b, orbit_paint(ginger, 250), true);
  orbit_triangle(s, a, back, c, orbit_paint(fur, 255), true);
  orbit_triangle(s, b, c, back, orbit_paint(ginger, 199), true);
  orbit_triangle(s, e, g, f, orbit_paint(0xff988e, 258), true);
}
// Entry contract: size 64..768, square tile in caller's RGB565 surface,
// size*size scratch depth values. Paws 0 = lifted, 12 = key fully pressed.
#ifndef ORBIT_PRODUCER
static void orbit_clear(struct orbit_scene *s, uint16_t bg) {
  for (int y = 0; y < s->size; y++)
    for (int x = 0; x < s->size; x++) {
      s->depth[y * s->size + x] = 0;
      s->pixels[y * s->stride + x] = bg;
    }
}
#endif
static void orbit_render(struct orbit_scene *s, int yaw, int pitch, int phase,
                         int l, int r, bool silver_coat, bool blink,
                         uint16_t bg) {
  s->sin_y = orbit_sin(yaw);
  s->cos_y = orbit_sin(yaw + 256);
  s->sin_p = orbit_sin(pitch);
  s->cos_p = orbit_sin(pitch + 256);
  s->triangles = s->shaded = 0;
#ifndef ORBIT_PRODUCER
  orbit_clear(s, bg);
#else
  (void)bg;
#endif
  const unsigned fur = silver_coat ? 0xdbeaff : 0xfff0d7,
                 spot = silver_coat ? 0x759be3 : 0xffa047;
  const unsigned ink = 0x291e36, mint = 0x57f4cf, coral = 0xff7992;
  int breath = orbit_scale(2, orbit_sin(phase)), dy = breath - (l + r) / 8;
  // Floating enamel plinth with a mint inlay.
  orbit_ball(s, 0, -59, 0, 86, 8, 86, 0x35345e, 16);
  orbit_ball(s, 0, -56, 0, 87, 5, 87, mint, 16);
  orbit_ball(s, 0, -53, 0, 87, 6, 87, 0x5c5983, 16);
  // Curl behind the keyboard. The waving tip has a ginger cap.
  for (int i = 0; i < 10; i++) {
    int u = i * 46 - 195;
    int x = 46 + orbit_scale(28, orbit_sin(u + 256)) +
            orbit_scale(i, orbit_sin(phase + u));
    orbit_ball(s, x, -8 + orbit_scale(32, orbit_sin(u)), -24 + i, 10, 11, 10,
               i >= 7 ? spot : fur, 6);
  }
  orbit_ball(s, 0, -23, -10, 44, 37, 35, fur, 12);
  orbit_ball(s, 0, -16 + dy, 0, 44, 12, 34, 0x29ceae, 12);
  orbit_ball(s, 0, -24 + dy, 35, 8, 9, 7, 0xffbb39, 8);
  orbit_ball(s, 0, -26 + dy, 42, 2, 2, 1, ink, 6);
  // Round loaf head, triangular ears, twin cheek tufts and crown stripes.
  orbit_ball(s, 0, 17 + dy, 3, 55, 40, 41, fur, 16);
  for (int i = -1; i <= 1; i++)
    orbit_ball(s, 14 * i, 52 + dy - (i ? 2 : 0), 16, 5, i ? 5 : 6, 10, spot, 8);
  for (int sign = -1; sign <= 1; sign += 2) {
    orbit_ear(s, sign, dy, fur, spot);
    orbit_ball(s, sign * 20, 18 + dy, 41, 7, blink ? 1 : 9, 4, ink, 10);
    if (!blink) {
      orbit_ball(s, sign * 20 - 2, 21 + dy, 45, 2, 3, 1, 0xffffff, 6);
      orbit_ball(s, sign * 20 + 2, 15 + dy, 45, 1, 1, 1, mint, 6);
    }
    orbit_ball(s, sign * 32, 7 + dy, 35, 7, 3, 3, 0xff9a93, 8);
    orbit_ball(s, sign * 6, 7 + dy, 43, 9, 7, 4, 0xfffafa, 8);
    orbit_ball(s, sign * 4, 5 + dy, 47, 3, 1, 1, ink, 6);
    for (int i = 0; i < 2; i++) {
      struct orbit_point a = orbit_xyz(s, sign * 37, 9 + dy - i * 6, 35),
                         b = orbit_xyz(s, sign * 37, 11 + dy - i * 6, 35),
                         c = orbit_xyz(s, sign * 62, 14 + dy - i * 14, 40);
      orbit_triangle(s, a, b, c, orbit_paint(0xb394a5, 256), true);
    }
    int paw = sign < 0 ? l : r;
    orbit_key(s, sign * 34, -51, 44, 30, 6, 22, 0x272038);
    for (int j = 0; j < 3; j++)
      for (int i = 0; i < 5; i++) {
        bool pressed = i == 2 && j == 1 && paw > 6;
        unsigned col = pressed            ? 0xffbe64
                       : j == 2 && i == 0 ? coral
                       : j == 2 && i < 3  ? mint
                       : j                ? 0xd5ccfa
                                          : 0x9c9bce;
        orbit_key(s, sign * (12 + i * 11), -45, 31 + j * 13, 5, pressed ? 2 : 6,
                  6, col);
      }
    orbit_ball(s, sign * 34, -16 - paw, 42, 15, 12, 16, fur, 10);
    for (int k = -1; k <= 1; k++)
      orbit_ball(s, sign * 34 + 6 * k, -20 - paw, 54, 4, 6, 5, fur, 6);
  }
  orbit_ball(s, 0, 11 + dy, 47, 4, 3, 3, 0xbb5463, 8);
  orbit_ball(s, 0, 8 + dy, 48, 1, 3, 1, ink, 6);
}
