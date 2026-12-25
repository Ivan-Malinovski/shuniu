// SPDX-License-Identifier: MIT
// The panel thread alone owns I2C. USB callbacks only queue and copy.
#include "gt_profiles.h"
static struct k_spinlock gt_lock;
static uint32_t gt_generation;
static uint8_t gt_mode, gt_result;
enum { GT_IDLE, GT_PENDING, GT_APPLIED, GT_BUSY, GT_RESTORED, GT_FAILED,
       GT_ID_ERROR, GT_READ_ERROR, GT_CHANGED, GT_UNKNOWN, GT_STATUS_ERROR };

bool gt_config_page(unsigned page, uint8_t *dst) {
  k_spinlock_key_t key = k_spin_lock(&gt_lock);
  bool valid = page < 4 && atomic_get(&gt_valid);
  if (valid) memcpy(dst, gt_snapshot + page * 48, page == 3 ? 42 : 48);
  if (!page) {
    dst[48] = gt_generation ? 1 : 0;
    dst[49] = gt_result;
    sys_put_le32(gt_generation, dst + 50);
  }
  k_spin_unlock(&gt_lock, key);
  return valid;
}
int gt_request(unsigned mode, uint32_t generation) {
  k_spinlock_key_t key = k_spin_lock(&gt_lock);
  bool accept = generation && generation == gt_generation && mode <= 9 &&
                gt_result != GT_PENDING && atomic_get(&gt_valid);
  if (accept) {
    gt_mode = mode;
    gt_result = GT_PENDING;
    if (!++gt_generation) ++gt_generation;
  }
  k_spin_unlock(&gt_lock, key);
  return accept ? 0 : -EINVAL;
}
static bool gt_program(const uint8_t *target) {
  uint8_t msg[188] = {0x80, 0x47}, check[186];
  memcpy(msg + 2, target, 186);
  msg[187] = 1;
  int rc = i2c_write(bus, msg, sizeof msg, 0x5d);
  k_msleep(250);
  return !rc && !read_gt(0x8047, check, 186) && !memcmp(check, target, 186);
}
static void gt_service(bool active) {
  k_spinlock_key_t key = k_spin_lock(&gt_lock);
  bool pending = gt_result == GT_PENDING;
  unsigned mode = gt_mode;
  k_spin_unlock(&gt_lock, key);
  if (!pending) return;
  uint8_t id[4], dst[186], status;
  int result = GT_BUSY;
  if (active) goto done;
  if (read_gt(0x8140, id, 4) || memcmp(id, "911", 4)) { result = GT_ID_ERROR; goto done; }
  if (read_gt(0x8047, dst, 186)) { result = GT_READ_ERROR; goto done; }
  if (memcmp(dst, gt_snapshot, 186)) { result = GT_CHANGED; goto done; }
  if (!gt_supported(dst)) { result = GT_UNKNOWN; goto done; }
  if (read_gt(0x814e, &status, 1)) { result = GT_STATUS_ERROR; goto done; }
  // GT911 0x814e: the point count is invalid until bit 7 is set.
  if ((status & 128) && (status & 15)) goto done;
  gt_set_fields(dst, mode);
  if (!memcmp(dst, gt_snapshot, 186) || gt_program(dst)) result = GT_APPLIED;
  else result = gt_program(gt_snapshot) ? GT_RESTORED : GT_FAILED;
done:
  key = k_spin_lock(&gt_lock);
  if (result == GT_APPLIED) {
    memcpy(gt_snapshot, dst, 186);
    gt_factor = gt_scale(dst);
  } else if (result == GT_FAILED) {
    atomic_clear(&gt_valid);
    gt_generation = 0;
  }
  gt_result = result;
  k_spin_unlock(&gt_lock, key);
}
