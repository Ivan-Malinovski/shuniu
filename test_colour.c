#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include "receiver/frame.h"
#include "receiver/orbit.h"
#include "receiver/burst.h"

static struct colour_frame frame;
static struct tile_cache cache;
static unsigned sent, windows;
static uint8_t packed[FRAME_PIXELS / 2];
static uint16_t panel[FRAME_PIXELS];

// Model the 16-pixel blocks pulled by both SPI writers, including windows
// narrower than a burst and a partial final DMA staging buffer.
static void write_window(int x, int y, int w, int h) {
  assert(x >= 0 && y >= 0 && w > 0 && h > 0 && x + w <= 480 && y + h <= 272);
  assert(!(x % 16 || w % 16 || y % 8 || h % 8));
  struct burst_cursor c = {packed + y * 240 + x / 2, w / 2, w / 2};
  uint32_t buf[256];
  for (int p = 0; p < w * h; p += 512) {
    int n = w * h - p;
    if (n > 512) n = 512;
    burst_rgb(&c, buf, n / 2, packed, frame.wire);
    for (int i = 0; i < n; i++) {
      const uint8_t *b = (const uint8_t *)buf + i * 2;
      panel[(y + (p + i) / w) * 480 + x + (p + i) % w] = (b[0] << 8) | b[1];
    }
  }
  windows++;
  sent += w * h;
}
static void check(int turn, int offset, int first, int end, int body) {
  int w = turn & 1 ? 272 : 480;
  sent = 0;
  unsigned n = colour_scan(&frame, &cache, turn, first, end, offset, body, 0, 0, write_window);
  assert(n == sent && !cache.pending);
  for (int i = 0; i < FRAME_PIXELS; i++) {
    int x = i % 480, y = i / 480;
    logical_point(turn, &x, &y);
    if (y >= 39 && y < body) x -= offset;
    uint16_t *src = x < 0 || x >= w ? frame.neighbor : frame.surface;
    assert(panel[i] == src[y * w + (x + w) % w]);
  }
}
// Use the real rasterizer, dirty-window collector and staging code. After
// every narrow scan a complete scan must find zero additional differences.
static void orbit_revolution(int t, int tray) {
  int tall = t & 1, w = tall ? 272 : 480, h = tall ? 480 : 272;
  int side = tray ? (tall ? 160 : 120) : 192;
  int left = (tall ? 136 : 362) - side / 2;
  int end = tray ? (tall ? 342 : 197) : h;
  int top = ((tall ? 142 : 42) + end - 31 - side) / 2;
  struct orbit_scene scene = {.pixels = frame.surface + top * w + left,
      .depth = frame.depth, .stride = w, .size = side};
  unsigned pixels = 0, writes = 0, worst = 0;
  // 103 frames, 40 ms apart, including the first stationary position.
  for (int i = 0; i <= 102; ++i) {
    orbit_render(&scene, -52 + i * 10, 46, i * 40 / 3, 0, 0, false,
                 i * 40 % 3700 > 3580, 0x841);
    assert(scene.triangles > 1000 && scene.triangles < 2000);
    sent = windows = 0;
    unsigned n = colour_scan_rect(&frame, &cache, t, top, top + side, left,
                                  left + side, 0, end - 31, 0, 0, write_window);
    assert(n == sent && n > 0 && n < FRAME_PIXELS);
    if (i) {
      pixels += n;
      writes += windows;
      if (n > worst) worst = n;
    }
    check(t, 0, 0, h, end - 31);
    assert(!sent);
  }
  printf("Orbit %d / %dpx: %u mean pixels, %u peak, %u mean windows\n",
         t, side, pixels / 102, worst, writes / 102);
}
// Exercise both halves of a packed word, unaligned fallbacks and right/bottom
// edges. Compute expected tile masks separately, in native coordinates.
static void region_checks(void) {
  uint32_t seed = 0x51ab89u;
  for (int i = 0; i < 2048; ++i) {
    seed = seed * 1664525u + 1013904223u;
    int x = (seed >> 8) % 480, y = (seed >> 20) % 272;
    int end = x + 1 + (seed % 65), bottom = y + 1 + ((seed >> 16) % 19);
    if (end > 480) end = 480;
    if (bottom > 272) bottom = 272;
    unsigned expected = 0;
    uint32_t rows[TILE_ROWS] = {0};
    for (int v = y; v < bottom; ++v)
      for (int u = x; u < end; ++u) {
        if ((u + 7*v + i) % 11) continue;
        frame.surface[v*480+u] ^= 0xa581;
        unsigned bit = 1u << (u / 16);
        if (!(rows[v/8] & bit)) expected += 128;
        rows[v/8] |= bit;
      }
    sent = 0;
    assert(colour_scan_rect(&frame, &cache, 0, y, bottom, x, end, 0, 0, 0, 0,
                            write_window) == expected);
    assert(sent == expected);
  }
  assert(!memcmp(frame.surface, panel, sizeof panel));
}
#include "receiver/reveal.h"
static uint32_t seen[TILE_ROWS];
static void check_strip(int x, int y, int w, int h) {
  assert(x >= 0 && y >= 0 && x + w <= 480 && y + h <= 272);
  uint32_t mask = ((1u << (w / 16)) - 1u) << (x / 16);
  for (int i = y / 8; i < (y + h) / 8; ++i) {
    assert(!(seen[i] & mask));
    seen[i] |= mask;
  }
}
// Exercise live scalar sub-tile windows (including first and last pixel
// pairs) with the actual staging cursor. No padding or out-of-bounds reads.
static void check_joined_rows(void) {
  for (int turn = 0; turn <= 2; turn += 2) for (int dir = -1; dir <= 1; dir += 2)
    for (int dx = 4; dx < 480; dx += 4) {
      struct page_piece a = slide_piece(turn, 241, dir, dx, false);
      struct page_piece b = slide_piece(turn, 241, dir, dx, true);
      assert(a.sy == a.y && b.sy == a.y && a.w + b.w == 480);
      for (int live = 0; live <= 1; ++live) {
        const uint16_t *old = live ? frame.wire : frame.neighbor;
        const uint16_t *next = live ? frame.neighbor : frame.wire;
        struct joined_rows s = {a.x ? next : old, a.x ? old : next, (a.x ? b.w : a.w) / 2};
        for (int block = 16; block <= 480; block += 232) {
          struct burst_cursor c = {packed + a.y * 240, 240, 240};
          for (int i = 0; i < 240 * 6; ) {
            uint32_t buf[480];
            int n = 240 * 6 - i;
            if (n > block) n = block;
            burst_join(&s, &c, buf, n, packed);
            for (int k = 0; k < n; ++k) {
              int x = (i+k) % 240 * 2, row = (i+k) / 240;
              bool prior = x >= a.x && x < a.x + a.w;
              struct page_piece p = prior ? a : b;
              int at = (p.sy + row) * 480 + p.sx + x - p.x;
              assert(!memcmp(buf + k, (prior ? old : next) + at, 4));
            }
            i += n;
          }
        }
      }
    }
}
static uint32_t pairs[256];
static int list_block;
static void check_list_transfer(int x, int y, int w, int h) {
  check_strip(x, y, w, h);
  struct burst_cursor c = {packed + y * 240 + x / 2, w / 2, w / 2};
  for (int i = 0; i < w*h/2; ) {
    uint32_t buf[480];
    int n = w*h/2 - i;
    if (n > list_block) n = list_block;
    burst_list(&c, buf, n, packed, pairs, frame.wire);
    for (int k = 0; k < n; ++k) {
      int at = (y + (i+k)/(w/2))*240 + x/2 + (i+k)%(w/2);
      assert(buf[k] == pairs[packed[at]]);
      assert(!memcmp(buf + k, frame.wire + at*2, 4));
    }
    i += n;
  }
}
// Compare staged header pixels to an independent logical-coordinate walk.
// Include every row down to the moving body, status ink and FIFO replays.
static void check_header(void) {
  for (int i = 0; i < 480 * HEADER_ROWS; ++i) frame.sky.rgb[i] = i / 17 * 53;
  for (int i = 0; i < FRAME_PIXELS; ++i) {
    frame.wire[i] = i + 99;
    frame.neighbor[i] = (uint16_t)~frame.wire[i];
  }
  for (int i = 0; i < FRAME_PIXELS / 2; ++i) packed[i] = i % 3 ? 0x44 : (i & 1 ? 0x41 : 0x24);
  for (int t = 0; t < 4; ++t) {
    int x = 0, y = 0, width = t & 1 ? 272 : 480, w = width, h = t & 1 ? 48 : 40;
    native_rect(t, &x, &y, &w, &h);
    for (int dir = -1; dir <= 1; dir += 2) for (int travel = 0; travel <= width; travel += width / 4) {
      unsigned opacity = header_opacity(true, travel, width);
      assert(opacity == header_opacity(false, width - travel, width));
      assert(opacity == (unsigned)(travel * 256 / width));
      struct header_fade f = {&frame.sky, frame.wire, opacity, 0x2316, t,
                              frame.neighbor, dir * travel};
      for (int block = 16; block <= 480; block += 464) {
        struct burst_cursor c = {packed + y * 240 + x / 2, w / 2, w / 2};
        for (int i = 0; i < w*h; ) {
          uint32_t buf[480];
          int n = (w*h-i)/2;
          if (n > block) n = block;
          burst_header(&f, &c, buf, n, packed);
          for (int j = 0; j < n*2; ++j) {
            int a = x + (i+j)%w, b = y + (i+j)/w, at = b*480 + a;
            logical_point(t, &a, &b);
            uint16_t expected = frame.wire[at];
            if (b >= HEADER_ROWS) {
              int sx = a + dir * travel, sy = b, u = 1, v = 1;
              const uint16_t *src = (unsigned)sx < (unsigned)width ? frame.wire : frame.neighbor;
              sx = (sx + width) % width;
              native_rect(t, &sx, &sy, &u, &v);
              expected = src[sy * 480 + sx];
            } else if (((packed[at/2] >> ((at&1)*4)) & 15) == 4) {
              expected = __builtin_bswap16(mix565(frame.sky.rgb[b*width+a], f.bg, opacity));
            }
            assert(!memcmp((const uint8_t *)buf + j*2, &expected, 2));
          }
          i += n*2;
        }
      }
    }
  }
  puts("Home header: both directions, 4 rotations, mask, sliding seam and DMA/FIFO passed");
}
static void check_list(void) {
  for (int i = 0; i < 256; ++i) pairs[i] = 0x80000000u | (unsigned)i;
  for (int i = 0; i < FRAME_PIXELS / 2; ++i) packed[i] = i * 23;
  for (int t = 0; t < 4; ++t) for (list_block = 16; list_block <= 480; list_block += 464) {
    memset(frame.wire, 0, sizeof frame.wire);
    memset(seen, 0, sizeof seen);
    unsigned n = colour_list(t, check_list_transfer);
    assert(n == (t & 1 ? 272 * 432 : 480 * 224));
    for (int y = 0; y < 272; ++y) for (int x = 0; x < 480; x += 2) {
      int a = x, b = y, i = y * 240 + x / 2;
      logical_point(t, &a, &b);
      uint32_t expected = b >= 48 ? pairs[packed[i]] : 0;
      assert(!memcmp(frame.wire + i*2, &expected, 4));
      assert(!!(seen[y/8] & (1u << (x/16))) == (b >= 48));
    }
  }
}
static void check_drag(void) {
  for (int turn = 0; turn < 4; turn++) {
    int w = turn & 1 ? 272 : 480;
    for (int d = -w; d <= w; ++d) {
      int aligned = drag_position(d, false);
      assert(abs(aligned - d) <= 2 && aligned % 4 == 0);
      assert(abs(drag_position(d, true) - d) <= 8 && drag_position(d, true) % 16 == 0);
      if (aligned != d) continue;
      for (int tray = 0; tray <= 1; ++tray) {
        int bottom = (turn & 1 ? (tray ? 342 : 480) : (tray ? 197 : 272)) - 31;
        for (int j = 0; j < 2; ++j) {
          struct page_piece p = slide_piece(turn, bottom, d < 0 ? 1 : -1, abs(d), j);
          assert(p.w * p.h % 32 == 0 && p.sx % 2 == 0);
          if (!p.w || !p.h) continue;
          assert(p.sx >= 0 && p.sy >= 0 && p.sx + p.w <= 480 && p.sy + p.h <= 272);
          assert(p.x >= 0 && p.y >= 0 && p.x + p.w <= 480 && p.y + p.h <= 272);
          struct burst_cursor c = {packed + p.sy * 240 + p.sx / 2, p.w / 2, p.w / 2};
          for (int i = 0; i < p.w * p.h; i += 512) {
            uint32_t buf[256];
            int n = p.w * p.h - i;
            if (n > 512) n = 512;
            burst_rgb_mode(&c, buf, n / 2, packed, frame.wire, false);
            for (int k = 0; k < n; k += 2) {
              int at = (p.sy + (i+k) / p.w) * 480 + p.sx + (i+k) % p.w;
              assert(!memcmp(&buf[k/2], frame.wire + at, 4));
            }
          }
        }
      }
    }
  }
}
static void check_reveal(void) {
  for (int angle = 0; angle < 4; ++angle) for (int dir = -1; dir <= 1; dir += 2)
    for (int tray = 0; tray <= 1; ++tray) {
      int w = angle & 1 ? 272 : 480;
      int bottom = (angle & 1 ? (tray ? 342 : 480) : (tray ? 197 : 272)) - 31;
      int last = 0;
      assert(slide_distance(w, 3, 88) == w);
      bool held = true;
      for (int j = 0; j < 24; ++j) assert(!slide_new_touch(&held, 1));
      assert(!slide_new_touch(&held, 0));
      assert(slide_new_touch(&held, 1));
      for (unsigned transfer = 1; transfer <= 55; ++transfer) {
        uint32_t elapsed = 0;
        int prior = 0;
        unsigned poses = 0;
        for (unsigned k = 0; k <= SLIDE_STEPS; ++k) {
          elapsed += slide_wait(k, elapsed);
          int dx = slide_distance(w, k, elapsed);
          if (dx == w) break;
          assert(dx > prior && elapsed >= k * SLIDE_INTERVAL_MS);
          prior = dx;
          ++poses;
          elapsed += transfer;
        }
        assert(poses >= 3 && poses <= 4 && elapsed >= 66);
      }
      for (int frame_id = 0; frame_id < 4; ++frame_id) {
        int dx = slide_distance(w, frame_id, 0);
        assert(dx > last && dx < w && !(dx % 16));
        last = dx;
        struct page_reveal r = {.direction = dir};
        memset(seen, 0, sizeof seen);
        for (int incoming = 0; incoming < 2; ++incoming) {
          struct page_piece p = slide_piece(angle, bottom, dir, dx, incoming);
          assert(p.w > 0 && p.h > 0 && !(p.w % 16 || p.h % 8));
          assert(!(p.x % 16 || p.y % 8 || p.sx % 16 || p.sy % 8));
          assert(p.sx >= 0 && p.sy >= 0 && p.sx + p.w <= 480 && p.sy + p.h <= 272);
          check_strip(p.x, p.y, p.w, p.h);
          reveal_add(&r, p.x, p.y, p.w, p.h);
          for (int v = 0; v < p.h; ++v) for (int u = 0; u < p.w; ++u) {
            int x = p.x + u, y = p.y + v, a = p.sx + u, b = p.sy + v;
            logical_point(angle, &x, &y);
            logical_point(angle, &a, &b);
            assert(y >= 39 && y < bottom && b == y);
            assert(a == x + dir * (dx - (incoming ? w : 0)));
          }
        }
        assert(!memcmp(seen, r.rows, sizeof seen));
        memset(seen, 0, sizeof seen);
        send_tiles(r.rows, check_strip);
        for (int y = 0; y < 272; y += 8) for (int x = 0; x < 480; x += 16) {
          int a = x, b = y;
          logical_point(angle, &a, &b);
          bool inside = b >= (angle & 1 ? 48 : 40) && b < (bottom & (angle & 1 ? ~15 : ~7));
          assert(!!(seen[y/8] & (1u << (x/16))) == inside);
        }
      }
    }
}
int main(void) {
  check_reveal();
  for (int i = 0; i < FRAME_PIXELS; ++i) frame.wire[i] = (uint16_t)i;
  check_drag();
  check_joined_rows();
  check_header();
  check_list();
  memset(frame.wire, 0, sizeof frame.wire);
  for (int t = 0; t < 4; t++) {
    int h = t & 1 ? 480 : 272, w = t & 1 ? 272 : 480;
    for (int i = 0; i < FRAME_PIXELS; i++) {
      frame.surface[i] = i * 7919u;
      frame.neighbor[i] = ~frame.surface[i];
    }
    memset(&cache, 0, sizeof cache);
    check(t, 0, 0, h, h - 31);
    assert(sent == FRAME_PIXELS);
    if (!t) region_checks();
    check(t, 0, 0, h, h - 31);
    assert(!sent);
    // A cached Settings slide clips against BG, never the other dashboard
    // page. Replaying only the moving band must also restore the last frame.
    int motions[] = {16, 4, 0, 56, -16, -1, 0};
    for (unsigned j = 0; j < sizeof motions / sizeof motions[0]; j++) {
      int d = motions[j];
      sent = 0;
      unsigned changed = colour_scan(&frame, &cache, t, 44, h, 0, 0, d, 0x1256, write_window);
      assert(changed == sent);
      for (int i = 0; i < FRAME_PIXELS; i++) {
        int x = i % 480, y = i / 480;
        logical_point(t, &x, &y);
        if (y >= 44) x -= d;
        assert(panel[i] == ((unsigned)x >= (unsigned)w ? 0x1256 : frame.surface[y*w + x]));
      }
    }
    int shifts[] = {1, w / 3, w, -1, -w / 3, -w, 0};
    for (int tray = 0; tray < 2; tray++)
      for (unsigned i = 0; i < sizeof shifts / sizeof shifts[0]; i++)
        check(t, shifts[i], 0, h, (tray ? (t & 1 ? 342 : 197) : h) - 31);
    // One pixel on either side of tile boundaries; also test the smoothing halo.
    for (int i = 0; i < FRAME_PIXELS; i += 2039) {
      int x = i % 480, y = i / 480, first, end;
      touch_rect(&cache, x, y, 1, 1);
      colour_band(&cache, t, &first, &end);
      int left = 0, right = w;
      colour_span(&cache, t, &left, &right);
      logical_point(t, &x, &y);
      assert(left >= 0 && left <= x && right > x && right <= w);
      assert(!((left | right) & 1) && (!x || left < x) && (x == w - 1 || right > x + 1));
      assert(first >= 0 && first <= y && end > y && end <= h);
      assert((!y || first < y) && (y == h - 1 || end > y + 1));
      frame.surface[y * w + x] ^= 0x0200;
      sent = 0;
      colour_scan_rect(&frame, &cache, t, first, end, left, right, 0, h - 31, 0, 0, write_window);
      assert(sent == 128);
      check(t, 0, 0, h, h - 31);
      assert(!sent);
    }
    for (int open = 0; open <= 1; ++open) orbit_revolution(t, open);
  }
  puts("RGB565 transfers, rotations, partial bands and swipe clipping passed");
}
