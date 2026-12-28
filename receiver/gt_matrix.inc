// SPDX-License-Identifier: MIT
// Passive GT911 diagnostic. 0x8b98 is a candidate from MediaTek's GT9xx
// gt9xx_openshort.h, not a published GT911 ABI. No command-mode changes.
#include "gt_matrix.h"
enum { MX_IDLE, MX_QUEUED, MX_ARMED, MX_TRACKING, MX_DONE, MX_DEVICE, MX_IO,
       MX_TIMEOUT, MX_INTERRUPTED, MX_NOISY };
struct mx_bin {
  int32_t row, col, peak;
  int16_t dx, dy;
  uint8_t frames, valid;
};
// Only the sampler touches these. USB sees a snapshot after capture.
static struct {
  uint32_t armed, start, last;
  uint16_t base[MX_CELLS];
  uint8_t frame[2*MX_CELLS];
  int x, y, id, first_ms, noise;
  bool have_center;
  struct mx_point origin;
  struct mx_bin bins[16];
} mx;
static atomic_t matrix_pad, matrix_phase;
static uint8_t matrix_result[4][56];

int gt_matrix_start(unsigned op) {
  if (!op) return 0;
  k_spinlock_key_t key = k_spin_lock(&gt_lock);
  bool valid = op == 1 && !matrix_request && gt_result != GT_PENDING &&
               gt_generation && atomic_get(&gt_valid) && gt_filter_supported();
  if (valid) {
    matrix_request = 1;
    memset(matrix_result, 0, sizeof matrix_result);
    mx.armed = k_uptime_get_32();
    atomic_set(&matrix_phase, MX_QUEUED);
  }
  k_spin_unlock(&gt_lock, key);
  if (valid) k_sem_give(&touch_event);
  return valid ? 0 : -EBUSY;
}
void gt_matrix_report(unsigned page_no, uint8_t *dst) {
  k_spinlock_key_t key = k_spin_lock(&gt_lock);
  memcpy(dst, matrix_result[page_no], 56);
  dst[0] = atomic_get(&matrix_phase);
  dst[1] = page_no;
  k_spin_unlock(&gt_lock, key);
}
static bool matrix_identity(void) {
  uint8_t id[6], config[186];
  return !read_gt(0x8140, id, sizeof id) && !memcmp(id, "911", 4) &&
         !memcmp(id + 4, gt_firmware, 2) &&
         !read_gt(0x8047, config, sizeof config) && !memcmp(config, gt_snapshot, sizeof config) &&
         gt_supported(config) && (config[27] & 31) == 11 && (config[28] & 31) == 10 &&
         config[29] == 12 && !(config[7] & 1);
}
static void matrix_finish(unsigned state) {
  // Four pages of four half-second bins. Never expose absolute positions,
  // raw frames, or a cell index. Publish only after all pages are ready.
  for (int page_no = 0; page_no < 4; ++page_no) {
    uint8_t page_data[56] = {0};
    sys_put_le16(mx.first_ms, page_data+2);
    sys_put_le16(mx.noise, page_data+4);
    sys_put_le16(mx.start ? k_uptime_get_32()-mx.start : 0, page_data+6);
    for (int j = 0; j < 4; ++j) {
      struct mx_bin *b = &mx.bins[4*page_no+j];
      uint8_t *d = page_data + 8 + 12*j;
      d[0] = b->frames;
      d[1] = b->valid;
      sys_put_le16(b->dx, d+2); sys_put_le16(b->dy, d+4);
      if (b->valid) {
        sys_put_le16(b->row/b->valid, d+6); sys_put_le16(b->col/b->valid, d+8);
      }
      if (b->frames) sys_put_le16(b->peak/b->frames, d+10);
    }
    k_spinlock_key_t key = k_spin_lock(&gt_lock);
    memcpy(matrix_result[page_no], page_data, sizeof page_data);
    k_spin_unlock(&gt_lock, key);
  }
  memset(&mx, 0, sizeof mx);
  k_spinlock_key_t key = k_spin_lock(&gt_lock);
  matrix_request = 0;
  atomic_set(&matrix_phase, state);
  k_spin_unlock(&gt_lock, key);
}
static bool matrix_read(void) { return !read_gt(0x8b98, mx.frame, sizeof mx.frame); }
static int matrix_baseline(uint16_t *base, uint8_t *frame, int *noise) {
  *noise = 0;
  // Two untouched frames, checked against this panel's measured idle range.
  for (int pass = 0; pass < 2; ++pass) {
    if (read_gt(0x8b98, frame, 2*MX_CELLS)) return MX_IO;
    for (int i = 0; i < MX_CELLS; ++i) {
      unsigned v = sys_get_be16(frame + 2*i);
      if (v < 1200 || v > 2300) return MX_DEVICE;
      if (pass) {
        int delta = abs((int)v - base[i]);
        *noise = MAX(*noise, delta);
        v = (v + base[i]) / 2;
      }
      base[i] = v;
    }
  }
  uint8_t status;
  if (read_gt(0x814e, &status, 1)) return MX_IO;
  if (*noise >= 32 || ((status & 128) && (status & 15))) return MX_NOISY;
  return MX_ARMED;
}
// Called after the normal ACK and enqueue, under touch_bus_lock. The extra
// read can delay the NEXT sample, so this is not a production input path.
static void matrix_step(int n, const uint8_t *raw, bool active) {
  int phase = atomic_get(&matrix_phase);
  if (phase < MX_QUEUED || phase > MX_TRACKING) return;
  uint32_t now = k_uptime_get_32();
  if (phase != MX_TRACKING && now - mx.armed >= 120000) return matrix_finish(MX_TIMEOUT);
  if (phase == MX_QUEUED) {
    if (!atomic_get(&matrix_pad) || active || k_msgq_num_used_get(&touch_packets)) return;
    if (!touch_fast || !matrix_identity()) return matrix_finish(MX_DEVICE);
    mx.first_ms = -1;
    int result = matrix_baseline(mx.base, mx.frame, &mx.noise);
    if (result != MX_ARMED) return matrix_finish(result);
    atomic_set(&matrix_phase, MX_ARMED);
    return;
  }
  if (!atomic_get(&matrix_pad) || !touch_fast || n > 1) return matrix_finish(MX_INTERRUPTED);
  if (phase == MX_TRACKING && (n == 0 || now - mx.start >= 8000)) return matrix_finish(MX_DONE);
  if (n != 1) return;
  int x = sys_get_le16(raw+2), y = sys_get_le16(raw+4), id = raw[1] & 15;
  if (phase == MX_ARMED) {
    mx.x = x; mx.y = y; mx.id = id; mx.start = now; mx.last = now - 40;
    atomic_set(&matrix_phase, MX_TRACKING);
  }
  if (id != mx.id) return matrix_finish(MX_INTERRUPTED);
  unsigned elapsed = now - mx.start;
  if (mx.first_ms < 0 && (x != mx.x || y != mx.y)) mx.first_ms = elapsed;
  if (now - mx.last < 40) return;
  mx.last = now;
  if (!matrix_read()) return matrix_finish(MX_IO);
  struct mx_point p = mx_center(mx.base, mx.frame);
  struct mx_bin *b = &mx.bins[elapsed / 500];
  ++b->frames; b->dx = x - mx.x; b->dy = y - mx.y;
  b->peak += p.peak;
  if (p.cells < 2) return;
  if (!mx.have_center) { mx.origin = p; mx.have_center = true; }
  ++b->valid;
  b->row += p.row - mx.origin.row;
  b->col += p.col - mx.origin.col;
}
