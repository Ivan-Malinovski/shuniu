// JC4827W543 / ESP32-S3. Keep commands and CS on GPIO; switch only the
// pixel payload to SPI3. SPI2 and the flash/PSRAM controllers stay untouched.
#include <esp_private/periph_ctrl.h>
#include <esp_rom_gpio.h>
#include <hal/spi_ll.h>
#include <soc/gpio_sig_map.h>
BUILD_ASSERT(!DT_NODE_HAS_STATUS(DT_NODELABEL(spi3), okay));
static uint32_t pair_words[256];
static bool fifo_ready;
static void fifo_palette(void) {
  for (unsigned i = 0; i < 256; i++) {
    // Low palette index goes first; SPI shifts each byte MSB first.
    pair_words[i] = __builtin_bswap16(display_color(i & 15)) |
                    ((uint32_t)__builtin_bswap16(display_color(i >> 4)) << 16);
  }
}
static void fifo_init(void) {
  periph_module_enable(PERIPH_SPI3_MODULE);
  spi_dev_t *hw = &GPSPI3;
  spi_ll_master_init(hw);
  spi_ll_master_set_clock(hw, 80000000, 40000000, 128);
  spi_ll_master_set_mode(hw, 0);
  spi_ll_set_half_duplex(hw, true);
  spi_ll_master_set_line_mode(hw, (spi_line_mode_t){.cmd_lines = 1,
      .addr_lines = 1, .data_lines = 4});
  spi_ll_enable_mosi(hw, true);
  fifo_ready = true;
}
static void fifo_route(bool on) {
  esp_rom_gpio_connect_out_signal(21, on ? SPI3_D_OUT_IDX : SIG_GPIO_OUT_IDX, false, false);
  esp_rom_gpio_connect_out_signal(48, on ? SPI3_Q_OUT_IDX : SIG_GPIO_OUT_IDX, false, false);
  esp_rom_gpio_connect_out_signal(40, on ? SPI3_WP_OUT_IDX : SIG_GPIO_OUT_IDX, false, false);
  esp_rom_gpio_connect_out_signal(39, on ? SPI3_HD_OUT_IDX : SIG_GPIO_OUT_IDX, false, false);
  esp_rom_gpio_connect_out_signal(47, on ? SPI3_CLK_OUT_IDX : SIG_GPIO_OUT_IDX, false, false);
}
#include "burst.h"
#ifdef CONFIG_SHUNIU_COLOUR
// Only the synchronous window writer can select the previous page.
static bool prior_window, list_window;
static struct joined_rows joined;
static struct header_fade fading;
static inline const uint16_t *window_pixels(void) {
  return prior_window ? colour_buf->neighbor : colour_buf->wire;
}
#endif
// The packed cursor always tracks the native pixel position, even when
// reading pre-converted RGB565 bytes rather than the indexed canvas.
static inline void stage_window(struct burst_cursor *c, uint32_t *dst, unsigned words) {
#ifdef CONFIG_SHUNIU_COLOUR
  if (colour_buf) {
    if (fading.sky) burst_header(&fading, c, dst, words, pixels);
    else if (list_window) burst_list(c, dst, words, pixels, pair_words, colour_buf->wire);
    else if (joined.split) burst_join(&joined, c, dst, words, pixels);
    else burst_rgb(c, dst, words, pixels, window_pixels());
    return;
  }
#endif
  burst_stage(c, dst, words, pair_words);
}
static bool fifo_pixels(int x, int y, int w, int h) {
  spi_dev_t *hw = &GPSPI3;
  struct burst_cursor cursor = {pixels + y * 240 + x / 2, w / 2, w / 2};
  spi_ll_set_mosi_bitlen(hw, 512);
  hw->cmd.update = 1;
  for (int i = 0; hw->cmd.update; i++)
    if (i == 10000) return false;
  for (int left = w * h; left; left -= 32) {
#ifdef CONFIG_SHUNIU_COLOUR
    if (colour_buf) {
      _Alignas(16) uint32_t words[16];
      stage_window(&cursor, words, 16);
      spi_ll_cpu_tx_fifo_reset(hw);
      for (int i = 0; i < 16; i++) hw->data_buf[i] = words[i];
    } else
#endif
    {
    const uint8_t *a = burst_block(&cursor);
    const uint8_t *b = burst_block(&cursor);
    spi_ll_cpu_tx_fifo_reset(hw);
#pragma GCC unroll 8
    for (int i = 0; i < 8; i++) {
      hw->data_buf[i] = pair_words[a[i]];
      hw->data_buf[i + 8] = pair_words[b[i]];
    }
    }
    spi_ll_user_start(hw);
    for (int i = 0; hw->cmd.usr; i++)
      if (i == 10000) return false;
  }
  return true;
}
