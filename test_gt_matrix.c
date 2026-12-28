// SPDX-License-Identifier: MIT
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "receiver/gt_matrix.h"

typedef int atomic_t, k_spinlock_key_t;
#define k_spin_lock(l) 0
#define k_spin_unlock(l,k) ((void)(k))
#define atomic_get(x) (*(x))
#define atomic_set(x,y) (*(x)=(y))
#define k_sem_give(x) ((void)0)
#define k_msgq_num_used_get(x) 0
#define MAX(x,y) ((x) > (y) ? (x) : (y))
static uint8_t gt_snapshot[186] = {[27]=11,[28]=10,[29]=12}, gt_firmware[] = {0x60,0x10};
static int matrix_request, gt_result, gt_generation = 1, gt_valid = 1, touch_fast = 1;
enum { GT_PENDING = 1 };
static bool gt_filter_supported(void) { return true; }
static bool gt_supported(const uint8_t *cfg) { return cfg[27] == 11; }
static uint32_t now;
static uint32_t k_uptime_get_32(void) { return now; }
static int polarity, shift, reads;
static uint16_t sys_get_be16(const uint8_t *p) { return p[0]*256+p[1]; }
static uint16_t sys_get_le16(const uint8_t *p) { return p[1]*256+p[0]; }
static void sys_put_le16(uint16_t v, uint8_t *p) { p[0] = v; p[1] = v>>8; }
static int read_gt(int reg, uint8_t *out, unsigned len) {
  if (reg == 0x8140) { assert(len == 6); memcpy(out, "911\0\x60\x10", 6); }
  else if (reg == 0x8047) { assert(len == 186); memcpy(out, gt_snapshot, len); }
  else if (reg == 0x814e) { assert(len == 1); *out = 0; }
  else {
    int first = (reg-0x8b98)/2;
    assert((!first && len == MX_CELLS*2) || (first == 2*MX_COLS && len == 10*MX_COLS));
    reads++;
    for (int k = 0; k < (int)len/2; ++k) {
      int i = first+k;
      int v = 1650 + polarity*(i == 50 ? 160-shift : i == 51 ? 60+shift : 0);
      out[2*k] = v>>8; out[2*k+1] = v;
    }
  }
  return 0;
}
#include "receiver/gt_matrix.inc"
static int gt_factor = 4;
struct touch_packet {
  struct { uint32_t stamp; bool hint; int8_t early_x, early_y; } info;
  uint8_t raw[9];
};
#include "receiver/gt_early.inc"
static void test_early(void) {
  const int still[] = {1,0,-6,-5,-10,-12,-13,-11,-13,-9,-12,-15,-12,-13,-14};
  const int drag[] = {2,16,40,66,90,105};
  struct early_axis a = {0};
  for (unsigned i=0; i<sizeof still/sizeof *still; ++i)
    for (int j=0; j<24; ++j) assert(!early_axis_step(&a, still[i]));
  for (unsigned i=0; i<sizeof drag/sizeof *drag; ++i) {
    for (int j=0; j<24; ++j) early_axis_step(&a, drag[i]);
    if (i>=2) assert(a.out>0);
  }
  assert(a.out>=20 && a.out<=22);
  matrix_pad=1; polarity=shift=reads=0; now=UINT32_MAX-40;
  early_read(-1,false); assert(reads==2 && early.valid);
  polarity=-1;
  for (int i=0; i<32; ++i) {
    now+=8;
    struct touch_packet p = {.info.stamp=now};
    if (i>=17) p.raw[2]=4;
    early_hint(&p,1,i!=0);
    if (i<17) assert(p.info.hint && !p.info.early_x);
    if (i==16) assert(p.info.early_y>0);
    if (i>=17) assert(!p.info.hint);
    if (i==6) shift=45;
    early_read(1,true);
    if (i<4) assert(reads==2);
    if (i>=17) assert(reads==9);
  }
  early_read(0,false); matrix_pad=0; early_read(-1,false); assert(!early.valid);
  puts("Early: stationary and drag bin replay, cropped reads, handoff and timer wrap OK");
}
int main(void) {
  uint8_t raw[9] = {0}, out[56];
  assert(gt_matrix_start(2) && !matrix_request);
  gt_result = GT_PENDING; assert(gt_matrix_start(1)); gt_result = 0;
  for (int sign = -1; sign <= 1; sign += 2) {
    now = UINT32_MAX-400; matrix_pad = 0; polarity = shift = reads = raw[2] = 0;
    assert(!gt_matrix_start(1) && gt_matrix_start(1));
    matrix_step(-1, raw, false); assert(!reads);
    matrix_pad = 1; matrix_step(-1, raw, false); assert(matrix_phase == MX_ARMED && reads == 2);
    polarity = sign; matrix_step(1, raw, true);
    now += 10; matrix_step(1, raw, true); assert(reads == 3);
    shift = 35; now += 500; matrix_step(1, raw, true);
    now += 600; raw[2] = 5; matrix_step(1, raw, true);
    now += 6890; matrix_step(1, raw, true); assert(!matrix_request);
    gt_matrix_report(0, out); assert(out[0] == MX_DONE && sys_get_le16(out+2) == 1110);
    assert(out[20] == 1 && out[21] == 1 && sys_get_le16(out+22) == 0);
    assert(sys_get_le16(out+26) == 0 && sys_get_le16(out+28) > 40);
    assert(sys_get_le16(out+34) == 5 && (int16_t)sys_get_le16(out+18) == sign*160);
  }
  assert(!gt_matrix_start(1)); now += 120000; matrix_step(-1, raw, false);
  assert(matrix_phase == MX_TIMEOUT && !matrix_request);
  polarity = 0; assert(!gt_matrix_start(1)); matrix_step(-1, raw, false);
  matrix_step(2, raw, true); assert(matrix_phase == MX_INTERRUPTED && !matrix_request);
  puts("Passive matrix comparison OK");
  test_early();
}
