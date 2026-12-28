#include <assert.h>
#include "receiver/usb_keyboard.h"
#include "receiver/snapshot_runs.h"
#include "receiver/burst.h"
#include "receiver/lcd_power.h"
#include "receiver/receiver_power.h"
#include "receiver/orientation.h"
#include "receiver/scene_cache.h"
#include "receiver/clock.h"
static uint8_t src[240 * 272], dst[240 * 272];
static void scene_edges(void) {
  memset(src, 0xab, sizeof src);
  for (int turn = 0; turn < 4; turn++) for (int tray = 0; tray < 2; tray++) {
    memset(dst, 0x12, sizeof dst);
    int x = 0, y = 39, w = turn & 1 ? 272 : 480;
    int h = (turn & 1 ? (tray ? 342 : 480) : (tray ? 197 : 272)) - 53 - y;
    native_rect(turn, &x, &y, &w, &h);
    scene_copy(dst, src, x, y, w, h);
    for (int i = 0; i < 480 * 272; i++) {
      int inside = i % 480 >= x && i % 480 < x + w && i / 480 >= y && i / 480 < y + h;
      int shift = 4 * (i % 2);
      assert(((dst[i/2] >> shift) & 15) == (((inside ? 0xab : 0x12) >> shift) & 15));
    }
  }
}
static void pixel_strips(void) {
  uint32_t lut[256], words[256];
  for (unsigned i = 0; i < 256; i++) lut[i] = 1234567u * i;
  for (unsigned i = 0; i < sizeof src; i++) src[i] = i % 251;
  for (int w = 8; w <= 240; w += 8) {
    const uint8_t *base = src + 240 - w;
    struct burst_cursor cursor = {base, w, w};
    for (int pos = 0; pos < w * 272; pos += 256) {
      int n = w * 272 - pos;
      if (n > 256) n = 256;
      burst_stage(&cursor, words, n, lut);
      for (int i = 0; i < n; i++)
        assert(words[i] == lut[base[(pos+i)/w*240 + (pos+i)%w]]);
    }
  }
}
static void power_profiles(void) {
  struct receiver_power p = {0};
  assert(!receiver_power_update(&p, true, 0) && !p.portable);
  assert(receiver_power_update(&p, false, 1) && !p.portable);
  assert(!receiver_power_update(&p, false, 5000) && !p.portable);
  assert(receiver_power_update(&p, true, 5001) && !p.portable);
  uint32_t t = UINT32_MAX - 1000;
  assert(receiver_power_update(&p, false, t));
  assert(!receiver_power_update(&p, false, t+4999) && !p.portable);
  assert(receiver_power_update(&p, false, t+5000) && p.portable);
  assert(!receiver_power_update(&p, false, t+5001));
  assert(receiver_timeout(p.portable, 0) == 60000);
  assert(receiver_light(true, 90, 14999) == 35 && receiver_light(true, 90, 15000) == 8);
  assert(receiver_light(true, 6, 15000) == 6 && !receiver_light(true, 0, 60000));
  assert(receiver_light(true, 12, 0) == 12);
  struct lcd_power lcd = {0};
  assert(lcd_step(&lcd, false, 60000) == LCD_ENTER);
  assert(receiver_power_update(&p, true, 60001) && !p.portable);
  assert(receiver_timeout(p.portable, 0) == 0 && receiver_light(p.portable, 90, 60001) == 90);
  assert(lcd_step(&lcd, true, 60120) == LCD_EXIT);
  assert(lcd_step(&lcd, true, 60240) == LCD_ENABLE);
  assert(lcd_step(&lcd, true, 60290) == LCD_RESTORE);
  p.mode = RX_PORTABLE;
  assert(receiver_power_update(&p, true, 61000) && p.portable);
  p.mode = RX_DESKTOP;
  assert(receiver_power_update(&p, false, 62000) && !p.portable);
  assert(!receiver_power_update(&p, false, 72000) && !p.portable);
}
static void keyboard_protocol(void) {
  uint8_t old[KB_BYTES] = {1, 2, 0, 4, 5}, now[KB_BYTES] = {1, 2, 0, 5, 4};
  uint8_t out[KB_BYTES] = {0};
  assert(usb_packet(out, old, KB_BYTES, false) == 9 && !memcmp(out, old, 9));
  assert(usb_packet(out, old, KB_BYTES, true) == 8 && !memcmp(out, old+1, 8));
  assert(!usb_packet(out, old, KB_BYTES-1, true));
  assert(!usb_new_key(old, old) && !usb_new_key(old, now));
  now[4] = 0;
  assert(!usb_new_key(old, now) && usb_new_key(now, old));
  now[1] |= 1;
  assert(usb_new_key(old, now));
  for (int id = 2; id <= 3; id++) {
    now[0] = id;
    assert(!usb_packet(out, now, KB_BYTES, true));
    assert(usb_packet(out, now, KB_BYTES, false) == 9 && out[0] == id);
  }
}
static void screenshot_packets(void) {
  enum { pixels = 480 * 272 };
  static uint8_t rgb[2 * pixels];
  for (unsigned pattern = 0; pattern < 3; ++pattern) {
    for (unsigned i = 0; i < pixels; ++i) {
      unsigned v = pattern == 0 ? 0x1234 : pattern == 1 || i % 900 < 150 ? i : i / 900;
      rgb[2*i] = v >> 8;
      rgb[2*i+1] = v;
    }
    unsigned packets = 0;
    for (unsigned pos = 0; pos < pixels; ++packets) {
      uint8_t r[65] = {7};
      r[64] = 0xff;
      unsigned end = snapshot_runs(r, rgb, pos, pixels);
      assert(r[0] == 7 && r[1] == 5 && r[64] == 0xff);
      assert(pos == (r[2] | (unsigned)r[3] << 8 | (unsigned)r[4] << 16));
      assert(end > pos && end <= pixels && end - pos <= 512 && r[5] <= 19);
      if (!r[5]) {
        assert(end - pos == (pixels - pos < 29 ? pixels - pos : 29));
        assert(!memcmp(r+6, rgb+pos*2, 2*(end-pos)));
        pos = end;
      } else {
        assert(end - pos > 29);
        for (int i = 0; i < r[5]; ++i) {
          const uint8_t *run = r+6+3*i;
          assert(run[0]);
          for (int j = 0; j < run[0]; ++j, ++pos)
            assert(pos < end && !memcmp(run+1, rgb+pos*2, 2));
        }
        assert(pos == end);
      }
    }
    assert(packets <= (pixels + 28) / 29);
    if (!pattern) assert(packets == 255);
    if (pattern == 1) assert(packets == 4503);
  }
}
#include "receiver/orbit_timing.h"
static void spin_pacing(void) {
  struct orbit_timing t = {0};
  orbit_sample(&t, 1, true, UINT32_MAX - 20, 200, 300);
  assert(t.frames == 1 && !t.elapsed_ms && !t.max_gap_ms);
  orbit_sample(&t, 1, true, 19, 100, 400);
  orbit_sample(&t, 1, true, 104, 150, 500);
  orbit_sample(&t, 1, true, 144, 50, 200);
  orbit_sample(&t, 1, false, 5000, 900, 900);
  assert(t.frames == 4 && t.elapsed_ms == 165 && t.max_gap_ms == 85);
  assert(t.draw_us == 500 && t.scan_us == 1400);
  orbit_sample(&t, 2, false, 6000, 100, 100);
  assert(!t.frames && !t.max_gap_ms && !t.elapsed_ms && !t.draw_us && !t.scan_us);
}
int main(void) {
  spin_pacing();
  keyboard_protocol();
  screenshot_packets();
  assert(standby_ms(true, 0, 1000) == 200 && standby_ms(false, 0, 1000) == 16);
  assert(standby_ms(true, 1050, 1000) == 50 && standby_ms(false, 1050, 1000) == 16);
  assert(standby_ms(true, 995, 1000) == 1 && standby_ms(true, 1300, 1000) == 200);
  power_profiles();
  scene_edges();
  pixel_strips();
  struct lcd_power p = {0};
  uint32_t t = UINT32_MAX - 100;
  assert(lcd_step(&p, true, t) == LCD_WAIT);
  assert(lcd_step(&p, false, t) == LCD_ENTER);
  assert(lcd_step(&p, false, t+10) == LCD_WAIT);
  assert(lcd_step(&p, true, t+119) == LCD_WAIT);
  assert(lcd_step(&p, true, t+120) == LCD_EXIT);
  assert(lcd_step(&p, true, t+239) == LCD_WAIT);
  assert(lcd_step(&p, true, t+240) == LCD_ENABLE);
  assert(lcd_step(&p, true, t+289) == LCD_WAIT);
  assert(lcd_step(&p, true, t+290) == LCD_RESTORE);
  assert(p.phase == LCD_ACTIVE);
  assert(hold_time(1439, 74999) == 1439);
  assert(hold_time(1439, 75000) == CLOCK_ESTIMATE);
  assert(hold_time(1439, 75000 + 86400000LL * 60) == CLOCK_ESTIMATE);
  assert(!estimated_time(-1));
  assert(scheduled_light(80, -1) == 80);
  assert(scheduled_light(80, 22*60) == 80);
  assert(scheduled_light(80, 22*60+15) == 46);
  assert(scheduled_light(80, CLOCK_ESTIMATE | 15) == 12);
  assert(scheduled_light(80, 7*60+15) == 46);
  assert(scheduled_light(80, 8*60) == 80);
  assert(scheduled_light(5, 0) == 5);
}
