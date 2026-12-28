// SPDX-License-Identifier: MIT
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <threads.h>
#include "receiver/twin.h"
#include "receiver/orientation.h"
struct twin_link twin;
void twin_worker(void);
static int run(void *unused) {
  (void)unused;
  twin_worker();
  return 0;
}
static uint16_t rgb[2][192*480], depth[2][192*192];
int main(void) {
  thrd_t worker;
  assert(!thrd_create(&worker, run, NULL));
  unsigned batches = 0;
  while (!atomic_load(&twin.ready)) thrd_yield();
  for (unsigned seq = 1; seq <= 512; ++seq) {
    int n = (int[]){120,160,192}[seq%3];
    struct twin_pose p = {(int)seq*37%1024-52, (int)seq*53%1024, n,
                          seq%13, (seq*3)%13, seq&1, !(seq%7)};
    struct orbit_scene a = {.size=n,.stride=seq%2?272:480,.pixels=rgb[0],.depth=depth[0]}, b=a;
    b.pixels=rgb[1]; b.depth=depth[1];
    unsigned index = 0;
    atomic_store(&twin.write,0);
    atomic_store(&twin.read,0);
    twin.pose=p;
    atomic_store_explicit(&twin.request,seq,memory_order_release);
    orbit_render(&a,p.yaw,46,p.phase,p.left,p.right,p.silver,p.blink,seq);
    // Rendering a reference first intentionally allows the worker to fill the queue.
    orbit_clear(&b,seq);
    bool last=false;
    while(!last) {
      if(atomic_load_explicit(&twin.write,memory_order_acquire)==index) {thrd_yield();continue;}
      assert(twin_consume(&b,index++,&last));
    }
    while(atomic_load_explicit(&twin.done,memory_order_acquire)!=seq) thrd_yield();
    assert(index==atomic_load(&twin.write));
    batches += index;
    assert(a.triangles==b.triangles && a.shaded==b.shaded);
    assert(!memcmp(rgb[0],rgb[1],sizeof rgb[0]));
    assert(!memcmp(depth[0],depth[1],sizeof depth[0]));
  }
  static uint8_t canvas[240*272];
  static uint32_t lut[256];
  for(unsigned i=0;i<sizeof canvas;i++) canvas[i]=i*79u;
  for(unsigned i=0;i<256;i++) lut[i]=i*0x1020304u;
  for(unsigned seq=513;seq<=640;seq++) {
    unsigned w=(unsigned[]){240,216,240,216}[seq%4], h=(seq%4==2?224:272);
    twin.canvas=canvas+(seq%4==2?48*240:seq%4==1?24:0);
    twin.palette=lut; twin.width=w; twin.height=h;
    atomic_store(&twin.write,0); atomic_store(&twin.read,0);
    atomic_store(&twin.request,seq);
    for(unsigned i=0;i<w*h;i+=TWIN_WORDS) {
      unsigned k=i/TWIN_WORDS;
      while(atomic_load(&twin.write)==k) thrd_yield();
      for(unsigned j=i;j<i+TWIN_WORDS && j<w*h;j++)
        assert(twin.line[k%TWIN_LINES][j-i]==lut[twin.canvas[j/w*240+j%w]]);
      atomic_store(&twin.read,k+1);
    }
    while(atomic_load(&twin.done)!=seq) thrd_yield();
  }
  puts("Twin: 128 full or cropped UI surfaces matched, including partial bursts");
  unsigned seq = 640;
  for (unsigned turn=0; turn<4; ++turn) {
    unsigned width=turn&1?272:480, height=turn&1?480:272;
    for (unsigned h=8; h<=height; h++) {
      twin.canvas=canvas; twin.angle=turn; twin.first=height-h;
      twin.palette=NULL; twin.width=width/2; twin.height=h;
      atomic_store(&twin.write,0); atomic_store(&twin.read,0);
      atomic_store(&twin.request,++seq);
      for (unsigned i=0; i<h*width; i+=TWIN_WORDS*4) {
        unsigned k=i/(TWIN_WORDS*4);
        while (atomic_load(&twin.write)==k) thrd_yield();
        const uint8_t *v=(const uint8_t *)twin.line[k%TWIN_LINES];
        for (unsigned j=i; j<i+TWIN_WORDS*4 && j<h*width; ++j) {
          int x=j%width, y=height-h+j/width, a=1, b=1;
          native_rect(turn,&x,&y,&a,&b);
          assert(v[j-i]==((canvas[y*240+x/2]>>((x&1)*4))&15));
        }
        atomic_store(&twin.read,k+1);
      }
      while(atomic_load(&twin.done)!=seq) thrd_yield();
    }
  }
  printf("Twin: %u rotated canvas bands matched\n",seq-640);
  atomic_store(&twin.request,0);
  int result;
  assert(!thrd_join(worker,&result) && !result);
  printf("Twin: 512 pixel/depth matches across %u batches\n",batches);
}
