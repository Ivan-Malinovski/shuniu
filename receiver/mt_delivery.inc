// Tag the queue with its original transport. Never reinterpret buffered USB
// contact data as a BLE gesture, or vice versa, even across a rapid switch.
static unsigned mt_slot;
static bool usb_lift_due;
#ifdef CONFIG_SHUNIU_PAD_BURST
#include "mt_burst.h"
static struct mt_burst burst;
#endif
#ifdef CONFIG_SHUNIU_PAD_SOFTSTART
#include "mt_soft.h"
static struct mt_soft soft;
extern void mt_midpoint_sent(void);
#endif
static void mt_reset(unsigned slot) {
  // USB may still own the transfer buffer when the user leaves USB. Only
  // a neutral report may be retried on that now-standby interface.
  if (!mt_slot && slot && (pending.count || mt_active)) usb_lift_due = true;
  if (!slot) usb_lift_due = false;  // the new queue starts with a lift
  mt_onset_reset();
#ifdef CONFIG_SHUNIU_PAD_BURST
  burst = (struct mt_burst){0};
#endif
#ifdef CONFIG_SHUNIU_PAD_SOFTSTART
  soft = (struct mt_soft){0};
#endif
  mt_slot = slot;
  contacts = (struct mt_report){0};
  mt_neutral(&pending, &contacts);
  mt_active = false;
}
static void mt_flush(void) {
  if (usb_lift_due && usb_connected()) {
    struct mt_report lift = {0};
    mt_frame(&lift, NULL, 0, 0, 0);
    if (!mt_submit(&lift, 0)) usb_lift_due = false;
  }
  if (mt_slot != host_output_slot()) return;
  // If the radio rejected a queued notification, send a clean lift even
  // when the user has already left the pad and no more samples are coming.
  if (mt_slot && host_pad_ready() && shuniu_hog_pad_resync()) {
    struct mt_report last = contacts;
    struct mt_report lift = {0};
    mt_neutral(&pending, &lift);
    if (mt_active) mt_push(&pending, last);
  }
  if (!pending.count) return;
#ifdef CONFIG_SHUNIU_PAD_SOFTSTART
  // Existing 1 ms panel retries deliver the real endpoint. No sleep in
  // the sampler, and a new sample or lift cancels the hold immediately.
  if (soft.waiting && k_cycle_get_32() - soft.endpoint < k_us_to_cyc_ceil32(4000)) return;
  soft.waiting = false;
#endif
  const struct mt_report *r = &pending.reports[pending.head];
  if (mt_slot ? (host_pad_ready() && !shuniu_hog_pad_submit(r)) :
                (usb_ready() && !mt_submit(r, pending.cycles[pending.head]))) {
    pending.head = (pending.head + 1) % 8;
    pending.count--;
  }
}
#ifdef CONFIG_SHUNIU_PAD_EARLY
static void mt_input_hint(const uint8_t *b, unsigned n, uint32_t cycles,
                          bool hint, int x, int y) {
#else
static void mt_input(const uint8_t *b, unsigned n, uint32_t cycles) {
#endif
  if (mt_slot != host_output_slot()) return;
  struct mt_report next = contacts;
  if (!mt_frame_scaled(&next, b, n, turn, sensitivity, gt_factor, mt_slot == 0))
    return;
#ifdef CONFIG_SHUNIU_PAD_SOFTSTART
  // A report may arrive while the panel is drawing. Do not let another
  // midpoint displace a deferred real position when the endpoint is free.
  if (soft.waiting) {
    soft.waiting = false;
    mt_flush();
  }
#endif
  bool down = !mt_slot && n && !mt_active;
  if (!mt_slot) mt_onset_input(&contacts, &next, cycles, (4 + sensitivity) * (4 / gt_factor));
#ifdef CONFIG_SHUNIU_PAD_SOFTSTART
  if (!mt_slot && gt_factor == 4) {
    struct mt_report mid = next;
    // Keep onset telemetry and contacts in sensor space. Synthetic reports
    // have no timestamp; only the real position gets a USB completion tag.
    if (mt_midpoint(&soft, &contacts, &mid, 4 + sensitivity, cycles,
                    k_us_to_cyc_ceil32(55000)) && !pending.count && usb_ready() &&
        k_cycle_get_32() - cycles < k_us_to_cyc_ceil32(2000) && !mt_submit(&mid, 0)) {
      soft.endpoint = cycles;
      soft.waiting = true;
      mt_midpoint_sent();
    }
  }
#endif
#ifdef CONFIG_SHUNIU_PAD_BURST
  // Keep the sensor frame for diagnostics and the next delta. Apply the
  // translation only to the outgoing USB copy, before queue coalescing.
  struct mt_report raw = next;
#ifdef CONFIG_SHUNIU_PAD_EARLY
  if (hint && !mt_slot && gt_factor == 4 && !burst.finished && !burst.changes &&
      burst.mask && mt_mask(&next) == burst.mask) {
    int gain = 4 + sensitivity;
    x *= (turn == 1 || turn == 2) ? -gain : gain;
    y *= turn >= 2 ? -gain : gain;
    burst.x = -(burst.paid_x = turn & 1 ? y : x);
    burst.y = -(burst.paid_y = turn & 1 ? x : y);
  }
#endif
  if (!mt_slot && gt_factor == 4)
    mt_limit_burst(&burst, &contacts, &next, 4 + sensitivity, cycles,
                   k_us_to_cyc_ceil32(45000), k_us_to_cyc_ceil32(16000));
  contacts = raw;
#else
  contacts = next;
#endif
  mt_active = n != 0;
  mt_push_at(&pending, next, cycles);
  if (down) pending.tail_down = true;
  mt_flush();
}
#ifdef CONFIG_SHUNIU_PAD_EARLY
static void mt_input(const uint8_t *b, unsigned n, uint32_t cycles) {
  mt_input_hint(b, n, cycles, false, 0, 0);
}
#endif
