#include "receiver/multitouch.h"
#include <assert.h>
#include "receiver/gt_precision.h"
#include <stddef.h>
// Exhaust every raw axis position, including the former 80% centre plateau.
static void check_usb_steps(void) {
  struct mt_report r = {0};
  assert(MT_USB_MAX == 11520 && MT_MM10 == 1152);
  for (int scale = 1; scale <= 4; scale += 3)
    for (int rot = 0; rot < 4; rot++) for (int speed = 0; speed < 3; speed++)
      for (int axis = 0; axis < 2; axis++) {
        int end = (axis ? 272 : 480) * scale;
        int step = (4 + speed) * (scale == 4 ? 1 : 4);
        if (axis ? rot >= 2 : rot == 1 || rot == 2) step = -step;
        int first = 0, last = 0;
        for (int v = 0; v <= end; ++v) {
          uint8_t raw[9] = {0};
          raw[2+2*axis] = v; raw[3+2*axis] = v >> 8;
          bool ok = mt_frame_scaled(&r, raw, 1, rot, speed, scale, true);
          assert(ok == (v < end));
          if (!ok) break;
          int pos = (axis ^ (rot & 1)) ? r.finger[0].y : r.finger[0].x;
          assert(pos <= MT_USB_MAX);
          if (v) assert(pos - last == step);
          else first = pos;
          last = pos;
        }
        assert(first + last == MT_USB_MAX || first + last == MT_USB_MAX - 1);
      }
}
int main(void) {
  check_usb_steps();
  struct mt_report r = {0};
  uint8_t cfg[186] = {65, 128, 7, 64, 4};
  assert(gt_scale(cfg) == 0);
  cfg[184] = (uint8_t)(0 - 65 - 128 - 7 - 64 - 4);
  assert(gt_scale(cfg) == 4);
  cfg[185] = 1;
  assert(gt_scale(cfg) == 0);
  for (int rot=0;rot<4;rot++) for (int speed=0;speed<3;speed++) {
    for (int axis=0;axis<2;axis++) {
      int width = axis ? 272 : 480, last = -1;
      for (int v=0;v<width*4;v++) {
        uint8_t raw[9] = {0};
        int off=axis?4:2;
        raw[off]=v;raw[off+1]=v>>8;
        assert(mt_frame_scaled(&r,raw,1,rot,speed,4,false));
        int value=(axis^(rot&1)) ? r.finger[0].y : r.finger[0].x;
        int neg=axis ? rot>=2 : rot==1 || rot==2;
        if (v==0 || v==width*4-1)
          assert(value==mt_axis((!!v ^ neg)?width-1:0,width,speed));
        if (v) {
          int step=neg?last-value:value-last;
          assert(step>=0 && step<=2 && (speed==0 || step>0));
        }
        last=value;
        assert(gt_pixels(raw,1,4) && raw[off]+256*raw[off+1]==v/4);
      }
    }
  }
  uint8_t invalid[9]={0,0,128,7};
  assert(!gt_pixels(invalid,1,4) && !mt_frame_scaled(&r,invalid,1,0,1,4,false));
  uint8_t b[41] = {0, 4, 223, 1, 15, 1, 0, 0, 0, 2, 12, 0, 66};
  assert(mt_frame(&r, b, 2, 0, 1));
  assert(r.finger[4].x == mt_axis(479, 480, 1) && r.finger[4].flags &&
         r.finger[2].y == mt_axis(66, 272, 1));
  assert(mt_frame(&r, b + 8, 1, 0, 1));
  assert(!r.finger[4].flags && r.finger[4].x == mt_axis(479, 480, 1) &&
         r.finger[2].flags);
  for (int speed = 0; speed < 3; speed++) {
    for (int rot = 0; rot < 4; rot++) {
      uint8_t point[9] = {0, 0, 100, 0, 100};
      assert(mt_frame(&r, point, 1, rot, speed));
      int x = r.finger[0].x, y = r.finger[0].y;
      // A single sensor step and its reversal must survive without hysteresis.
      point[2]++;
      assert(mt_frame(&r, point, 1, rot, speed));
      int step = rot < 2 ? 4 + speed : -(4 + speed);
      assert(r.finger[0].x - x == (rot & 1 ? 0 : step));
      assert(r.finger[0].y - y == (rot & 1 ? -step : 0));
      point[2]--;
      assert(mt_frame(&r, point, 1, rot, speed));
      assert(r.finger[0].x == x && r.finger[0].y == y);
      point[2] += 20;
      point[4] += 20;
      assert(mt_frame(&r, point, 1, rot, speed));
      int delta = 20 * (4 + speed);
      assert(r.finger[0].x - x == (rot < 2 ? delta : -delta));
      assert(r.finger[0].y - y == (rot == 0 || rot == 3 ? delta : -delta));
      for (int corner = 0; corner < 4; corner++) {
        point[2] = (corner & 1) ? 223 : 0;
        point[3] = corner & 1;
        point[4] = (corner & 2) ? 15 : 0;
        point[5] = corner >> 1;
        assert(mt_frame(&r, point, 1, rot, speed));
        assert(r.finger[0].x <= MT_MAX && r.finger[0].y <= MT_MAX);
      }
    }
  }
  assert(mt_frame(&r, NULL, 0, 0, 1));
  for (int i = 0; i < 5; i++)
    assert(!r.finger[i].flags);
  assert(!mt_frame(&r, b, 6, 0, 1));
  b[1] = 2;
  assert(!mt_frame(&r, b, 2, 0, 1));
  for (int i = 0; i < 5; i++)
    b[1 + 8 * i] = 4 - i;
  assert(mt_frame(&r, b, 5, 0, 1));
  for (int i = 0; i < 5; i++)
    assert(r.finger[i].flags && r.finger[i].id == i);
  struct mt_queue q = {0};
  struct mt_report down = {0}, up = {0};
  assert(mt_frame(&down, b, 1, 0, 1) && mt_frame(&up, NULL, 0, 0, 1));
  mt_push(&q, down);
  mt_push(&q, down);
  mt_push(&q, up);
  mt_push(&q, down);
  assert(q.count == 3 && !mt_mask(&q.reports[1]) && mt_mask(&q.reports[2]));
  for (int i = 0; i < 3; i++) { mt_push(&q, up); mt_push(&q, down); }
  assert(q.count == 2 && !mt_mask(&q.reports[0]) && mt_mask(&q.reports[1]));
  // Resume must never replay a suspended tap, including wrapped queues.
  for (int i = 0; i < 10000; ++i) {
    q.head = i % 8; q.count = 0;
    mt_push(&q, down); mt_push(&q, up); mt_push(&q, down);
    struct mt_report active = down;
    mt_neutral(&q, &active);
    assert(!mt_mask(&active) && !q.head && q.count == 1 && !mt_mask(q.reports));
    mt_push(&q, down);
    assert(q.count == 2 && mt_mask(q.reports + 1));
  }
}
