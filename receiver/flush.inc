#include "dirty.h"
#ifdef CONFIG_SHUNIU_COLOUR
#include "frame.h"
static struct colour_frame *colour_buf;
static unsigned present_colour(void);
#endif
#include "mirror.inc"
#include "qspi.inc"
#ifdef CONFIG_SHUNIU_TWIN
#include "twin.inc"
#endif
#include "orbit_stats.inc"
// F report, byte 23: last successful path or sticky fallback reason.
atomic_t lcd_path;
#ifdef CONFIG_SHUNIU_LCD_DMA
#include "lcd_dma.inc"
#endif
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
#ifdef CONFIG_SHUNIU_COLOUR
static inline void bitbang_rgb(uint16_t wire) {
  uint16_t rgb = __builtin_bswap16(wire);
  struct quad_step steps[4];
  for (int i = 0; i < 4; i++) {
    unsigned v = rgb >> (12 - 4 * i);
    steps[i].data = ((v & 2) << 15) | ((v & 4) << 6) | ((v & 8) << 4);
    steps[i].d0_reg = (v & 1) ? GPIO_OUT_W1TS_REG : GPIO_OUT_W1TC_REG;
  }
  send_color(steps);
}
#endif
static void write_region(int x, int y, int w, int h, int sx, int sy) {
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
    if (active < 0) {
      fifo_init();
      atomic_set(&lcd_path, 1); // FIFO until first verified DMA window
    }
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
#ifdef CONFIG_SHUNIU_LCD_DMA
    if (dma_enabled && w * h >= 512 && device_is_ready(lcd_dma)) {
      if (!dma_pixels(sx, sy, w, h)) {
        end();
        fifo_route(false);
        // One lower-clock retry on a data-rate error only. Replay from
        // the start of the window, never continue after missing pixels.
        dma_enabled = !dma_slow && atomic_get(&lcd_path) == 7;
        dma_slow = dma_enabled;
        atomic_inc(&lcd_replays);
        periph_module_reset(PERIPH_SPI3_MODULE);
        fifo_init();
        if (dma_slow) spi_ll_master_set_clock(&GPSPI3, 80000000, 20000000, 128);
        goto window; // Replay the entire window, not just the failed strip.
      }
    } else
#endif
    {
      fifo_ready = fifo_pixels(sx, sy, w, h);
    }
    end();
    fifo_route(false);
    if (!fifo_ready) {
      atomic_set(&lcd_path, 8);
      atomic_inc(&lcd_replays);
      goto window;
    }
    batch_bursts += w * h / 32;
    return;
  }
  for (int row = sy; row < sy + h; row++) {
#ifdef CONFIG_SHUNIU_COLOUR
    if (colour_buf) {
      if (fading.sky) {
        for (int j = sx; j < sx + w; j += 2) {
          uint32_t pair;
          fade_run(&fading, row * 480 + j, pixels, &pair, 1);
          bitbang_rgb((uint16_t)pair);
          bitbang_rgb(pair >> 16);
        }
      } else if (list_window) {
        // A failed DMA/FIFO write may have updated only part of the mirror.
        for (int j = sx; j < sx + w; j += 2) {
          int at = row * 480 + j;
          memcpy(colour_buf->wire + at, &pair_words[pixels[at / 2]], 4);
          bitbang_rgb(colour_buf->wire[at]);
          bitbang_rgb(colour_buf->wire[at + 1]);
        }
      } else if (joined.split) {
        // A failed DMA/FIFO retry still has to replay the same joined row.
        unsigned split = 2 * joined.split;
        for (unsigned j = 0; j < split; ++j)
          bitbang_rgb(joined.left[row * 480 + 480 - split + j]);
        for (unsigned j = 0; j < 480 - split; ++j)
          bitbang_rgb(joined.right[row * 480 + j]);
      } else {
        for (int j = sx; j < sx + w; j++) bitbang_rgb(window_pixels()[row * 480 + j]);
      }
      continue;
    }
#endif
    // Tile windows always begin and end on whole packed pixel pairs.
    const uint8_t *src = pixels + row * 240 + sx / 2;
    for (int j = 0; j < w / 2; j++) {
      unsigned pair = src[j];
      send_color(colors[pair & 15]);
      send_color(colors[pair >> 4]);
    }
  }
  sys_write32(CLK, GPIO_OUT1_W1TC_REG);
  end();
}
static void write_native(int x, int y, int w, int h) {
  write_region(x, y, w, h, x, y);
}
static unsigned skipped_batches;
static void present(void) {
  if (lcd_state.phase != LCD_ACTIVE || (!colour_enabled && !cache.pending))
    return;
  uint32_t start = k_cycle_get_32();
  batch_bursts = 0;
  unsigned n;
#ifdef CONFIG_SHUNIU_COLOUR
  if (colour_buf) {
    n = present_colour();
    if (n == UINT32_MAX) return; // nothing scheduled
  } else
#endif
    n = present_tiles(&cache, pixels, write_native);
  if (!n) { atomic_set(&lcd_skips, ++skipped_batches); return; }
  uint32_t elapsed = k_cyc_to_us_floor32(k_cycle_get_32() - start);
  if (elapsed > (uint32_t)atomic_get(&lcd_peak_us)) atomic_set(&lcd_peak_us, elapsed);
  atomic_add(&lcd_bursts, batch_bursts);
  atomic_set(&transfer_us, elapsed);
  atomic_set(&transfer_px, n);
  atomic_inc(&transfer_count);
}
