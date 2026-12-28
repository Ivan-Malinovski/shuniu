// SPDX-License-Identifier: MIT
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include "receiver/gt_profiles.h"
// Exercise the real transaction logic with an in-memory controller. The
// synthetic table stands in for approved stock; test the fingerprint separately.
static uint8_t stock[186], chip[186], gt_snapshot[186];
static uint8_t sample_status, version[2] = {0x60, 0x10};
static unsigned gt_factor, writes, failures;
static int gt_valid, bus;
static bool mock_supported(const uint8_t *t) {
  uint8_t copy[186];
  memcpy(copy, t, 186);
  gt_set_fields(copy, 0);
  return gt_valid_fields(t) && !memcmp(copy, stock, 186);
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
  else if (reg == 0x8144) {assert(n == 2); memcpy(out, version, 2);}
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
static bool rate_ok;
static bool touch_rate(bool fast) { assert(!fast); return rate_ok; }
#define gt_supported mock_supported
#include "receiver/gt_settings.inc"
#undef gt_supported
int main(int argc, char **argv) {
  stock[0] = 42; stock[GT_SWITCH1] = 0xfd; stock[GT_SWITCH3] = 0xe7; gt_set_fields(stock, 0);
  assert(!gt_supported(stock));
  if (argc == 2) {
    FILE *f = fopen(argv[1], "rb");
    assert(f && fread(stock, 1, 186, f) == 186); fclose(f);
    for (unsigned m = 0; m <= 9; m++) {
      memcpy(chip, stock, 186); gt_set_fields(chip, m); assert(gt_supported(chip));
      chip[6] ^= 1; gt_set_fields(chip, m); assert(!gt_supported(chip));
    }
  }
  for (int filter = 0; filter <= 8; filter++) {
    uint8_t prior[186];
    memcpy(prior, stock, 186);
    gt_set_fields(prior, filter + 1);
    for (int level = 0; level <= 5; level++) {
      memcpy(chip, prior, 186);
      gt_set_fields(chip, GT_NOISE_BASE + level);
      assert(gt_valid_fields(chip) && chip[11] == level && chip[9] == filter);
      if (argc == 2) assert(gt_supported(chip));
      for (int j = 0; j < 186; j++) if (j != 11 && j != 184) assert(chip[j] == prior[j]);
      gt_set_fields(chip, GT_NOISE_BASE + 5);
      assert(!memcmp(chip, prior, 186));
    }
    prior[11] = 6; gt_set_fields(prior, 1);
    assert(!gt_valid_fields(prior));
  }
  memcpy(chip, stock, 186);
  gt_set_fields(chip, GT_SHAPE_OFF);
  assert(!gt_valid_fields(chip));
  memcpy(chip, stock, 186);
  gt_set_fields(chip, GT_SITO_OFF);
  assert(!gt_valid_fields(chip));
  memcpy(gt_snapshot, stock, 186); memcpy(chip, stock, 186);
  gt_valid = gt_factor = gt_generation = 1;
  uint8_t page[54] = {0};
  assert(gt_config_page(1, page) && !memcmp(page+48, "NR0..5", 6));
  assert(gt_request(16, 1) && gt_request(1, 0));
  rate_ok = true;
  assert(!gt_request(11, 1)); gt_service(false);
  assert(gt_result == GT_UNKNOWN && !writes); // Stock is not precision.
  rate_ok = false; gt_generation = 1;
  assert(!gt_request(1, 1) && gt_request(1, 2)); gt_service(true);
  assert(gt_result == GT_BUSY && !writes && gt_request(1, 1));
  assert(!gt_request(1, 2)); gt_service(false);
  assert(gt_result == GT_READ_ERROR && !writes);
  rate_ok = true; gt_generation = 2;
  sample_status = 0x81; assert(!gt_request(1, 2)); gt_service(false);
  assert(gt_result == GT_BUSY && !writes);
  gt_generation = 2; sample_status = 0x01;
  assert(!gt_request(1, 2)); gt_service(false);
  assert(gt_result == GT_APPLIED && gt_factor == 4 && !chip[9] && writes == 1);
  assert(!gt_request(1, 3)); gt_service(false); assert(writes == 1);
  assert(!gt_request(11, 4)); gt_service(false);
  assert(gt_result == GT_APPLIED && chip[11] == 1 && writes == 2);
  assert(!gt_request(11, 5)); gt_service(false); assert(writes == 2);
  failures = 1; assert(!gt_request(10, 6)); gt_service(false);
  assert(gt_result == GT_RESTORED && !memcmp(gt_snapshot, chip, 186) && writes == 4);
  assert(chip[11] == 1);
  assert(!gt_request(15, 7)); gt_service(false);
  assert(gt_result == GT_APPLIED && gt_factor == 4 && chip[11] == 5 && chip[9] == 0);
  assert(!gt_request(11, 8)); gt_service(false);
  assert(!gt_request(0, 9)); gt_service(false);
  assert(gt_result == GT_APPLIED && gt_factor == 1 && !memcmp(stock, chip, 186));
  assert(gt_request(17, 10)); // firmware version unavailable
  memcpy(gt_firmware, version, 2);
  assert(gt_config_page(2, page) && !memcmp(page+48, "GTi1", 4));
  assert(gt_request(24, 10));
  unsigned saved = writes;
  assert(!gt_request(17, 10)); gt_service(false);
  assert(gt_result == GT_UNKNOWN && writes == saved);
  assert(!gt_request(1, 11)); gt_service(false);
  assert(!gt_request(11, 12)); gt_service(false);
  uint8_t baseline[186]; memcpy(baseline, chip, 186);
  saved = writes;
  version[0]++;
  assert(!gt_request(17, 13)); gt_service(false);
  assert(gt_result == GT_CHANGED && writes == saved);
  version[0]--;
  assert(!gt_request(17, 14)); gt_service(true);
  assert(gt_result == GT_BUSY && writes == saved);
  assert(!gt_request(17, 15)); gt_service(false);
  assert(gt_result == GT_APPLIED && writes == saved+1 && (chip[GT_MINI]&15)==1);
  for (int i=0; i<186; i++) if (i!=GT_MINI && i!=184) assert(chip[i]==baseline[i]);
  if (argc == 2) assert(gt_supported(chip));
  assert(!gt_request(16, 16)); gt_service(false);
  assert(gt_result == GT_APPLIED && !memcmp(chip, baseline, 186));
  failures = 1; assert(!gt_request(17, 17)); gt_service(false);
  assert(gt_result == GT_RESTORED && !memcmp(chip, baseline, 186));
  assert(!gt_request(17, 18)); gt_service(false);
  // Preserve mini-1, all other profile fields and all neighbouring bits.
  memcpy(baseline, chip, 186);
  saved = writes;
  assert(!gt_request(GT_FIRST_OFF, 19)); gt_service(true);
  assert(gt_result == GT_BUSY && writes == saved);
  version[0]++;
  assert(!gt_request(GT_FIRST_OFF, 20)); gt_service(false);
  assert(gt_result == GT_CHANGED && writes == saved);
  version[0]--;
  failures = 1;
  assert(!gt_request(GT_FIRST_OFF, 21)); gt_service(false);
  assert(gt_result == GT_RESTORED && !memcmp(chip, baseline, 186));
  assert(!gt_request(GT_FIRST_OFF, 22)); gt_service(false);
  assert(gt_result == GT_APPLIED && chip[7] == (baseline[7] | 0x20));
  for (int i=0; i<186; i++) if (i!=7 && i!=184) assert(chip[i]==baseline[i]);
  assert(mock_supported(chip));
  if (argc == 2) assert(gt_supported(chip));
  saved = writes;
  assert(!gt_request(GT_FIRST_OFF, 23)); gt_service(false);
  assert(gt_result == GT_APPLIED && saved == writes);
  assert(!gt_request(GT_FIRST_ON, 24)); gt_service(false);
  assert(gt_result == GT_APPLIED && !memcmp(chip, baseline, 186));
  assert(!gt_request(GT_FIRST_OFF, 25)); gt_service(false);
  // Keep the previous precision, mini-1, noise and first-off settings exactly.
  memcpy(baseline, chip, 186);
  saved = writes;
  assert(!gt_request(GT_SHAPE_OFF, 26)); gt_service(true);
  assert(gt_result == GT_BUSY && writes == saved);
  version[0]++;
  assert(!gt_request(GT_SHAPE_OFF, 27)); gt_service(false);
  assert(gt_result == GT_CHANGED && writes == saved);
  version[0]--;
  failures = 1;
  assert(!gt_request(GT_SHAPE_OFF, 28)); gt_service(false);
  assert(gt_result == GT_RESTORED && !memcmp(chip, baseline, 186));
  assert(!gt_request(GT_SHAPE_OFF, 29)); gt_service(false);
  assert(gt_result == GT_APPLIED && (chip[41] ^ baseline[41]) == 1 && !(chip[41] & 1));
  for (int i=0; i<186; i++) if (i!=41 && i!=184) assert(chip[i]==baseline[i]);
  assert(mock_supported(chip));
  if (argc == 2) assert(gt_supported(chip));
  saved = writes;
  assert(!gt_request(GT_SHAPE_OFF, 30)); gt_service(false);
  assert(gt_result == GT_APPLIED && saved == writes);
  assert(!gt_request(GT_SHAPE_ON, 31)); gt_service(false);
  assert(gt_result == GT_APPLIED && !memcmp(chip, baseline, 186));
  // The actual trial starts after restoring Shape_En on the precision profile.
  saved = writes;
  assert(!gt_request(GT_SITO_OFF, 32)); gt_service(true);
  assert(gt_result == GT_BUSY && writes == saved);
  version[0]++;
  assert(!gt_request(GT_SITO_OFF, 33)); gt_service(false);
  assert(gt_result == GT_CHANGED && writes == saved);
  version[0]--;
  failures = 1;
  assert(!gt_request(GT_SITO_OFF, 34)); gt_service(false);
  assert(gt_result == GT_RESTORED && !memcmp(chip, baseline, 186));
  assert(!gt_request(GT_SITO_OFF, 35)); gt_service(false);
  assert(gt_result == GT_APPLIED && (chip[6] ^ baseline[6]) == 4 && !(chip[6] & 4));
  for (int i=0; i<186; i++) if (i!=6 && i!=184) assert(chip[i]==baseline[i]);
  assert(mock_supported(chip));
  if (argc == 2) assert(gt_supported(chip));
  saved = writes;
  assert(!gt_request(GT_SITO_OFF, 36)); gt_service(false);
  assert(gt_result == GT_APPLIED && saved == writes);
  assert(!gt_request(GT_SITO_ON, 37)); gt_service(false);
  assert(gt_result == GT_APPLIED && !memcmp(chip, baseline, 186));
  assert(!gt_request(GT_SITO_OFF, 38)); gt_service(false);
  assert(!gt_request(GT_SHAPE_OFF, 39)); gt_service(false);
  assert(!gt_request(0, 40)); gt_service(false);
  assert(gt_result == GT_APPLIED && !memcmp(chip, stock, 186));
  failures = 2; assert(!gt_request(9, 41)); gt_service(false);
  assert(gt_result == GT_FAILED && !gt_valid && gt_request(1, 42));
  puts("GT911 transaction tests passed");
}
