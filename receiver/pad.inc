#include "ble_pad.h"
#include "pad.h"
uint8_t bt_mouse_slots;
static int load_bt_pad(const char *key, size_t len, settings_read_cb read,
                       void *arg, void *unused) {
  uint8_t value;
  if ((!key || !*key) && len == 1 && read(arg, &value, 1) == 1 && value < (1u << HOST_SLOTS))
    bt_mouse_slots = value;
  return 0;
}
static bool native_pad = true, mt_active;
static struct mt_queue pending;
static struct mt_report contacts;
static uint8_t sensitivity = 1;
static int load_pad(const char *key, size_t len, settings_read_cb read,
                    void *arg, void *unused) {
  uint8_t value;
  if ((!key || !*key) && len == 1 && read(arg, &value, 1) == 1 && value < 6) {
    native_pad = value < 3;
    sensitivity = value % 3;
  }
  return 0;
}
static struct {
  int x, y;
} marks[MT_SLOTS];
static unsigned mark_count;
static bool marks_changed;
static void mark_fingers(const uint8_t *b, unsigned n) {
  if (n > MT_SLOTS)
    n = 0;
  marks_changed |= mark_count != n;
  mark_count = n;
  for (unsigned j = 0; j < n; j++) {
    int x = b[2 + j * 8] + 256 * b[3 + j * 8],
        y = b[4 + j * 8] + 256 * b[5 + j * 8];
    logical_point(turn, &x, &y);
    marks_changed |= marks[j].x != x || marks[j].y != y;
    marks[j].x = x;
    marks[j].y = y;
  }
}
#include "mt_delivery.inc"
static void mt_packet(const uint8_t *raw, unsigned n, struct touch_info info) {
#ifdef CONFIG_SHUNIU_PAD_EARLY
  if (info.hint) {
    mt_input_hint(raw, n, info.cycles, true, info.early_x, info.early_y);
    return;
  }
#endif
  mt_input(raw, n, info.cycles);
}
#include <zmk/hid.h>
#include <zmk/endpoints.h>
static struct pad_state pad;
static bool tracking, release_pending;
static unsigned buttons;
static uint32_t pad_seen;
static void pointer_report(struct pad_event e) {
  if (buttons == e.button && !e.dx && !e.dy && !e.sx && !e.sy)
    return;
  zmk_hid_mouse_buttons_release(buttons);
  zmk_hid_mouse_buttons_press(e.button);
  zmk_hid_mouse_movement_set(e.dx, e.dy);
  zmk_hid_mouse_scroll_set(e.sx, e.sy);
  int rc = zmk_endpoints_send_mouse_report();
  zmk_hid_mouse_movement_set(0, 0);
  zmk_hid_mouse_scroll_set(0, 0);
  if (!rc) {
    buttons = e.button;
  } else {
    zmk_hid_mouse_buttons_release(e.button);
    zmk_hid_mouse_buttons_press(buttons);
  }
  release_pending = rc && !e.button && buttons;
}
#ifdef CONFIG_SHUNIU_PAD_PROBE
#include "pad_probe.h"
static struct pad_probe probe;
#endif
static void stop_pad(void) {
#ifdef CONFIG_SHUNIU_PAD_PROBE
  probe = (struct pad_probe){0};
#endif
  mark_fingers(NULL, 0);
  if (mt_active)
    mt_input(NULL, 0, 0);
  pointer_report((struct pad_event){0});
  pad = (struct pad_state){0};
  tracking = false;
}
static int pad_input(const uint8_t *b, unsigned n, struct touch_info info) {
  uint32_t sampled = info.stamp;
  mark_fingers(b, n);
  // A report handled by the reader is for visual feedback only. Never
  // resubmit it, including after a route or USB lifecycle change.
  enum pad_route route = pad_route(native_pad);
  if (route == USB_NATIVE || route == BT_NATIVE) {
    pad_seen = k_uptime_get_32();
#ifdef CONFIG_SHUNIU_PAD_PROBE
    if (route == USB_NATIVE) probe_sample(&probe, gt_factor == 4 ? gt_raw : b, n, sampled);
#endif
    atomic_set(&activity, pad_seen);
    if (info.forwarded) return -1;
    if (route == BT_NATIVE || usb_ready())
      mt_packet(gt_factor == 4 ? gt_raw : b, n, info);
    else
      stop_pad();
    return -1;
  }
  if (info.forwarded) return -1;
  int x = 0, y = 0;
  for (int j = 0; j < n && j < 3; j++) {
    int a = b[2 + 8 * j] + 256 * b[3 + 8 * j],
        c = b[4 + 8 * j] + 256 * b[5 + 8 * j];
    if (a >= 480 || c >= 272) {
      n = 4;
      break;
    }
    logical_point(turn, &a, &c);
    x += a;
    y += c;
  }
  if (n) {
    x /= (int)n;
    y /= (int)n;
  }
  pad_seen = k_uptime_get_32();
  atomic_set(&activity, pad_seen);
  struct pad_event e = pad_sample(&pad, n, x, y, sampled);
  if (route == BT_MOUSE || (route == USB_MOUSE && usb_ready())) {
    static int carry_x, carry_y;
    if (!n)
      carry_x = carry_y = 0;
    e.dx = pad_gain(e.dx, sensitivity, &carry_x);
    e.dy = pad_gain(e.dy, sensitivity, &carry_y);
    pointer_report(e);
    if (e.click)
      pointer_report((struct pad_event){0});
  } else
    stop_pad();
  return e.page ? e.page : -1;
}
