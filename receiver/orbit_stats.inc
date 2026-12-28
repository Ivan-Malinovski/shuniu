// SPDX-License-Identifier: MIT
// Only the panel thread runs trials. USB copies a small, completed snapshot;
// it never touches the display bus, PSRAM, the live gesture or the model.
#ifdef CONFIG_SHUNIU_COLOUR
#include "orbit_timing.h"
struct orbit_stats {
  uint32_t frames, stamp, triangles, draw_us, scan_us, pixels, peak_us;
  uint32_t pairs, scalar_cycles, vector_cycles, mismatches;
  struct orbit_timing spin;
  uint16_t side;
};
static struct orbit_stats trial, published;
static struct k_spinlock orbit_lock;
static uint32_t list_us;
static uint16_t list_frames;
static struct slide_stats {
  uint32_t count, prepare_ms, send_ms;
  uint8_t steps, interrupted;
  uint32_t mean_us, peak_us;
} slide_result;
#ifdef CONFIG_SHUNIU_VECTOR
// Same source and geometry as aligned DMA staging. Interleave order to
// balance warm-cache bias. Never send the comparison buffers to the panel.
static void orbit_compare(void) {
  if (trial.pairs >= 64 || trial.mismatches) return;
  static _Alignas(16) uint32_t scratch[2][64];
  unsigned y = (trial.pairs * 37u) % 272u;
  const uint8_t *start = pixels + y * 240 + 80;
  for (unsigned i = 0; i < 2; i++) {
    bool vector = (trial.pairs + i) & 1u;
    struct burst_cursor c = {start, 64, 64};
    uint32_t then = k_cycle_get_32();
    burst_rgb_mode(&c, scratch[vector], 64, pixels, colour_buf->wire, vector);
    uint32_t cost = k_cycle_get_32() - then;
    if (vector) trial.vector_cycles += cost;
    else trial.scalar_cycles += cost;
  }
  trial.pairs++;
  if (memcmp(scratch[0], scratch[1], sizeof scratch[0])) {
    trial.mismatches++;
    vector_ok = false; // Sticky until reboot. Stop using the suspect writer.
  }
}
#endif
static void orbit_publish(unsigned count, uint32_t start, uint32_t spin_id, bool spinning) {
  trial.scan_us = k_cyc_to_us_floor32(k_cycle_get_32() - start);
  trial.frames++;
  trial.stamp = k_uptime_get_32();
  // Measure consecutive finished raster+send batches, not the USB polling
  // rate. Freeze the result so reading it cannot change the run itself.
  orbit_sample(&trial.spin, spin_id, spinning, trial.stamp, trial.draw_us, trial.scan_us);
  trial.pixels = count;
  trial.peak_us = MAX(trial.peak_us, trial.draw_us + trial.scan_us);
#ifdef CONFIG_SHUNIU_VECTOR
  orbit_compare();
#endif
  k_spinlock_key_t key = k_spin_lock(&orbit_lock);
  published = trial;
  k_spin_unlock(&orbit_lock, key);
}
#endif
void orbit_report(uint8_t *buf, bool timing) {
  (void)timing;
  buf[8] = 1;
#ifdef CONFIG_SHUNIU_COLOUR
  // The USB control reader owns this latch. Never mix two frames across
  // the base report and optional pacing page, even while the panel updates.
  static struct orbit_timing saved;
  static uint32_t saved_frame;
  if (timing) {
    buf[9] = 0x80;
    sys_put_le32(saved_frame, buf + 12);
    sys_put_le32(saved.max_gap_ms, buf + 16);
    sys_put_le32(saved.draw_us, buf + 20);
    sys_put_le32(saved.scan_us, buf + 24);
    // Independent of the spin latch. Retain the latest completed slide
    // even after header or animation updates overwrite last_pixels.
    k_spinlock_key_t k = k_spin_lock(&orbit_lock);
    struct slide_stats slide = slide_result;
    uint16_t lists = list_frames;
    uint32_t list_time = list_us;
    k_spin_unlock(&orbit_lock, k);
    memcpy(buf + 56, "LS", 2);
    sys_put_le16(lists, buf + 58);
    sys_put_le32(list_time, buf + 60);
    memcpy(buf + 28, "SL", 2);
    buf[30] = slide.steps;
    buf[31] = slide.interrupted;
    sys_put_le32(slide.count, buf + 32);
    sys_put_le32(slide.prepare_ms, buf + 36);
    sys_put_le32(slide.send_ms, buf + 40);
    if (slide.peak_us) {
      memcpy(buf + 44, "TX", 2);
      sys_put_le32(slide.mean_us, buf + 48);
      sys_put_le32(slide.peak_us, buf + 52);
    }
    return;
  }
  k_spinlock_key_t key = k_spin_lock(&orbit_lock);
  struct orbit_stats s = published;
  k_spin_unlock(&orbit_lock, key);
  saved = s.spin;
  saved_frame = s.frames;
  buf[9] = 1 | 4; // colour + optional pacing page
#ifdef CONFIG_SHUNIU_VECTOR
  buf[9] |= 2;
#endif
  sys_put_le16(s.side, buf + 10);
  sys_put_le32(s.frames, buf + 12);
  sys_put_le32(s.stamp, buf + 16);
  sys_put_le32(s.triangles, buf + 20);
  sys_put_le32(s.draw_us, buf + 24);
  sys_put_le32(s.scan_us, buf + 28);
  sys_put_le32(s.pixels, buf + 32);
  sys_put_le32(s.peak_us, buf + 36);
  sys_put_le32(s.pairs, buf + 40);
  sys_put_le32(s.scalar_cycles, buf + 44);
  sys_put_le32(s.vector_cycles, buf + 48);
  sys_put_le32(s.mismatches, buf + 52);
#ifdef CONFIG_SHUNIU_TWIN
  // Vector trials and Twin are exclusive. Leave the legacy pair count zero.
  buf[9] |= 8;
  sys_put_le32(atomic_get(&twin_ui), buf + 44);
  sys_put_le32(atomic_get(&twin_3d), buf + 48);
  sys_put_le32(atomic_get(&twin_status), buf + 52);
#endif
  sys_put_le32(sys_clock_hw_cycles_per_sec(), buf + 56);
  sys_put_le16(s.spin.frames, buf + 60);
  sys_put_le16(s.spin.elapsed_ms, buf + 62);
#endif
}
