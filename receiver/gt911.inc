// May return zero for a real release. -1 means no new usable sample.
static int gt_fetch(uint8_t b[1 + 8 * MT_SLOTS], bool active) {
  uint8_t ack[] = {0x81, 0x4e, 0};
  // Idle polls read status only. Keep the first point in the same transfer
  // while tracking to avoid adding a transaction on every drag sample.
  unsigned first = active ? 9 : 1;
  if (read_gt(0x814e, b, first)) goto bus_error;
  if (!(b[0] & 128)) return -1;
  int points = b[0] & 15;
  unsigned bytes = 1 + 8 * points;
  if (points <= MT_SLOTS && bytes > first &&
      read_gt(0x814e + first, b + first, bytes - first)) goto bus_error;
  if (i2c_write(bus, ack, sizeof ack, 0x5d)) goto bus_error;
  if (points > MT_SLOTS) return -1;
  return points;
bus_error:
  // Retry on the next loop, without turning a bus error into a finger lift.
  touch_rate(false);
  return -1;
}

// Decode on the panel thread: UI conversion and probe counters are
// independent of native reports, which always use unrounded coordinates.
static int gt_decode(uint8_t b[1 + 8 * MT_SLOTS], int points) {
  if (points < 0) return -1;
  unsigned bytes = 1 + 8 * points;
  if (gt_factor == 4 && points) {
    memcpy(gt_raw, b, bytes);
    if (!gt_pixels(b, points, 4)) return -1;
  }
  // Aggregate only: no coordinate history leaves the panel.
  static int prev_id = -1, prev_x, prev_y;
  if (points == 1 && page == PAGE_PAD && !menu) {
    const uint8_t *raw = gt_factor == 4 ? gt_raw : b;
    int id = raw[1] & 15, x = raw[2] + raw[3]*256, y = raw[4] + raw[5]*256;
    atomic_inc(&gt_samples);
    if (gt_factor == 4 && ((x | y) & 3)) atomic_inc(&gt_fractional);
    if (gt_factor == 4 && id == prev_id && (x != prev_x || y != prev_y) &&
        abs(x-prev_x) < 4 && abs(y-prev_y) < 4) atomic_inc(&gt_small_steps);
    prev_id = id; prev_x = x; prev_y = y;
  } else prev_id = -1;
  return points;
}
#ifndef CONFIG_SHUNIU_TOUCH_IRQ
static int read_contacts(uint8_t b[1 + 8 * MT_SLOTS], bool active) {
  return gt_decode(b, gt_fetch(b, active));
}
#endif
