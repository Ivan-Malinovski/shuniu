// SPDX-License-Identifier: MIT
// The sole producer samples even while a long RGB transfer owns the panel.
// A full queue applies backpressure before the next GT911 read/ACK. Neither
// a down nor a lift is evicted. The panel alone decides where gestures start.
static uint32_t panel_epoch;
#ifdef CONFIG_SHUNIU_TOUCH_IRQ
BUILD_ASSERT(sizeof(((struct touch_packet *)0)->raw) == 1 + 8 * MT_SLOTS);
// Only during a stable native USB drag, lend the reader the existing
// report queue while the panel draws. Hold the lock for handoff, never
// while rendering. No new gesture may start here, even after a quick lift.
extern uint32_t mt_usb_epoch(void);
static bool reader_owns_mt;
static K_MUTEX_DEFINE(mt_gate);
static bool lend_mt(void) {
  if (!tracking || !native_pad || !mt_active || mt_slot || pending.count ||
      !usb_ready() || cancel_touch) return false;
  k_mutex_lock(&mt_gate, K_FOREVER);
  bool grant = !k_msgq_num_used_get(&touch_packets);
  reader_owns_mt = grant;
  k_mutex_unlock(&mt_gate);
  return grant;
}
static void reclaim_mt(void) {
  k_mutex_lock(&mt_gate, K_FOREVER);
  reader_owns_mt = false;
  k_mutex_unlock(&mt_gate);
}
static void enqueue_touch(struct touch_packet *sample, int n) {
  k_mutex_lock(&mt_gate, K_FOREVER);
  if (reader_owns_mt) {
    reader_owns_mt = panel_epoch == mt_usb_epoch() && !host_output_slot() && usb_ready();
    if (reader_owns_mt) {
      mt_packet(sample->raw, n, sample->info);
      sample->info.forwarded = true;
      if (!n) reader_owns_mt = false;
    }
  }
  // Publish before unlocking: a new grant cannot overtake an older sample.
  k_msgq_put(&touch_packets, sample, K_NO_WAIT);
  k_mutex_unlock(&mt_gate);
  panel_signal_work();
}
#ifdef CONFIG_SHUNIU_GT_MATRIX
#include "gt_matrix.inc"
#ifdef CONFIG_SHUNIU_PAD_EARLY
#include "gt_early.inc"
#endif
#endif
static void sample_touch(void *a, void *b, void *c) {
  k_sem_take(&touch_start, K_FOREVER);
  bool active = false;
  for (;;) {
    k_sem_take(&touch_event, K_MSEC(active || !touch_irq ? 4 : 40));
    if (!k_msgq_num_free_get(&touch_packets)) {
      panel_signal_work();
      k_msleep(1);
      continue;
    }
    struct touch_packet sample = {0};
    k_mutex_lock(&touch_bus_lock, K_FOREVER);
    atomic_inc(&touch_polls);
    int n = gt_fetch(sample.raw, active);
    if (n >= 0) {
      sample.info.cycles = k_cycle_get_32();
      sample.info.stamp = k_uptime_get_32();
#ifdef CONFIG_SHUNIU_PAD_EARLY
      early_hint(&sample, n, active);
#endif
      active = n > 0;
      // Only this producer can consume the free slot checked above.
      enqueue_touch(&sample, n);
    }
#ifdef CONFIG_SHUNIU_GT_MATRIX
    matrix_step(n, sample.raw, active);
#ifdef CONFIG_SHUNIU_PAD_EARLY
    early_read(n, active);
#endif
#endif
    k_mutex_unlock(&touch_bus_lock);
  }
}
K_THREAD_DEFINE(touch_reader, 3584, sample_touch, NULL, NULL, NULL, 8, 0, 0);
#endif
static int panel_contacts(uint8_t *raw, bool active, struct touch_info *info) {
#ifdef CONFIG_SHUNIU_TOUCH_IRQ
  struct touch_packet sample;
  if (k_msgq_get(&touch_packets, &sample, K_NO_WAIT)) return -1;
  memcpy(raw, sample.raw, sizeof sample.raw);
  *info = sample.info;
  return gt_decode(raw, raw[0] & 15);
#else
  if (!contact_due(active)) return -1;
  atomic_inc(&touch_polls);
  int n = read_contacts(raw, active);
  *info = (struct touch_info){.cycles = k_cycle_get_32(), .stamp = k_uptime_get_32()};
  return n;
#endif
}
static void panel_gt_service(bool active) {
#ifdef CONFIG_SHUNIU_GT_MATRIX
  atomic_set(&matrix_pad, !menu && !ambient && native_pad && page == PAGE_PAD && !host_output_slot() && usb_ready());
#endif
#ifdef CONFIG_SHUNIU_TOUCH_IRQ
  // Do not block normal drawing on the sampler's I2C transaction. A pending
  // calibration must not change the coordinate scale under queued packets.
  k_spinlock_key_t key = k_spin_lock(&gt_lock);
  bool requested = gt_result == GT_PENDING;
  k_spin_unlock(&gt_lock, key);
  if (!requested) return;
  k_mutex_lock(&touch_bus_lock, K_FOREVER);
#ifdef CONFIG_SHUNIU_PAD_EARLY
  early.valid = early.tried = early.tracking = false;
#endif
  gt_service(active || k_msgq_num_used_get(&touch_packets));
  k_mutex_unlock(&touch_bus_lock);
#else
  gt_service(active);
#endif
}
