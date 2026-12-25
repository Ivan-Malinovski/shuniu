#include <assert.h>
#include <stdint.h>
#include <string.h>
#include "receiver/orientation.h"
#define MT_SLOTS 5
#define MINT 7
static int turn, content_dx;
static uint8_t pixels[480*136], original[sizeof pixels];
static uint16_t palette[16];
static void box(int x,int y,int w,int h,int color) {
  native_rect(turn,&x,&y,&w,&h);
  for(int j=y;j<y+h;j++) for(int i=x;i<x+w;i++) {
    assert(i>=0 && i<480 && j>=0 && j<272);
    uint8_t *p = pixels+j*240+i/2;
    int shift = (i&1)*4;
    *p = (*p & ~(15<<shift)) | (color<<shift);
  }
}
#include "receiver/pad_marks.inc"
int main(void) {
  for(int i=0;i<16;i++) palette[i]=i;
  for(unsigned i=0;i<sizeof pixels;i++) pixels[i]=original[i]=i*23;
  for(turn=0;turn<4;turn++) {
    for(int i=0;i<330;i++) pad_stroke(60+i%11,80+i%3);
    assert(memcmp(pixels,original,sizeof pixels));
    restore_marks();
    assert(!memcmp(pixels,original,sizeof pixels));
  }
}
