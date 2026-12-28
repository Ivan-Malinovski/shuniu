// SPDX-License-Identifier: MIT
// Offline ownership experiment, NOT an ESP32-S3 boot image. One producer,
// one renderer. Only the producer can submit, consume or discard a result.
// A real AMP port additionally needs coherent memory and cache quiescence.
#include "../receiver/orbit.h"
#include <stdatomic.h>

enum state { IDLE, REQUEST, COMPLETE, STOP };
struct pose {
  uint32_t generation;
  uint16_t size, yaw, phase, bg;
  uint8_t left, right, silver, blink;
};
struct mailbox {
  atomic_uint state;
  struct pose pose;
  unsigned triangles;
};
struct buffers {
  uint16_t rgb[ORBIT_SIZE * ORBIT_SIZE], depth[ORBIT_SIZE * ORBIT_SIZE];
};
static unsigned render(struct pose p, struct buffers *b) {
  struct orbit_scene scene = {.pixels = b->rgb, .depth = b->depth,
                              .size = p.size, .stride = p.size};
  orbit_render(&scene, p.yaw, 46, p.phase, p.left, p.right, p.silver, p.blink, p.bg);
  return scene.triangles;
}
// One non-blocking poll, to be called on a worker notification. The pixel
// buffer belongs to the worker only from REQUEST to publication of COMPLETE.
bool orbit_worker_poll(struct mailbox *m, struct buffers *b) {
  unsigned state = atomic_load_explicit(&m->state, memory_order_acquire);
  if (state == REQUEST) {
    struct pose p = m->pose;
    bool valid = p.size >= 64 && p.size <= ORBIT_SIZE && p.left <= 12 && p.right <= 12;
    m->triangles = valid ? render(p, b) : 0;
    atomic_store_explicit(&m->state, COMPLETE, memory_order_release);
  }
  return state != STOP;
}

#ifndef ORBIT_OBJECT_ONLY
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <threads.h>

static struct mailbox box;
static struct buffers shared, reference;
static int worker(void *unused) {
  (void)unused;
  while (orbit_worker_poll(&box, &shared)) thrd_yield();
  return 0;
}
static bool submit(struct pose p) {
  if (atomic_load_explicit(&box.state, memory_order_acquire) != IDLE) return false;
  box.pose = p;
  atomic_store_explicit(&box.state, REQUEST, memory_order_release);
  return true;
}
static bool consume(uint32_t generation, unsigned triangles, unsigned *accepted) {
  if (atomic_load_explicit(&box.state, memory_order_acquire) != COMPLETE) return false;
  assert(box.triangles == triangles);
  if (generation == box.pose.generation && triangles) {
    size_t bytes = box.pose.size * box.pose.size * sizeof(uint16_t);
    assert(!memcmp(reference.rgb, shared.rgb, bytes));
    ++*accepted;
  }
  atomic_store_explicit(&box.state, IDLE, memory_order_release);
  return true;
}
int main(void) {
  thrd_t thread;
  if (thrd_create(&thread, worker, NULL) != thrd_success) return 1;
  unsigned accepted = 0, stale = 0;
  for (unsigned i = 0; i < 2048; ++i) {
    struct pose p = {.generation = UINT32_MAX - 100 + i, .size = (int[]){120,160,192}[i%3],
                     .yaw = i * 17 % 1024, .phase = i * 13 % 1024, .bg = i * 31,
                     .left = i % 13, .right = i * 7 % 13, .silver = i % 2, .blink = !(i%32)};
    if (!submit(p)) return 1;
    // While the model is rendering, a new input event must not overwrite
    // its pose. The panel retains the latest desired pose for the next job.
    if (submit((struct pose){0})) return 1;
    unsigned n = render(p, &reference);
    if (!(i % 8)) { ++p.generation; ++stale; } // navigation or rotation
    while (!consume(p.generation, n, &accepted)) thrd_yield();
  }
  for (int i = 0; i < 3; ++i) {
    struct pose invalid[] = {{.size=193}, {.size=63}, {.size=192, .right=13}};
    if (!submit(invalid[i])) return 1;
    while (!consume(0, 0, &accepted)) thrd_yield();
  }
  atomic_store_explicit(&box.state, STOP, memory_order_release);
  if (thrd_join(thread, NULL) != thrd_success) return 1;
  assert(accepted == 1792 && stale == 256);
  printf("Orbit worker: %u exact, %u stale dropped; mailbox %zu B, surfaces %zu B\n",
         accepted, stale, sizeof box, sizeof shared);
}
#endif
