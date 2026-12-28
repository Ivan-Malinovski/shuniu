#pragma once
#include <stdbool.h>
#include <stdint.h>

// Only mode is persistent. Detect USB data, not the current keyboard route:
// a phone can be selected while a computer still powers the receiver.
enum receiver_mode { RX_AUTO, RX_DESKTOP, RX_PORTABLE };
enum { RX_USB_GRACE_MS = 5000, RX_DIM_MS = 15000, RX_OFF_MS = 60000 };
struct receiver_power {
  uint8_t mode;
  bool missing, portable;
  uint32_t missing_since;
};
static inline bool receiver_power_update(struct receiver_power *p, bool usb, uint32_t now) {
  bool missing = !usb;
  bool changed = p->missing != missing;
  if (missing && !p->missing) p->missing_since = now;
  p->missing = missing;
  bool active = p->mode == RX_PORTABLE ||
      (p->mode == RX_AUTO && !usb && (p->portable || now - p->missing_since >= RX_USB_GRACE_MS));
  changed = changed || (active != p->portable);
  p->portable = active;
  return changed;
}
// Only the fully blank panel waits longer. A missing IRQ keeps polling at
// the old cadence; a timer deadline always wins over the watchdog.
static inline unsigned standby_ms(bool irq, int64_t deadline, int64_t now) {
  unsigned limit = irq ? 200 : 16;
  if (!deadline || deadline - now >= limit) return limit;
  return deadline <= now ? 1 : (unsigned)(deadline - now);
}
static inline int receiver_light(bool portable, int pct, uint32_t idle) {
  int limit = idle >= RX_DIM_MS ? 8 : 35;
  return portable && pct > limit ? limit : pct;
}
static inline uint32_t receiver_timeout(bool portable, uint32_t desktop_ms) {
  return portable ? RX_OFF_MS : desktop_ms;
}
