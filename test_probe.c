#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "receiver/pad_probe.h"
#include "receiver/connections.h"
static unsigned output;
unsigned host_output_slot(void) { return output; }
uint8_t bt_mouse_slots;
bool host_pad_ready(void) { return false; }
bool host_mouse_ready(void) { return true; }
#include "receiver/gt_precision.h"
static struct pad_probe probe;
static bool native_pad = true, tray, tall;
static uint32_t now;
static char lines[13][32];
static unsigned count;
#define PANEL_W (tall ? 272 : 480)
#define CONTENT_END (tall ? (tray ? 342 : 480) : (tray ? 197 : 272))
#define MIN(a,b) ((a)<(b)?(a):(b))
#define snprintk snprintf
#define k_uptime_get_32() now
enum { TILE, MINT, INK, AMBER, DIM };
static void box(int x, int y, int w, int h, int color) {
  assert(x >= 9 && x+w <= PANEL_W-9 && y >= 60 && y+h <= CONTENT_END-37);
  assert(color == TILE);
  count = 0;
}
static void text(int x, int y, const char *s, int scale, int color) {
  assert(count < 13 && strlen(s) <= 31 && (scale == 1 || scale == 2) && color != TILE);
  assert(x >= 9 && x+(int)strlen(s)*6*scale <= PANEL_W-9 && y >= 60 && y+7*scale <= CONTENT_END-37);
  strcpy(lines[count++], s);
}
#include "receiver/pad_probe.inc"
static void sample(int x, int y, unsigned id, uint32_t t) {
  uint8_t raw[9] = {129, id, x, x>>8, y, y>>8}, ui[9];
  memcpy(ui, raw, sizeof ui);
  assert(gt_pixels(ui, 1, 4));
  probe_sample(&probe, raw, 1, now = t);
}
int main(void) {
  for (int layout=0; layout<4; layout++) {
    tray = layout & 1; tall = layout & 2;
    probe = (struct pad_probe){0};
    now = UINT32_MAX-10;
    probe_draw();
    sample(400, 800, 0, now);
    sample(400, 800, 0, now+7);
    sample(401, 800, 0, now+7); // same display pixel, across uptime wrap
    sample(467, 751, 0, now+7);
    assert(!probe_due());
    now += 80;
    assert(probe_due()); probe_draw();
    assert(!strcmp(lines[0], "RAW 467 751 N4"));
    assert(!strcmp(lines[1], "DELTA 67 -49"));
    assert(!strcmp(lines[2], "FIRST 1 0"));
    assert(!strcmp(lines[3], "AT 14MS N3"));
    probe_sample(&probe, NULL, 0, ++now);
    assert(probe_due()); probe_draw();
    assert(count == 8 && !strcmp(lines[1], "1 0") && !strcmp(lines[3], "67 -49"));
    assert(!strcmp(lines[6], "     3     14     1     0"));
    assert(!strcmp(lines[7], "     4     21    66   -49"));
    sample(400, 800, 1, ++now);
    for (int j = 0; j < 20; j++) sample(400, 800, 1, ++now);
    for (int j = 1; j <= 40; j++) sample(400-j, 800+j, 1, ++now);
    probe_sample(&probe, NULL, 0, ++now); probe_draw();
    assert(probe.changes == 7 && count == 13 && probe.steps[0].sample == 22);
    assert(probe.steps[6].dx == -1 && probe.steps[6].dy == 1);
    assert(!strcmp(lines[3], "-40 40"));
    sample(400, 800, 1, ++now);
    probe_sample(&probe, NULL, 0, ++now); probe_draw();
    assert(!strcmp(lines[2], "NO RAW CHANGE"));
    sample(400, 800, 1, ++now);
    sample(410, 802, 2, ++now);
    assert(probe.mixed && !probe.first_sample);
    probe_sample(&probe, NULL, 0, ++now);
    probe_sample(&probe, NULL, 2, ++now);
    sample(410, 802, 2, ++now);
    assert(probe.mixed && !probe.samples);
    probe_sample(&probe, NULL, 0, ++now);
    sample(1919, 1087, 0, ++now);
    probe.samples = 100000; probe_draw();
    sample(0, 0, 0, now+1000000); probe_draw();
    assert(!strcmp(lines[2], "FIRST -1919 -1087"));
    native_pad = false; probe.dirty = true; now += 101;
    assert(!probe_due()); native_pad = true;
    output = 1; assert(!probe_due());
    output = 0; assert(probe_due());
  }
  puts("First-motion probe tests passed");
}
