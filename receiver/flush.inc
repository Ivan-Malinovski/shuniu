#include "dirty.h"
#include "mirror.inc"
#include "qspi.inc"
atomic_t transfer_px, transfer_us, transfer_count;
atomic_t lcd_peak_us, lcd_bursts, lcd_replays, lcd_skips, touch_polls;
static unsigned batch_bursts;
struct quad_step {
  uint32_t data, d0_reg;
};
static inline __attribute__((always_inline)) void send_color(const struct quad_step *steps) {
  // NV3041A samples on rising CLK. Drop CLK and clear D1..3 together,
  // then establish all four data lines before the next rising edge.
#pragma GCC unroll 4
  for (int i = 0; i < 4; i++) {
    sys_write32(CLK | QUAD, GPIO_OUT1_W1TC_REG);
    sys_write32(steps[i].data, GPIO_OUT1_W1TS_REG);
    sys_write32(D0, steps[i].d0_reg);
    sys_write32(CLK, GPIO_OUT1_W1TS_REG);
  }
}
static void write_native(int x, int y, int w, int h) {
  static struct quad_step colors[16][4];
  static int active = -1;
  if (active != prefs.theme) {
    for (int c = 0; c < 16; c++)
      for (int i = 0; i < 4; i++) {
        unsigned v = display_color(c) >> (12 - 4 * i);
        colors[c][i].data = ((v & 2) << 15) | ((v & 4) << 6) | ((v & 8) << 4);
        colors[c][i].d0_reg = (v & 1) ? GPIO_OUT_W1TS_REG : GPIO_OUT_W1TC_REG;
      }
    fifo_palette();
    if (active < 0) fifo_init();
    active = prefs.theme;
  }
  int top = y, bottom = y + h;
window:
  range(0x2a, x, w);
  range(0x2b, top, bottom - top);
  cmd(0x2c);
  begin(0x32, 0x3c);
  if (fifo_ready) {
    fifo_route(true);
    fifo_ready = fifo_pixels(x, y, w, h);
    end();
    fifo_route(false);
    if (!fifo_ready) {
      atomic_inc(&lcd_replays);
      goto window;
    }
    batch_bursts += w * h / 32;
    return;
  }
  for (int row = top; row < bottom; row++) {
    // Tile windows always begin and end on whole packed pixel pairs.
    const uint8_t *src = pixels + row * 240 + x / 2;
    for (int j = 0; j < w / 2; j++) {
      unsigned pair = src[j];
      send_color(colors[pair & 15]);
      send_color(colors[pair >> 4]);
    }
  }
  sys_write32(CLK, GPIO_OUT1_W1TC_REG);
  end();
}
static unsigned skipped_batches;
static void present(void) {
  if (!cache.pending)
    return;
  uint32_t start = k_cycle_get_32();
  batch_bursts = 0;
  unsigned n = present_tiles(&cache, pixels, write_native);
  if (!n) { atomic_set(&lcd_skips, ++skipped_batches); return; }
  uint32_t elapsed = k_cyc_to_us_floor32(k_cycle_get_32() - start);
  if (elapsed > (uint32_t)atomic_get(&lcd_peak_us)) atomic_set(&lcd_peak_us, elapsed);
  atomic_add(&lcd_bursts, batch_bursts);
  atomic_set(&transfer_us, elapsed);
  atomic_set(&transfer_px, n);
  atomic_inc(&transfer_count);
}
