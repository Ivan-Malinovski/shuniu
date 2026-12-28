// SPDX-License-Identifier: MIT
// Sampler only, under touch_bus_lock. Never manufacture a contact or modify
// the controller coordinates. Attach a hint to the NEXT unchanged packet.
struct early_axis { int smooth, out; };
static int early_axis_step(struct early_axis *a, int delta) {
  // 1/256 pitch. Stationary 500ms means reached 15; slow drag reached 105.
  // Low-pass short fluctuations; retain hysteresis after crossing the gate.
  a->smooth = (2 * a->smooth + delta) / 3;
  int v = a->smooth;
  int target = v > 22 ? (v-22)/3 : v < -22 ? (v+22)/3 : 0;
  if (target > 22) target = 22;
  if (target < -22) target = -22;
  if (target > a->out + 1) a->out += target > a->out + 3 ? 2 : 1;
  if (target < a->out - 1) a->out -= target < a->out - 3 ? 2 : 1;
  return a->out;
}
static struct {
  uint16_t base[MX_CELLS];
  uint8_t frame[2*MX_CELLS];
  uint32_t idle, start, last;
  bool valid, tried, tracking, located;
  int id, x, y, first;
  struct mx_point origin;
  struct early_axis row, col;
} early;
static bool early_enabled(void) {
  int phase = atomic_get(&matrix_phase);
  return atomic_get(&matrix_pad) && touch_fast && gt_factor == 4 &&
         atomic_get(&gt_valid) && gt_filter_supported() &&
         !(phase >= MX_QUEUED && phase <= MX_TRACKING);
}
static void early_hint(struct touch_packet *p, int n, bool was_active) {
  uint32_t now = p->info.stamp;
  int id = p->raw[1] & 15, x = sys_get_le16(p->raw+2), y = sys_get_le16(p->raw+4);
  if (n != 1 || !early_enabled() || !early.valid) {
    early.tracking = false;
    return;
  }
  if (!was_active) {
    early.start = early.last = now;
    early.tracking = true;
    early.located = false;
    early.id = id; early.x = x; early.y = y;
    early.row = early.col = (struct early_axis){0};
  }
  if (id != early.id || x != early.x || y != early.y || now-early.start >= 8000)
    early.tracking = false;
  if (early.tracking) {
    p->info.hint = true;
    p->info.early_x = early.row.out;
    p->info.early_y = early.col.out;
  }
}
static void early_read(int n, bool active) {
  if (!early_enabled()) {
    early.valid = early.tried = early.tracking = false;
    return;
  }
  uint32_t now = k_uptime_get_32();
  if (!active) {
    if (!early.tried || now-early.idle >= (early.valid ? 30000u : 1500u)) {
      if (k_msgq_num_used_get(&touch_packets)) return;
      int noise;
      early.idle = now;
      early.tried = true;
      early.valid = matrix_identity() &&
                    matrix_baseline(early.base, early.frame, &noise) == MX_ARMED;
    }
    return;
  }
  if (n != 1 || !early.tracking || now-early.last < (early.located ? 16u : 28u)) return;
  early.last = now;
  // One full read only if the coordinate is still frozen. Thereafter read
  // five contiguous drive rows (~2.8ms at 400kHz), never the full grid.
  int first = early.located ? early.first : 0;
  int end = early.located ? first + 5*MX_COLS : MX_CELLS;
  if (read_gt(0x8b98 + 2*first, early.frame + 2*first, 2*(end-first))) {
    early.tracking = early.valid = false;
    return;
  }
  struct mx_point p = mx_region(early.base, early.frame, first, end);
  if (p.cells < 2 || p.peak > -65 || p.peak < -500) {
    early.tracking = false;
    return;
  }
  if (!early.located) {
    int row = (p.row+128)/256;
    if (row < 2) row = 2;
    if (row > MX_ROWS-3) row = MX_ROWS-3;
    early.first = (row-2)*MX_COLS;
    early.origin = p;
    early.located = true;
    return;
  }
  int dx = p.row-early.origin.row, dy = p.col-early.origin.col;
  if (abs(dx) > 160 || abs(dy) > 160) {
    early.tracking = false;
    return;
  }
  early_axis_step(&early.row, dx);
  early_axis_step(&early.col, dy);
}
