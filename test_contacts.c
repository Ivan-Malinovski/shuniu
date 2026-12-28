#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <stdlib.h>
#include "receiver/gt_precision.h"
#define MT_SLOTS 5
#define PAGE_PAD 5
#define atomic_inc(p) (++*(p))
static unsigned gt_factor = 1, page, menu, gt_samples, gt_fractional, gt_small_steps;
static uint8_t gt_raw[41];
static uint8_t registers[41];
static int bus, reads, acks, fail;
static unsigned sizes[2];
static int read_gt(uint16_t address, uint8_t *dst, size_t n) {
  assert(reads < 2 && address == 0x814e + (reads ? sizes[0] : 0));
  assert(address + n <= 0x814e + sizeof registers);
  sizes[reads++] = n;
  if (reads == fail)
    return -1;
  memcpy(dst, registers + (address - 0x814e), n);
  return 0;
}
static int i2c_write(int device, uint8_t *buf, size_t size, int addr) {
  assert(!device && addr == 0x5d && size == 3 && !memcmp(buf, "\x81\x4e\0", 3));
  acks++;
  return fail == 3;
}
static unsigned slowdowns;
static bool touch_rate(bool fast) {
  assert(!fast && fail);
  slowdowns++;
  return true;
}
#include "receiver/gt911.inc"
int main(void) {
  uint8_t result[41];
  for (int i = 1; i <= 40; i++)
    registers[i] = i;
  for (int active = 0; active <= 1; active++) {
    for (int count = -1; count < 16; count++) {
      registers[0] = count < 0 ? 0 : 128 + count;
      reads = acks = 0;
      assert(read_contacts(result, active) == (count > 5 ? -1 : count));
      assert(acks == (count >= 0) && sizes[0] == (active ? 9 : 1));
      assert(reads == 1 + (count > active && count <= 5));
      if (count >= 0 && count <= 5)
        assert(!memcmp(result, registers, 1 + 8 * count));
    }
    registers[0] = 133;
    for (fail = 1; fail <= 3; fail++) {
      reads = acks = 0;
      assert(read_contacts(result, active) == -1 && acks == (fail == 3));
    }
    assert(slowdowns == 3);
    slowdowns = 0;
    fail = 0;
  }
  gt_factor = 4;
  page = PAGE_PAD;
  memset(registers, 0, sizeof registers);
  registers[0] = 129;
  for (int i = 0; i < 2; i++) {
    registers[2] = 40 + i;
    registers[4] = 80;
    reads = 0;
    assert(read_contacts(result, i) == 1);
    assert(result[2] == 10 && result[4] == 20 && gt_raw[2] == 40 + i);
  }
  assert(gt_samples == 2 && gt_fractional == 1 && gt_small_steps == 1);
}
