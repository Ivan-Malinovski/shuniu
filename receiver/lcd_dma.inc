// SPI3 remains owned by the panel thread. GDMA only sees aligned internal
// buffers, never PSRAM or the live framebuffer. One window is in flight.
#include <zephyr/drivers/dma.h>
#define LCD_TX DT_DMAS_CELL_BY_NAME(DT_NODELABEL(spi3), tx, channel)
BUILD_ASSERT(LCD_TX % 2 == 1 && LCD_TX < DT_PROP(DT_NODELABEL(dma), dma_channels));
static const struct device *const lcd_dma = DEVICE_DT_GET(DT_NODELABEL(dma));
static bool dma_enabled = true, dma_slow;
static bool dma_pixels(int x, int y, int w, int h) {
  // Two full landscape rows per block. Stay below the 4092-byte
  // descriptor limit and keep the indexed path's original memory budget.
#ifdef CONFIG_SHUNIU_COLOUR
  static _Alignas(16) uint32_t stage[2][480];
#else
  static _Alignas(16) uint32_t stage[2][256];
#endif
  struct burst_cursor cursor = {pixels + y * 240 + x / 2, w / 2, w / 2};
  struct dma_block_config block = {0};
  struct dma_config cfg = {
    .channel_direction = MEMORY_TO_PERIPHERAL,
    .dma_slot = DT_PROP(DT_NODELABEL(spi3), dma_host),
    .source_burst_length = 4, .dest_burst_length = 4,
    .block_count = 1, .head_block = &block,
  };
  spi_dev_t *hw = &GPSPI3;
  unsigned left = w * h / 2, index = 0;
  unsigned n = MIN(left, ARRAY_SIZE(stage[0]));
  const uint32_t *source = stage[index];
#ifdef CONFIG_SHUNIU_TWIN
  BUILD_ASSERT(TWIN_WORDS == ARRAY_SIZE(stage[0]));
  bool stream = list_window && twin_start_ui(x, y, w, h);
  unsigned strip = 0;
  if (stream) {
    stream = twin_wait(0, false);
    if (stream) source = twin.line[0];
  }
  if (!stream)
#endif
    stage_window(&cursor, stage[index], n);
  unsigned path = 3;
  while (left) {
    block.source_address = (uintptr_t)source;
    block.block_size = n * sizeof(uint32_t);
    // Configure/reset GDMA *before* priming SPI. The Zephyr driver resets
    // the channel during config. Apply SPI settings after GDMA starts, as
    // in the S3 HAL; do not start clocks until the TX FIFO has data.
    path = 4;
    if (dma_config(lcd_dma, LCD_TX, &cfg)) goto done;
    spi_ll_set_mosi_bitlen(hw, block.block_size * 8);
    spi_ll_dma_tx_fifo_reset(hw);
    spi_ll_outfifo_empty_clr(hw);
    spi_ll_dma_tx_enable(hw, true);
    hw->dma_int_clr.trans_done = 1;
    path = 5;
    if (dma_start(lcd_dma, LCD_TX)) goto done;
    path = 3;
    hw->cmd.update = 1;
    for (int i = 0; hw->cmd.update; i++) if (i == 10000) goto done;
    path = 9;
    for (int i = 0; hw->dma_conf.outfifo_empty; i++) if (i == 10000) goto done;
    spi_ll_user_start(hw);
#ifdef CONFIG_SHUNIU_TWIN
    // CPU1 expands ahead, DMA reads this immutable strip and CPU0 updates
    // the external screenshot mirror. Recycle only after SPI completion.
    if (stream) {
      unsigned pos = 0;
      while (pos < n) {
        if (!cursor.remaining) {
          cursor.next += 240 - cursor.width;
          cursor.remaining = cursor.width;
        }
        unsigned run = MIN(n - pos, (unsigned)cursor.remaining);
        memcpy(colour_buf->wire + (cursor.next - pixels) * 2, source + pos, run * 4);
        pos += run;
        cursor.next += run;
        cursor.remaining -= run;
      }
    }
#endif
    // Expand the next strip while SPI transmits the previous one.
    left -= n;
    index ^= 1;
    n = MIN(left, ARRAY_SIZE(stage[0]));
    source = stage[index];
#ifdef CONFIG_SHUNIU_TWIN
    if (!stream)
#endif
      if (left) stage_window(&cursor, stage[index], n);
    // GDMA EOF is neither necessary nor sufficient to identify the last
    // clock on SPI3. Wait on the SPI master's own sticky completion bit,
    // with interrupts enabled and a bounded fallback even if SPI stalls.
    path = 6;
    for (int i = 0; !spi_ll_usr_is_done(hw) || hw->cmd.usr; ++i)
      if (i == 20000) goto done;
    path = 7;
    if (hw->dma_int_raw.outfifo_empty_err) goto done;
#ifdef CONFIG_SHUNIU_TWIN
    if (stream) {
      ++strip;
      atomic_store_explicit(&twin.read, strip, memory_order_release);
      if (left) {
        stream = twin_wait(strip, false);
        if (stream) source = twin.line[strip % TWIN_LINES];
        else stage_window(&cursor, stage[index], n);
      } else {
        twin_finish(false);
        stream = false;
      }
    }
#endif
  }
  path = 2;
done:
  dma_stop(lcd_dma, LCD_TX);
#ifdef CONFIG_SHUNIU_TWIN
  if (stream) twin_stop(TWIN_ABORT);
#endif
  spi_ll_dma_tx_enable(hw, false);
  atomic_set(&lcd_path, path == 2 && dma_slow ? 10 : path);
  return path == 2;
}
