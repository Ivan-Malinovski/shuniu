// SPDX-License-Identifier: MIT
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include "receiver/gt_profiles.h"
// Exercise the real transaction logic with an in-memory controller. The
// synthetic table stands in for approved stock; test the fingerprint separately.
static uint8_t stock[186], chip[186], gt_snapshot[186];
static uint8_t sample_status;
static unsigned gt_factor, writes, failures;
static int gt_valid, bus;
static bool mock_supported(const uint8_t *t) {
  uint8_t copy[186];
  memcpy(copy, t, 186);
  gt_set_fields(copy, 0);
  return gt_scale(t) && !memcmp(copy, stock, 186);
}
struct k_spinlock {int unused;};
typedef int k_spinlock_key_t;
#define k_spin_lock(l) ((void)(l),0)
#define k_spin_unlock(l,k) ((void)(k))
#define atomic_get(x) (*(x))
#define atomic_clear(x) (*(x)=0)
#define k_msleep(ms) assert((ms)==250)
#define sys_put_le32(v,p) memcpy((p),&(v),4)
static int read_gt(int reg, uint8_t *out, int n) {
  if (reg == 0x8140) memcpy(out, "911", 4);
  else if (reg == 0x814e) *out = sample_status;
  else {assert(reg == 0x8047 && n == 186); memcpy(out, chip, 186);}
  return 0;
}
static int i2c_write(int dev, uint8_t *msg, int len, int addr) {
  assert(dev == bus && addr == 0x5d && len == 188 && msg[0] == 128 && msg[1] == 71 && msg[187] == 1);
  writes++;
  memcpy(chip, msg+2, 185);
  if (failures) {failures--; chip[6] ^= 1;}
  return 0;
}
#define gt_supported mock_supported
#include "receiver/gt_settings.inc"
#undef gt_supported
int main(int argc, char **argv) {
  stock[0] = 42; gt_set_fields(stock, 0);
  assert(!gt_supported(stock));
  if (argc == 2) {
    FILE *f = fopen(argv[1], "rb");
    assert(f && fread(stock, 1, 186, f) == 186); fclose(f);
    for (unsigned m = 0; m <= 9; m++) {
      memcpy(chip, stock, 186); gt_set_fields(chip, m); assert(gt_supported(chip));
      chip[6] ^= 1; gt_set_fields(chip, m); assert(!gt_supported(chip));
    }
  }
  memcpy(gt_snapshot, stock, 186); memcpy(chip, stock, 186);
  gt_valid = gt_factor = gt_generation = 1;
  assert(gt_request(10, 1) && gt_request(1, 0));
  assert(!gt_request(1, 1) && gt_request(1, 2)); gt_service(true);
  assert(gt_result == GT_BUSY && !writes && gt_request(1, 1));
  sample_status = 0x81; assert(!gt_request(1, 2)); gt_service(false);
  assert(gt_result == GT_BUSY && !writes);
  gt_generation = 2; sample_status = 0x01;
  assert(!gt_request(1, 2)); gt_service(false);
  assert(gt_result == GT_APPLIED && gt_factor == 4 && !chip[9] && writes == 1);
  assert(!gt_request(1, 3)); gt_service(false); assert(writes == 1);
  failures = 1; assert(!gt_request(0, 4)); gt_service(false);
  assert(gt_result == GT_RESTORED && !memcmp(gt_snapshot, chip, 186) && writes == 3);
  assert(!gt_request(0, 5)); gt_service(false);
  assert(gt_result == GT_APPLIED && gt_factor == 1 && !memcmp(stock, chip, 186));
  failures = 2; assert(!gt_request(9, 6)); gt_service(false);
  assert(gt_result == GT_FAILED && !gt_valid && gt_request(1, 7));
  puts("GT911 transaction tests passed");
}
