#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "receiver/ble_pad.h"

// Decode independently, including X and Y fields crossing byte boundaries.
static unsigned bits(const struct ble_pad_body *b, unsigned start, unsigned n) {
  unsigned result = 0;
  for (unsigned j = 0; j < n; ++j) {
    unsigned bit = start + j;
    result |= ((b->bytes[bit/8] >> (bit%8)) & 1u) << j;
  }
  return result;
}
static void check(const struct mt_report *r) {
  struct ble_pad_body b = ble_pad_pack(r);
  assert(sizeof(b) == 18 && bits(&b, 140, 4) == MT_SLOTS);
  for (unsigned i = 0; i < MT_SLOTS; i++) {
    unsigned pos = i * 28;
    assert(bits(&b, pos, 1) == r->finger[i].flags);
    assert(bits(&b, pos+1, 3) == i);
    assert(bits(&b, pos+4, 12) == r->finger[i].x);
    assert(bits(&b, pos+16, 12) == r->finger[i].y);
  }
}
// Check the actual HID short items, not just the size of the encoder.
static void check_map(void) {
  const uint8_t map[] = {BLE_PAD_DESCRIPTOR};
  struct state { unsigned size, count, id, maximum; } g = {0}, saved = {0};
  unsigned field = 0, features = 0, depth = 0;
  const unsigned sizes[] = {1, 3, 12}, maxima[] = {1, 4, MT_MAX};
  for (size_t i = 0; i < sizeof map;) {
    unsigned tag = map[i++], len = tag & 3, v = 0;
    assert(len <= 2 && i+len <= sizeof map);
    for (unsigned j = 0; j < len; j++) v |= (unsigned)map[i++] << (8*j);
    switch (tag) {
    case 0xa4: assert(!depth); depth++; saved = g; break;
    case 0xb4: assert(depth); depth--; g = saved; break;
    case 0x85: g.id = v; break;
    case 0x75: g.size = v; break;
    case 0x95: g.count = v; break;
    case 0x25: case 0x26: g.maximum = v; break;
    case 0x81:
      assert(g.id == BLE_PAD_INPUT && v == 2);
      if (field == 15) assert(g.size == 4 && g.maximum == MT_SLOTS && g.count == 1);
      else assert(g.size == sizes[field%3] && g.maximum == maxima[field%3] &&
                  g.count == (field%3 == 2 ? 2 : 1));
      field++;
      break;
    case 0xb1:
      assert(g.id == BLE_PAD_MAXIMUM && g.size == 8 && g.count == 1 && g.maximum == MT_SLOTS);
      features++;
      break;
    }
  }
  assert(field == 16 && features == 1 && !depth);
}

