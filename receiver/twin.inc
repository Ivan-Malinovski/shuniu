// SPDX-License-Identifier: MIT
// The display thread is the sole requester. The secondary core owns no
// devices and never calls Zephyr. The bootloader and partitions are unchanged.
#include <esp_cpu.h>
#include <soc.h>
#include <soc/system_reg.h>
#include "twin.h"
struct twin_link twin;
volatile uint32_t twin_fault;
_Alignas(16) uint8_t twin_stack[TWIN_STACK];
BUILD_ASSERT(TWIN_STACK == 2560); // twin_entry.S
extern void twin_entry(void);
static atomic_t twin_status, twin_ui, twin_3d;
enum { TWIN_COLD, TWIN_READY, TWIN_BUSY_CORE, TWIN_BOOT_TIMEOUT, TWIN_TRAP,
       TWIN_TIMEOUT, TWIN_BAD_BATCH, TWIN_STACK_ERROR, TWIN_ABORT };
static unsigned twin_seq;
static void twin_park(void) {
  // S3 clock gating alone does not stop CPU1 (see Zephyr's esp_errata).
  REG_SET_BIT(SYSTEM_CORE_1_CONTROL_0_REG, SYSTEM_CONTROL_CORE_1_RUNSTALL);
}
static bool twin_stop(unsigned reason) {
  twin_park();
  atomic_set(&twin_status, reason); // sticky; never reset-loop an unhealthy worker
  return false;
}
static bool twin_online(void) {
  if (supply.portable) return false;
  int status = atomic_get(&twin_status);
  if (status) return status == TWIN_READY;
  if (REG_GET_BIT(SYSTEM_CORE_1_CONTROL_0_REG, SYSTEM_CONTROL_CORE_1_CLKGATE_EN) ||
      !REG_GET_BIT(SYSTEM_CORE_1_CONTROL_0_REG, SYSTEM_CONTROL_CORE_1_RUNSTALL)) {
    atomic_set(&twin_status, TWIN_BUSY_CORE);
    return false;
  }
  memset(twin_stack, 0x5a, sizeof twin_stack);
  // Same ROM startup as esp32s3-mp.c, but the entry and private vectors are
  // linked into the main IRAM image. Do not initialize any shared BSS twice.
  for (int i = 0; i < ETS_MAX_INTR_SOURCE; i++)
    esp_rom_intr_matrix_set(1, i, ETS_INVALID_INUM);
  esp_cpu_unstall(1);
  REG_SET_BIT(SYSTEM_CORE_1_CONTROL_0_REG, SYSTEM_CONTROL_CORE_1_CLKGATE_EN);
  REG_CLR_BIT(SYSTEM_CORE_1_CONTROL_0_REG, SYSTEM_CONTROL_CORE_1_RUNSTALL);
  REG_SET_BIT(SYSTEM_CORE_1_CONTROL_0_REG, SYSTEM_CONTROL_CORE_1_RESETTING);
  REG_CLR_BIT(SYSTEM_CORE_1_CONTROL_0_REG, SYSTEM_CONTROL_CORE_1_RESETTING);
  esp_rom_ets_set_appcpu_boot_addr((void *)twin_entry);
  esp_cpu_reset(1);
  uint32_t start = k_uptime_get_32();
  while (!atomic_load_explicit(&twin.ready, memory_order_acquire)) {
    if (twin_fault || k_uptime_get_32() - start > 20) {
      esp_rom_ets_set_appcpu_boot_addr(NULL);
      return twin_stop(twin_fault ? TWIN_TRAP : TWIN_BOOT_TIMEOUT);
    }
    k_sleep(K_MSEC(1));
  }
  esp_rom_ets_set_appcpu_boot_addr(NULL);
  atomic_set(&twin_status, TWIN_READY);
  return true;
}
static void twin_submit(unsigned width, unsigned height) {
  twin.width = width;
  twin.height = height;
  atomic_store_explicit(&twin.read, 0, memory_order_relaxed);
  atomic_store_explicit(&twin.write, 0, memory_order_relaxed);
  if (!++twin_seq) ++twin_seq;
  atomic_store_explicit(&twin.request, twin_seq, memory_order_release);
  REG_CLR_BIT(SYSTEM_CORE_1_CONTROL_0_REG, SYSTEM_CONTROL_CORE_1_RUNSTALL);
}
static bool twin_wait(unsigned index, bool finish) {
  uint32_t start = k_cycle_get_32();
  while (finish ? atomic_load_explicit(&twin.done, memory_order_acquire) != twin_seq :
                  atomic_load_explicit(&twin.write, memory_order_acquire) == index) {
    if (twin_fault) return twin_stop(TWIN_TRAP);
    if (k_cycle_get_32() - start > k_ms_to_cyc_ceil32(8)) return twin_stop(TWIN_TIMEOUT);
  }
  return true;
}
static bool twin_finish(bool geometry) {
  if (!twin_wait(0, true)) return false;
  twin_park();
  if (twin_fault) return twin_stop(TWIN_TRAP);
  for (unsigned i = 0; i < 32; ++i)
    if (twin_stack[i] != 0x5a) return twin_stop(TWIN_STACK_ERROR);
  atomic_inc(geometry ? &twin_3d : &twin_ui);
  return true;
}
static bool twin_start_ui(int x, int y, int w, int h) {
  if (!twin_online()) return false;
  twin.canvas = pixels + y * 240 + x / 2;
  twin.palette = pair_words;
  twin_submit(w / 2, h);
  return true;
}
static bool twin_copy(void *destination, unsigned bytes) {
  uint8_t *dest = destination;
  for (unsigned i = 0; bytes; ++i) {
    if (!twin_wait(i, false)) return false;
    unsigned n = MIN(bytes, sizeof twin.line[0]);
    memcpy(dest, twin.line[i % TWIN_LINES], n);
    dest += n;
    bytes -= n;
    atomic_store_explicit(&twin.read, i+1, memory_order_release);
  }
  return twin_finish(false);
}
static bool twin_preview(uint16_t *dest) {
  return twin_start_ui(0, 0, 480, 272) && twin_copy(dest, FRAME_PIXELS * 2);
}
static bool twin_slots(uint8_t *dest, int first, int end) {
  if (end - first < 8 || !twin_online()) return false;
  twin.canvas = pixels;
  twin.angle = turn;
  twin.first = first;
  twin.palette = NULL; // native canvas → logical indices, no palette mapping
  twin_submit(PANEL_W / 2, end - first);
  return twin_copy(dest + first * PANEL_W, (end - first) * PANEL_W);
}
static bool twin_draw(struct orbit_scene *s, struct twin_pose pose, uint16_t bg) {
  if (!twin_online()) return false;
  twin.pose = pose;
  twin_submit(0, 0);
  s->triangles = s->shaded = 0;
  orbit_clear(s, bg);
  for (unsigned index = 0; index < 256; ++index) {
    bool last;
    if (!twin_wait(index, false)) return false;
    if (!twin_consume(s, index, &last)) return twin_stop(TWIN_BAD_BATCH);
    if (last) return twin_finish(true);
  }
  return twin_stop(TWIN_BAD_BATCH);
}
