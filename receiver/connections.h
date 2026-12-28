#pragma once
#include <stdbool.h>
#include <stdint.h>

enum { CONNECTIONS_MENU = 19, HOST_SLOTS = 4, HOST_WINDOW_MS = 60000 };
enum { BADGE_TAP = 9, BADGE_HOLD = 10, DOUBLE_MS = 260, HOLD_MS = 750 };
enum host_phase {
  HOST_IDLE, HOST_SEARCH, HOST_SECURING, HOST_PIN, HOST_VERIFY, HOST_READY,
  HOST_FAILED, HOST_CLOSING
};
// No host addresses or pairing digits in display state. Slot numbers are 1-based.
struct host_view {
  enum host_phase phase;
  unsigned slot, saved, seconds;
  bool mouse, digitizer;
};
static inline bool host_pending(enum host_phase phase) {
  return phase >= HOST_SEARCH && phase <= HOST_VERIFY;
}
static inline bool host_in_time(uint32_t now, uint32_t started) {
  return now - started < HOST_WINDOW_MS;
}
static inline bool host_can_pair(enum host_phase phase, bool vacant, bool same_peer) {
  return phase == HOST_SECURING && vacant && same_peer;
}
static inline bool host_can_route(bool authenticated, bool bonded, bool selected,
                                  bool subscribed) {
  return authenticated && bonded && selected && subscribed;
}
struct host_view host_status(void);
void host_start(unsigned slot);
void host_stop(void);
void host_submit(unsigned digits);
void host_output(bool wireless);
void host_tick(bool visible);
unsigned host_output_slot(void);
bool host_mouse_ready(void);
bool host_pad_ready(void);
// Panel-owned slot preferences. A missing setting prefers native contacts.
extern uint8_t bt_mouse_slots;
static inline bool pad_prefers_native(bool usb_native, unsigned slot) {
  return slot ? !(bt_mouse_slots & (1u << (slot - 1))) : usb_native;
}
enum pad_route { USB_NATIVE, USB_MOUSE, BT_NATIVE, BT_MOUSE, BT_KEYS_ONLY };
static inline enum pad_route pad_route(bool usb_native) {
  unsigned slot = host_output_slot();
  if (!slot) return usb_native ? USB_NATIVE : USB_MOUSE;
  if (pad_prefers_native(usb_native, slot) && host_pad_ready()) return BT_NATIVE;
  return host_mouse_ready() ? BT_MOUSE : BT_KEYS_ONLY;
}