static unsigned slot, turn, sensitivity = 1, gt_factor = 1, usb, ble;
static bool mt_active, usb_busy, ble_busy, resync, subscribed;
static struct mt_queue pending;
static struct mt_report contacts;
static unsigned host_output_slot(void) { return slot; }
static bool usb_connected(void) { return true; }
static bool usb_ready(void) { return !slot; }
static bool host_pad_ready(void) { return subscribed; }
bool shuniu_hog_pad_resync(void) { bool v = resync; resync = false; return v; }
static uint32_t submitted;
#if defined(CONFIG_SHUNIU_PAD_SOFTSTART) || defined(CONFIG_SHUNIU_PAD_BURST)
static struct mt_report sent;
#define k_us_to_cyc_ceil32(us) ((uint32_t)(us))
#endif
#ifdef CONFIG_SHUNIU_PAD_SOFTSTART
static uint32_t now_us;
static unsigned mids;
static uint32_t k_cycle_get_32(void) { return now_us; }
void mt_midpoint_sent(void) { ++mids; }
#endif
int mt_submit(const struct mt_report *r, uint32_t cycles) {
  assert(!slot || !mt_mask(r));
  if (usb_busy) return -1;
  for (int i = 0; i < MT_SLOTS; ++i) if (r->finger[i].flags) {
    // These test points are near the origin or its rotation. A BLE range
    // must not leak into the USB report after a route change.
    assert(r->finger[i].x <= MT_USB_MAX && r->finger[i].y <= MT_USB_MAX);
  }
#if defined(CONFIG_SHUNIU_PAD_SOFTSTART) || defined(CONFIG_SHUNIU_PAD_BURST)
  sent = *r;
#endif
  submitted = cycles;
  usb = mt_mask(r);
  return 0;
}
int shuniu_hog_pad_submit(const struct mt_report *r) {
  assert(slot && subscribed);
  if (ble_busy) return -1;
  check(r); ble = mt_mask(r);
  return 0;
}
#include "receiver/mt_onset.h"
static struct mt_onset onset;
void mt_onset_reset(void) { onset = (struct mt_onset){0}; }
void mt_onset_input(const struct mt_report *prev, const struct mt_report *next,
                    uint32_t cycles, int gain) {
  onset_sample(&onset, prev, next, cycles, gain);
}
#include "receiver/mt_delivery.inc"
static void test_restart(void) {
  struct mt_onset first = {0};
  struct mt_restart r = {0};
  struct mt_report prev = {0}, next = {0};
  next.finger[3].flags = 1;
  uint32_t t = UINT32_MAX-1110;
  // Millisecond test clock crosses rollover during the second hold.
  for (int i=0; i<270; ++i, t+=10) {
    if (i==90) next.finger[3].x += 45;
    if (i==91) next.finger[3].x += 30;
    if (i>=250) next.finger[3].x += 5;
    onset_sample(&first,&prev,&next,t,5);
    restart_sample(&r,&first,&prev,&next,t,5,600,50);
    if (i<250) assert(!r.burst.changes);
    prev=next;
  }
  assert(r.burst.changes==7 && r.still==158 && r.burst.tag[1]-r.burst.tag[0]==1590);
  assert(first.step[0]==9 && first.step[1]==6);
  for (unsigned j=0; j<7; ++j) assert(r.burst.step[j]==1);
  onset_done(&r.burst,r.burst.tag[1],0); assert(r.burst.completed==2);
  struct mt_report lift={0};
  onset_sample(&first,&prev,&lift,t,5);
  restart_sample(&r,&first,&prev,&lift,t,5,600,50);
  assert(r.burst.changes==7);
  onset_sample(&first,&lift,&next,++t,5);
  restart_sample(&r,&first,&lift,&next,t,5,600,50);
  assert(!r.burst.changes && !r.travel);
  for (int i=0; i<30; ++i) {
    prev=next; if (i==0 || i==29) next.finger[3].y += 50;
    t += i==29 ? 2000 : 10;
    onset_sample(&first,&prev,&next,t,5);
    restart_sample(&r,&first,&prev,&next,t,5,600,50);
  }
  assert(!r.burst.changes); // missing samples aren't a hold
  assert(r.gaps==1);
  // One-unit drift splits the hold; prefer the longest run, not the last.
  for (int i=1; i<=119; ++i) {
    prev=next;
    if (i==10 || i==44 || i==50 || i==52 || i==119) next.finger[3].x+=5;
    t+=10;
    onset_sample(&first,&prev,&next,t,5);
    restart_sample(&r,&first,&prev,&next,t,5,600,50);
    if (i==10) onset_done(&r.burst,t,0);
    if (i==52) {
      assert(!r.confirmed && r.captured_still==33 && r.burst.changes==3);
      assert(r.burst.tag[1]==t-80 && !r.burst.completed);
    }
  }
  assert(r.confirmed && r.captured_still==66 && r.burst.changes==1);
  assert(r.burst.tag[1]==t && !r.burst.completed);
  onset_sample(&first,&next,&lift,++t,5);
  onset_sample(&first,&lift,&next,++t,5);
  restart_sample(&r,&first,&lift,&next,t,5,600,50);
  assert(!r.confirmed && !r.captured_still && !r.gaps);
  next.finger[2].flags=1;
  onset_sample(&first,&prev,&next,++t,5);
  restart_sample(&r,&first,&prev,&next,t,5,600,50);
  assert(first.mixed && !r.burst.changes);
  puts("Paired motion: new contact, held restart, wrap, gap and second finger passed");
}
static void test_origin(void) {
  uint8_t point[9] = {0, 3, 7, 0, 8};
  gt_factor = 4;
  usb_busy = true;
  mt_input(point, 1, UINT32_MAX-6);
  mt_input(point, 1, 1); // stationary
  point[2]++;
  mt_input(point, 1, 8);
  point[4] += 26;
  mt_input(point, 1, 15);
  mt_input(NULL, 0, 22);
  assert(pending.count == 3 && !onset.held && onset.changes == 2);
  assert(onset.step[0] == 1 && onset.step[1] == 26 && onset.sample[0] == 3);
  assert(onset.tag[1] - onset.tag[0] == 15);
  usb_busy = false;
  mt_flush(); assert(submitted == UINT32_MAX-6); onset_done(&onset, submitted, 10);
  mt_flush(); assert(submitted == 15); onset_done(&onset, submitted, 12);
  mt_flush(); assert(submitted == 22 && !usb && onset.completed == 5);
  mt_input(point, 1, 100); point[2]++; mt_input(point, 1, 107);
  onset_done(&onset, 107, 9);
  assert(onset.completed == 2 && onset.delay[1] == 9);
  point[1] = 2; mt_input(point, 1, 114);
  assert(onset.mixed);
  mt_input(NULL, 0, 121);
  gt_factor = 1;
}
// Accumulate more edges than the queue holds. Switch while the old owner
// is still busy. Only a neutral report may reach the newly selected output
// before it sees its own fresh sample. BLE endpoint teardown is separate.
static void stress_handoff(void) {
  uint8_t point[9] = {0, 0, 7, 0, 8};
  subscribed = true;
  for (unsigned i = 0; i < 10000; ++i) {
    turn = i % 4;
    gt_factor = (i & 4) ? 4 : 1;
    sensitivity = i % 3;
    point[1] = i % MT_SLOTS;
    unsigned mask = 1u << point[1];
    mt_input(point, 1, 123);
    assert((slot ? ble : usb) == mask);
    usb_busy = ble_busy = true;
    for (unsigned j = 0; j < 19; ++j) {
      point[2]++;
      mt_input(point, 1, 123);
      if (j % 2) mt_input(NULL, 0, 234);
      assert(pending.count && pending.count <= 8);
    }
    slot = slot ? 0 : 1 + (i / 2) % 4;
    mt_flush();  // stale route, before the panel processes the handoff
    mt_reset(slot);
    assert(pending.count == 1 && !mt_mask(&pending.reports[pending.head]));
    usb_busy = ble_busy = false;
    mt_flush();
    assert(!pending.count && !usb && !usb_lift_due && (!slot || !ble));
    if (slot) {
      mt_input(point, 1, 123);
      resync = true;
      mt_flush(); assert(!ble);
      mt_flush(); assert(ble == mask);
      mt_input(NULL, 0, 234); assert(!ble);
    }
  }
}
#ifdef CONFIG_SHUNIU_PAD_SOFTSTART
static void test_softstart(void) {
  static const int trace[][7] = {{5,9,8,8,3,1,1}, {1,6,10,10,9,3,1}};
  gt_factor = 4;
  for (turn=0; turn<4; ++turn) for (sensitivity=0; sensitivity<3; ++sensitivity)
    for (unsigned r=0; r<2; ++r) for (int dir=-1; dir<=1; dir+=2) {
      uint8_t point[9] = {0, 3, 128, 0, 128};
      mt_reset(0); mt_flush();
      now_us = UINT32_MAX-2012000u;
      mt_input(point, 1, now_us);
      assert(submitted == now_us && !pending.count);
      now_us += 2000000;
      mt_input(point, 1, now_us);
      unsigned before = mids;
      for (int i=0; i<7; ++i) {
        struct mt_contact prev = sent.finger[3];
        now_us += 9600;
        uint32_t t = now_us;
        point[2] += dir * trace[r][i];
        mt_input(point, 1, t);
        if (trace[r][i] >= 4) {
          assert(!submitted && pending.count == 1 && soft.waiting);
          struct mt_contact real = contacts.finger[3];
          assert(sent.finger[3].x == real.x - (real.x-prev.x)/2);
          assert(sent.finger[3].y == real.y - (real.y-prev.y)/2);
          now_us += 3999; mt_flush(); assert(!submitted);
          ++now_us; mt_flush(); now_us = t;
        }
        assert(submitted == t && !pending.count && !memcmp(&sent,&contacts,sizeof sent));
      }
      assert(mids-before == 4 && onset.changes == 7);
      for(int j=0; j<7; j++) assert(onset.step[j] == trace[r][j]);
      now_us += 3000000; point[2] += 8; mt_input(point,1,now_us);
      assert(submitted == now_us && mids-before == 4);
      mt_input(NULL,0,now_us+1); assert(!usb);
    }
  turn = 0; sensitivity = 1;
  uint8_t b[17] = {0, 0, 100, 0, 100, 0,0,0,0, 1, 150, 0, 150};
  for (unsigned i=0; i<7; ++i) {
    mt_reset(0); mt_flush();
    now_us = 10000; mt_input(b,1,now_us);
    unsigned before = mids;
    if (i==0) mt_input(b,2,now_us+2000);
    if (i==1) usb_busy=true;
    b[2] += i==2 ? 18 : 6; now_us += 9600;
    mt_input(b,1,now_us-(i==3 ? 2500 : 0));
    usb_busy=false;
    if (i<4) { assert(mids == before); mt_flush(); }
    else {
      assert(mids == before+1 && soft.waiting);
      if (i==4) { mt_reset(0); mt_flush(); assert(!usb && !soft.waiting); continue; }
      if (i==5) { mt_input(b,2,now_us+1000); assert(usb==3); }
    }
    mt_input(NULL,0,now_us+1500);
    assert(!usb && !pending.count && !soft.waiting);
  }
  gt_factor=1;
  puts("Soft start: two onset traces, holds, reversal of axis, wrap, busy USB, mixed contact and lift passed");
}
#endif
#ifdef CONFIG_SHUNIU_PAD_BURST
static void test_burst(void) {
  // Measured peak-axis magnitudes, replayed along one axis in each orientation.
  const uint8_t traces[][7] = {
    {5,9,8,8,3,1,1}, {1,6,10,10,9,3,1}, {1,4,9,8,8,2,1}, {1,5,9,8,9,3,2},
    {1,5,9,8,8,3,1}, {1,6,10,10,10,4,2}, {1,5,9,9,10,4,2}, {5,9,8,8,3,2,1}
  };
  gt_factor = 4;
  for (turn = 0; turn < 4; ++turn) for (sensitivity = 0; sensitivity < 3; ++sensitivity) {
    int gain = 4 + sensitivity;
    for (unsigned j = 0; j < sizeof traces / sizeof traces[0]; ++j) {
      uint8_t b[9] = {0, 3, 80, 2, 20, 2};
      uint32_t t = UINT32_MAX - 3020000;
      mt_input(b,1,t);
      t += 3000000;
      mt_input(b,1,t);
      for (int i = 0; i < 7; ++i) {
        struct mt_report prev = sent;
        b[2] += traces[j][i]; t += 7000;
        mt_input(b,1,t);
        assert(submitted == t && !pending.count && onset.step[i] == traces[j][i]);
        int d = traces[j][i] * gain;
        if (i < 5 && traces[j][i] >= 4) d = 5 * gain / 2;
        if (turn == 1 || turn == 2) d = -d;
        assert(sent.finger[3].x - prev.finger[3].x == (turn & 1 ? 0 : d));
        assert(sent.finger[3].y - prev.finger[3].y == (turn & 1 ? d : 0));
      }
      struct mt_report prev = sent;
      mt_input(b,1,t += 3000000);
      assert(!memcmp(&prev,&sent,sizeof prev));
      b[2] += 9; mt_input(b,1,t += 7000);
      assert(onset_step(&prev,&sent,8,gain) == 9);
      prev = sent; mt_input(NULL,0,t+7000);
      assert(!usb && sent.finger[3].x == prev.finger[3].x && sent.finger[3].y == prev.finger[3].y);
    }
  }
  turn = 0; sensitivity = 2;
  uint8_t b[17] = {0, 3, 80, 2, 20, 2, 0, 0, 0, 1, 200, 1, 40, 1};
  mt_input(b,1,1); int start = sent.finger[3].x;
  b[2] += 9; mt_input(b,1,7001); assert(sent.finger[3].x == start + 15);
  mt_input(b,2,14001); assert(sent.finger[3].x == start + 15 && sent.finger[1].x == contacts.finger[1].x);
  b[2] += 8; mt_input(b,1,21001); assert(sent.finger[3].x == start + 63);
  mt_input(NULL,0,28001);
  mt_input(b,1,35001); b[2] += 17; mt_input(b,1,42001);
  b[2] += 8; mt_input(b,1,49001); assert(!memcmp(&sent,&contacts,sizeof sent));
  mt_input(NULL,0,56001);
  mt_input(b,1,63001); b[2] += 1; mt_input(b,1,70001);
  b[2] += 9; mt_input(b,1,100001); assert(!memcmp(&sent,&contacts,sizeof sent));
  mt_input(NULL,0,107001);
  mt_input(b,1,114001); b[2] += 9; mt_input(b,1,121001);
  int x = sent.finger[3].x;
  b[2] -= 8; mt_input(b,1,128001); assert(sent.finger[3].x == x - 48);
  b[2] = b[3] = 0; mt_input(b,1,135001); assert(sent.finger[3].x == 0);
  b[2]++; mt_input(b,1,142001); assert(sent.finger[3].x == 6);
  mt_input(NULL,0,149001);
  sensitivity = gt_factor = 1;
  puts("Burst: eight starts x four rotations x three speeds, wrap, hold, lift, second finger, fast stroke, reversal and boundary passed");
}
#endif
#ifdef CONFIG_SHUNIU_PAD_EARLY
static void test_early_motion(void) {
  gt_factor=4; slot=0;
  for (turn=0; turn<4; ++turn) for (sensitivity=0; sensitivity<3; ++sensitivity)
    for (int axis=0; axis<2; ++axis) for (int sign=-1; sign<=1; sign+=2) {
      uint8_t b[17]={0,3,100,2,100,1,0,0,0,1,32,1,32,2};
      mt_input(b,1,1);
      struct mt_report expected=sent;
      mt_input_hint(b,1,200001,true,axis ? 0 : sign*14,axis ? sign*14 : 0);
      b[2+2*axis]+=sign*14;
      assert(mt_frame_scaled(&expected,b,1,turn,sensitivity,4,true));
      assert(!memcmp(&expected,&sent,sizeof sent) && memcmp(&contacts,&sent,sizeof sent));
      b[2+2*axis]-=sign*9; mt_input(b,1,207001);
      assert(!memcmp(&expected,&sent,sizeof sent));
      b[2+2*axis]+=sign*9; mt_input(b,1,214001);
      assert(!memcmp(&contacts,&sent,sizeof sent));
      b[2+2*axis]+=sign; mt_input(b,1,221001);
      assert(!memcmp(&contacts,&sent,sizeof sent));
      mt_input(NULL,0,228001);
      mt_input(b,1,235001); mt_input_hint(b,1,300001,true,sign*12,0);
      struct mt_contact last=sent.finger[3];
      mt_input(b,2,307001);
      assert(!memcmp(&last,&sent.finger[3],sizeof last));
      mt_input(NULL,0,314001);
      assert(sent.finger[3].x==last.x && sent.finger[3].y==last.y);
    }
  turn=0; sensitivity=gt_factor=1;
  puts("Early USB: both axes, signs, rotations, gains, catch-up, second contact and lift OK");
}
#endif
int main(void) {
  check_map();
  test_restart();
  test_origin();
#ifdef CONFIG_SHUNIU_PAD_BURST
  test_burst();
#ifdef CONFIG_SHUNIU_PAD_EARLY
  test_early_motion();
#endif
#endif
#ifdef CONFIG_SHUNIU_PAD_SOFTSTART
  test_softstart();
#endif
  uint8_t centre[9] = {0, 0, 0xc0, 3, 0x20, 2};  // 960,544 at 4x
  gt_factor = 4;
  mt_input(centre, 1, 1);
  assert(contacts.finger[0].x == 5762 && contacts.finger[0].y == 5762);
  mt_input(NULL, 0, 2);
  slot = 1; subscribed = true; mt_reset(slot); mt_flush();
  mt_input(centre, 1, 3);
  assert(contacts.finger[0].x == 1440 && contacts.finger[0].y == 1440);
  mt_input(NULL, 0, 4);
  slot = 0; mt_reset(slot); mt_flush(); gt_factor = 1; subscribed = false;
  struct mt_report r = {0};
  for (unsigned x = 0; x <= MT_MAX; x++) {
    mt_frame(&r, NULL, 0, 0, 0);
    for (unsigned i = 0; i < MT_SLOTS; i++) {
      r.finger[i].flags = (x >> i) & 1;
      r.finger[i].x = x;
      r.finger[i].y = MT_MAX - x;
    }
    check(&r);
  }
  uint8_t point[9] = {0, 3, 7, 0, 8};
  mt_input(point, 1, 123); assert(usb == 8 && submitted == 123);
  usb_busy = true;
  for (int i = 0; i < 200; ++i) {
    point[2] = i;
    mt_input(point, 1, 500 + i);
  }
  mt_input(NULL, 0, 700);
  mt_input(point, 1, 701);
  assert(pending.count == 3);
  usb_busy = false;
  mt_flush(); assert(usb == 8 && submitted == 699);
  mt_flush(); assert(!usb && submitted == 700);
  mt_flush(); assert(usb == 8 && submitted == 701);
  usb_busy = true; slot = 2; subscribed = true;
  mt_reset(slot); mt_flush(); assert(usb_lift_due && !ble);
  ble_busy = true; mt_input(point, 1, 123); mt_input(NULL, 0, 234);
  assert(pending.count == 2 && !ble);
  usb_busy = ble_busy = false; mt_flush(); assert(!usb && ble == 8);
  mt_flush(); assert(!ble && !pending.count);
  mt_input(point, 1, 123); resync = true;
  mt_flush(); assert(!ble); mt_flush(); assert(ble == 8);
  mt_input(NULL, 0, 234); ble = 8; resync = true; mt_flush(); assert(!ble);
  ble_busy = true; mt_input(point, 1, 123); slot = 3; ble_busy = false;
  mt_flush(); assert(!ble); mt_reset(slot); mt_flush(); assert(!ble && !pending.count);
  subscribed = false; mt_input(point, 1, 123); assert(!ble && !usb);
  slot = 0; mt_reset(0); mt_flush(); assert(!usb && !pending.count);
  stress_handoff();
  puts("Bluetooth HID map, 18-byte contacts, lifts and transport handoff passed");
}
