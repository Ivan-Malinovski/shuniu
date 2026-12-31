// JC4827W543: low-rate, write-only NV3041A QSPI and GT911 touch.
#include <soc/gpio_reg.h>
#include <stdlib.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/byteorder.h>
#include <zmk/endpoints.h>
#include <zmk/events/keycode_state_changed.h>
#include <zmk/usb.h>
extern unsigned panel_links(void);
extern bool panel_sleeping(unsigned i);
static const struct device *const bus = DEVICE_DT_GET(DT_NODELABEL(i2c0));
static const struct device *bank(int n) {
  return n < 32 ? DEVICE_DT_GET(DT_NODELABEL(gpio0))
                : DEVICE_DT_GET(DT_NODELABEL(gpio1));
}
static void output(int n, bool high) {
  gpio_pin_configure(bank(n), n % 32,
                     high ? GPIO_OUTPUT_HIGH : GPIO_OUTPUT_LOW);
}
#define CS BIT(13)
#define CLK BIT(15)
#define D0 BIT(21)
#define QUAD (BIT(16) | BIT(8) | BIT(7))
static inline void pulse(void) {
  sys_write32(CLK, GPIO_OUT1_W1TS_REG);
  sys_write32(CLK, GPIO_OUT1_W1TC_REG);
}
static void serial(uint8_t v) {
  for (int i = 7; i >= 0; i--) {
    sys_write32(D0, (v & BIT(i)) ? GPIO_OUT_W1TS_REG : GPIO_OUT_W1TC_REG);
    pulse();
  }
}
static void begin(uint8_t prefix, uint8_t reg) {
  sys_write32(CS, GPIO_OUT1_W1TC_REG);
  serial(prefix);
  serial(0);
  serial(reg);
  serial(0);
}
static void end(void) { sys_write32(CS, GPIO_OUT1_W1TS_REG); }
static void cmd(uint8_t r) {
  begin(2, r);
  end();
}
static void range(uint8_t r, int start, int len) {
  int last = start + len - 1;
  begin(2, r);
  serial(start >> 8);
  serial(start);
  serial(last >> 8);
  serial(last);
  end();
}
#include "theme.h"
static bool tray = false, silver = false;
static unsigned page;
#include "dashboard_state.h"
extern atomic_t dashboard_stamp;
static bool feed;
static bool feed_live(void) {
  uint32_t stamp = atomic_get(&dashboard_stamp);
  return fresh(k_uptime_get_32(), stamp, 9000);
}
#include "orientation.h"
#include <zephyr/settings/settings.h>
static uint8_t turn;
#define TALL (turn & 1)
atomic_t rotate_request;
static int load_angle(const char *key, size_t len, settings_read_cb read,
                      void *arg, void *unused) {
  uint8_t t;
  if ((!key || !*key) && len == 1 && read(arg, &t, 1) == 1 && t < 4)
    turn = t;
  return 0;
}
#include "preferences.h"
#include "receiver_power.h"
static struct receiver_power supply;
#include "landscape.h"
static struct preferences prefs;
atomic_t usage_mode = MODE_LOADING, usage_tap, usage_active;
atomic_t host_providers = SHOW_ALL, local_providers = SHOW_ALL;
static bool usage_hidden; // View only; leave companion polling and saved settings alone.
static unsigned visible_agents(void) {
  return atomic_get(&host_providers) & atomic_get(&local_providers);
}
static unsigned menu;
#include "focus.inc"
atomic_t menu_request;
#include "lcd_power.h"
static struct lcd_power lcd_state;
#include "flush.inc"
#include <string.h>
static void lcd_init(void) {

  output(45, true);
  output(47, false);
  output(21, false);
  output(48, false);
  output(40, false);
  output(39, false);
  static const uint8_t regs[][2] = {
#include "panel_regs.inc"
  };
  for (int i = 0; i < ARRAY_SIZE(regs); i++) {
    begin(2, regs[i][0]);
    // NV3041A v1.2 §§7.2.3, 7.2.21: MY=1 writes decreasing panel
    // rows. ML=1 selects decreasing refresh too. Keep MY/MX, BGR and
    // logical orientation unchanged. This is not a TE/vblank signal.
    uint8_t value = regs[i][1];
    if (IS_ENABLED(CONFIG_SHUNIU_MATCH_SCAN) && regs[i][0] == 0x36) value |= BIT(4);
    serial(value);
    end();
  }
  cmd(0x11);
  k_msleep(120);
  cmd(0x21);
  cmd(0x29);
  k_msleep(50);
}
#include "connections.h"
static bool usb_connected(void) { return zmk_usb_is_hid_ready(); }
static bool usb_ready(void) {
  return zmk_usb_is_hid_ready() &&
         zmk_endpoints_selected().transport == ZMK_TRANSPORT_USB;
}
static int read_gt(uint16_t reg, uint8_t *buf, size_t n) {
  uint8_t a[] = {reg >> 8, reg};
  return i2c_write_read(bus, 0x5d, a, 2, buf, n);
}
#include "gt_precision.h"
static unsigned gt_factor = 1;
static uint8_t gt_raw[41];
static atomic_t gt_samples, gt_fractional, gt_small_steps;
void gt_counts(uint8_t *dst) {
  sys_put_le32(atomic_get(&gt_samples), dst);
  sys_put_le32(atomic_get(&gt_fractional), dst + 4);
  sys_put_le32(atomic_get(&gt_small_steps), dst + 8);
}
// Inspect the configuration once on boot, without blocking the USB callback.
static uint8_t gt_snapshot[186];
static atomic_t gt_valid;
#include "touch_bus.inc"
#include "gt_settings.inc"
static bool touch_init(void) {
  if (!device_is_ready(bus))
    return false;
  output(38, false);
  output(3, false);
  k_msleep(15);
  gpio_pin_set(bank(38), 6, 1);
  k_msleep(60);
  gpio_pin_configure(bank(3), 3, GPIO_INPUT);
  k_msleep(60);
  uint8_t id[4];
  if (read_gt(0x8140, id, 4) || memcmp(id, "911", 3)) return false;
  if (read_gt(0x8144, gt_firmware, sizeof gt_firmware)) memset(gt_firmware, 0, sizeof gt_firmware);
  if (!read_gt(0x8047, gt_snapshot, sizeof gt_snapshot)) {
    if (gt_scale(gt_snapshot) == 4) gt_factor = 4;
    bool supported = !id[3] && gt_supported(gt_snapshot);
    k_spinlock_key_t key = k_spin_lock(&gt_lock);
    if (supported) gt_generation = k_cycle_get_32() | 1u;
    atomic_set(&gt_valid, 1);
    k_spin_unlock(&gt_lock, key);
  }
  touch_try_fast();
  touch_listen();
  return true;
}
static atomic_t activity;
#include "timer_key.inc"
// The panel owns both touch and key commands. Keep endpoint work out of the
// split input callback and don't let a queued toggle reverse a disconnect.
static atomic_t switch_request;
static int switch_pressed(struct zmk_behavior_binding *binding, struct zmk_behavior_binding_event event) {
  atomic_set(&switch_request, 1 + host_output_slot());
  atomic_set(&activity, k_uptime_get_32());
  panel_signal_work();
  return ZMK_BEHAVIOR_OPAQUE;
}
static int switch_released(struct zmk_behavior_binding *binding, struct zmk_behavior_binding_event event) {
  return ZMK_BEHAVIOR_OPAQUE;
}
static const struct behavior_driver_api switch_api = {
    .binding_pressed = switch_pressed,
    .binding_released = switch_released,
#if IS_ENABLED(CONFIG_ZMK_BEHAVIOR_METADATA)
    .get_parameter_metadata = zmk_behavior_get_empty_param_metadata,
#endif
};
BEHAVIOR_DT_DEFINE(DT_NODELABEL(shuniu_switch), NULL, NULL, NULL, NULL,
                   POST_KERNEL, CONFIG_KERNEL_INIT_PRIORITY_DEFAULT, &switch_api);
#include "pad.inc"
#include "shortcut.h"
// Require a release between taps. Never synthesize a held key.
static bool finger_down, ambient, cancel_touch;
#include "gt911.inc"
#include "touch_sampler.inc"
#include "menu_motion.inc"
static int timer_panel(int px, int py);
static bool speed_hit(int x, int y);
static bool display_settings(void);
static bool is_diagnostic(unsigned id);
static enum finish_choice finish_buttons(int px, int py);
#ifdef CONFIG_SHUNIU_COLOUR
static bool drag_update(int dx, int dy, int start_y);
static bool drag_release(void);
static void drag_interrupt(void);
static void drag_cancel(void);
#endif
static int tap(void) {
  static bool ignore;
  static struct pad_shortcut shortcut;
  static uint32_t started, repeated;
  static int held_button;
  static int start_x, start_y, dx, dy;
  static bool dragging_light, list_drag, dragging_speed;
  static uint8_t prior_speed, prior_timeout;
  static bool dragging_timeout;
  static int list_origin;
  static uint8_t previous_light;
  // Keep the transfer buffer owned by USB until its completion callback.
  // Only reset the panel-owned backlog, even on a quick suspend/resume.
  extern uint32_t mt_usb_epoch(void);
  uint32_t epoch = mt_usb_epoch();
  if (epoch != panel_epoch) {
    panel_epoch = epoch;
    if (!mt_slot && (pending.count || mt_active)) mt_reset(0);
  }
  mt_flush();
  uint8_t b[1 + 8 * MT_SLOTS];
  if (release_pending) pointer_report((struct pad_event){0});
  if (tracking && (menu || page!=PAGE_PAD || k_uptime_get_32()-pad_seen>1500)) {
    stop_pad();
    finger_down=false;
    ignore=true;
  }
  struct touch_info info;
  int points = panel_contacts(b, finger_down || tracking, &info);
  if (points < 0) return -1;
  uint32_t sampled = info.stamp;
#ifdef CONFIG_SHUNIU_COLOUR
  if (points && !finger_down) drag_interrupt();
#endif
  if (colour_enabled && menu) {
    if (cancel_touch || points > 1) menu_interrupt();
    else if (points && !finger_down) menu_contact_begin();
  }
  if (timer_celebrating()) {
    // Capture only a fresh, single-finger tap. Never send these touches to
    // the underlying pad, controls, or three-finger shortcut recognizer.
    static enum finish_choice pressed;
    if (dragging_timeout) prefs.timeout = prior_timeout;
    if (dragging_speed) sensitivity = prior_speed;
    if (dragging_light) brightness = previous_light;
    dragging_timeout = dragging_speed = dragging_light = false;
    shortcut = (struct pad_shortcut){0};
    if (cancel_touch || points > 1) pressed = FINISH_NONE;
    if (points == 1) {
      int x = b[2] + 256*b[3], y = b[4] + 256*b[5];
      logical_point(turn, &x, &y);
      enum finish_choice hit = finish_buttons(x,y);
      if (!finger_down && !cancel_touch) pressed = hit;
      if (pressed != hit) pressed = FINISH_NONE;
    } else if (!points) {
      if (finger_down && pressed) timer_finish(pressed);
      pressed = FINISH_NONE;
      cancel_touch = false;
    }
    finger_down = points != 0;
    return -1;
  }
  if (dragging_timeout) {
    if (points != 1 || cancel_touch || !display_settings()) {
      dragging_timeout = false;
      finger_down = points != 0;
      ignore = true;
      if (points || cancel_touch || !display_settings()) { prefs.timeout = prior_timeout; return 34; }
      return prefs.timeout == prior_timeout ? -1 : 35;
    }
    int x = b[2] + 256*b[3], y = b[4] + 256*b[5];
    logical_point(turn, &x, &y);
    unsigned next = timeout_at(TALL,x);
    if (next == prefs.timeout) return -1;
    prefs.timeout = next;
    return 34;
  }
  if (dragging_speed) {
    if (points != 1 || cancel_touch) {
      dragging_speed = false;
      finger_down = points != 0;
      ignore = true;
      if (points || cancel_touch) { sensitivity = prior_speed; return 34; }
      return sensitivity != prior_speed ? 23 + sensitivity : -1;
    }
    int x = b[2] + 256*b[3], y = b[4] + 256*b[5];
    logical_point(turn, &x, &y);
    unsigned next = speed_at(PANEL_W, x);
    if (next == sensitivity) return -1;
    sensitivity = next;
    return 34;
  }
  // Capture only touches starting on the track. The rest of the menu can swipe.
  if (dragging_light) {
    if (!points || !display_settings() || points > 1) {
      dragging_light = false;
      finger_down = points != 0;
      ignore = true;
      return brightness != previous_light ? 28 : -1;
    }
    int x = b[2] + 256*b[3], y = b[4] + 256*b[5];
    logical_point(turn, &x, &y);
    uint8_t pct = light_value(TALL, x);
    if (pct == brightness) return -1;
    brightness = pct;
    return 19;
  }
  // Swallow the entire wake gesture, including staggered finger lifts.
  static bool waking;
  if (cancel_touch || waking || (ambient && points)) {
#ifdef CONFIG_SHUNIU_COLOUR
    drag_cancel();
#endif
    cancel_touch = false;
    waking = points != 0;
    finger_down = false;
    shortcut = (struct pad_shortcut){0};
    atomic_set(&activity, k_uptime_get_32());
    return -1;
  }
  // Commit on final lift so the opening tap never reaches the host.
  if (!menu && page == PAGE_PAD) {
    shortcut = (struct pad_shortcut){0};
  } else {
    if (finger_down && ignore && !shortcut.seen) shortcut.cancelled = true;
    if (shortcut_sample(&shortcut, b, points, sampled)) {
      finger_down = false;
      ignore = false;
      return 17;
    }
  }
  if (!finger_down && points && !menu && page==PAGE_PAD) {
    int a=b[2]+256*b[3], c=b[4]+256*b[5];
    logical_point(turn,&a,&c);
    if (c>=60 && c<CONTENT_END-31) {
      unsigned timeout = receiver_timeout(supply.portable, minutes[prefs.timeout] * 60000u);
      ignore=true;
      tracking=!timeout || k_uptime_get_32()-(uint32_t)atomic_get(&activity)<=timeout;
      finger_down=true;
      if(!tracking) { atomic_set(&activity,k_uptime_get_32()); return -1; }
    }
  }
  if (tracking) {
    finger_down=points!=0;
    int action=pad_input(b, points, info);
    if(!points) tracking=false;
    return action;
  }
  if (!points) {
    if (!finger_down)
      return -1;
    finger_down = false;
#ifdef CONFIG_SHUNIU_COLOUR
    if (!ignore && drag_release()) return -1;
#endif
    if (ignore)
      return -1;
    if (colour_enabled && menu) {
      int gesture = menu_gesture_end(start_x, dx, dy, sampled);
      if (gesture) return gesture;
    }
    if (!menu && page==PAGE_PAD && start_y<60 && abs(dx)>=32 && abs(dx)>abs(dy))
      return dx<0 ? 7 : 8;
    if (abs(dx) > 60 && abs(dx) > abs(dy))
      return dx < 0 ? 7 : 8;
    if (abs(dy) > 52 && abs(dy) > abs(dx))
      return dy < 0 ? 11 : 12;
    if (abs(dx) > 25 || abs(dy) > 25)
      return -1;
    if (!menu && page==PAGE_PAD && start_y<60 && start_x<60) return 18;
    if (!menu && page==PAGE_PAD && start_y<60 && sampled-started>=600) return 15;
    if (!menu && page == PAGE_PAD && start_x < 86 && start_y >= CONTENT_END-31 && start_y < CONTENT_END)
      return 16;
    if (menu) {
      int hit = settings_hit(start_x, start_y);
      if (menu == TIMER_PANEL && hit >= TIMER_PRESET && hit < TIMER_STORE &&
          sampled - started >= 750)
        return TIMER_STORE + hit - TIMER_PRESET;
      return repeated ? -1 : hit;
    }
    if (page == PAGE_HOME && timer_hit(start_x, start_y))
      return sampled - started >= 600 ? TIMER_QUICK : TIMER_OPEN;
    if (page == PAGE_AGENTS && feed && atomic_get(&usage_active)) {
      int action = usage_gesture(visible_agents(), TALL, tray, usage_hidden,
                                 start_x, start_y, sampled - started);
      if (action >= 0) return action;
    }
    int result =
        dashboard_hit(TALL, start_x, start_y, tray, page == PAGE_TYPING);
    if (result == 13 && colour_enabled && sampled - started >= HOLD_MS)
      return 113; // Long hold: switch pet renderer, not coat.
    return result == BADGE_TAP && sampled - started >= HOLD_MS ? BADGE_HOLD : result;
  }
  bool was = finger_down;
  finger_down = points != 0;
  int x = b[2] + 256 * b[3], y = b[4] + 256 * b[5];
  logical_point(turn, &x, &y);
  if (!was) {
    started = sampled;
    repeated = 0;
    held_button = menu == TIMER_PANEL ? timer_panel(x, y) : -1;
    extern void wake_trial_touch(void);
    wake_trial_touch();
    list_origin = category_scroll;
    list_drag = false;
    start_x = x;
    start_y = y;
    ignore = false;
    if (points == 1 && display_settings() && timeout_hit(TALL,x,y)) {
      dragging_timeout = true;
      prior_timeout = prefs.timeout;
      prefs.timeout = timeout_at(TALL,x);
      shortcut = (struct pad_shortcut){0};
      return 34;
    }
    if (points == 1 && speed_hit(x,y)) {
      dragging_speed = true;
      prior_speed = sensitivity;
      sensitivity = speed_at(PANEL_W,x);
      shortcut = (struct pad_shortcut){0};
      return 34;
    }
    if (display_settings() && points == 1 && !settings_edge(x) && light_hit(TALL, x, y)) {
      dragging_light = true;
      previous_light = brightness;
      brightness = light_value(TALL, x);
      shortcut = (struct pad_shortcut){0};
      return 19;
    }
    if (colour_enabled && menu && menu != TIMER_PANEL && points == 1)
      menu_gesture_begin(x, y, sampled);
  }
  if (points != 1) {
#ifdef CONFIG_SHUNIU_COLOUR
    drag_cancel();
#endif
    ignore = true;
  }
  dx = x - start_x;
  dy = y - start_y;
  if (!ignore && menu == TIMER_PANEL && (held_button == TIMER_MINUS || held_button == TIMER_PLUS)) {
    unsigned age = sampled - started;
    if (timer_panel(x, y) != held_button) ignore = true;
    else if (age >= (repeated ? repeated + 190 : 500)) {
      repeated = age;
      return held_button + (age >= 1600 ? 2 : 0);
    }
  }
  if (colour_enabled && menu && menu != TIMER_PANEL && !ignore &&
      (!is_diagnostic(menu) || start_x < 72)) {
    int before = category_scroll;
    if (menu_gesture_move(start_y, dx, dy, sampled)) {
      shortcut.cancelled = true;
      atomic_set(&activity, k_uptime_get_32());
      return category_scroll != before ? 33 : -1;
    }
  }
  if (menu && !ignore && (!is_diagnostic(menu) || start_x < 72) &&
      settings_back( start_x, dx, dy)) {
    shortcut.cancelled = ignore = true;
    return 20;
  }
  if (!colour_enabled && menu == 1 && start_y >= 44 && points == 1 &&
      (list_drag || (!ignore && abs(dy) >= 14 && abs(dy) > abs(dx)))) {
    list_drag = ignore = shortcut.cancelled = true;
    return scroll_to(list_origin - dy) ? 33 : -1;
  }
#ifdef CONFIG_SHUNIU_COLOUR
  if (!ignore && drag_update(dx, dy, start_y)) {
    shortcut.cancelled = true;
    return -1;
  }
#endif
  // Commit clear axis-aligned gestures early. Keep diagonal decisions and
  // button taps on release, and consume the rest of a committed swipe.
  if (!ignore) {
    int threshold = !menu && page==PAGE_PAD && start_y<60 ? 31 : 60;
    if (abs(dx) > threshold && abs(dx) >= 2 * abs(dy)) {
      shortcut.cancelled = true;
      ignore = true;
      return dx < 0 ? 7 : 8;
    }
    if (abs(dy) > 52 && abs(dy) >= 2 * abs(dx)) {
      shortcut.cancelled = true;
      ignore = true;
      return dy < 0 ? 11 : 12;
    }
  }
  return -1;
}
#include <dt-bindings/zmk/keys.h>
#include <string.h>
#include <zephyr/sys/printk.h>
#include <zmk/hid.h>
#include <zmk/keymap.h>
extern int panel_battery(unsigned side);
extern int panel_signal(int i);
// Count printable presses only. No key identities retained.
#include <zephyr/drivers/pwm.h>
static void set_pwm(int pct) {
  static int previous = -1;
  if (pct == previous)
    return;
  const struct device *dev = DEVICE_DT_GET(DT_NODELABEL(ledc0));
  if (!device_is_ready(dev) ||
      pwm_set(dev, 0, PWM_USEC(500), PWM_USEC(5) * pct, 0)) {
    output(1, pct > 0);
  }
  previous = pct;
}
#include "clock.h"
static int display_time(void);
static void backlight(int pct) {
  if (IS_ENABLED(CONFIG_SHUNIU_SCHEDULE) && pct > 12)
    pct = scheduled_light(pct, display_time());
  uint32_t idle = finger_down ? 0 : k_uptime_get_32() - (uint32_t)atomic_get(&activity);
  pct = receiver_light(supply.portable, pct, idle);
  // Always finish a pending wake, even if USB returned while the LCD slept.
  if (supply.portable || IS_ENABLED(CONFIG_SHUNIU_LCD_SLEEP) || lcd_state.phase != LCD_ACTIVE) {
    if (!pct) set_pwm(0);
    switch (lcd_step(&lcd_state, pct != 0, k_uptime_get_32())) {
    case LCD_ENTER: cmd(0x28); cmd(0x10); break;
    case LCD_EXIT: cmd(0x11); break;
    case LCD_ENABLE: cmd(0x21); cmd(0x29); break;
    case LCD_RESTORE:
      // Do not assume GRAM survived sleep. Repaint before lighting the glass.
      memset(&cache, 0, sizeof cache);
      touch_rect(&cache, 0, 0, 480, 272);
      if (pct) present();
      break;
    default: break;
    }
    if (lcd_state.phase != LCD_ACTIVE) return;
  }
  set_pwm(pct);
}
#include "pages.inc"
static atomic_t presses, beats;
static int count_press(const zmk_event_t *ev) {
  const struct zmk_keycode_state_changed *e = as_zmk_keycode_state_changed(ev);
  if (e && e->state) {
    atomic_inc(&beats);
    atomic_set(&activity, k_uptime_get_32());
    panel_signal_work();
  }
  if (e && e->state && e->usage_page == HID_USAGE_KEY &&
      ((e->keycode >= 4 && e->keycode <= 39) ||
       (e->keycode >= 44 && e->keycode <= 56)) &&
      !((e->implicit_modifiers | zmk_hid_get_explicit_mods()) & 0xdd))
    atomic_inc(&presses);
  return ZMK_EV_EVENT_BUBBLE;
}
ZMK_LISTENER(speed_meter, count_press);
ZMK_SUBSCRIPTION(speed_meter, zmk_keycode_state_changed);
#include "tall.inc"
#include "views.inc"
static const uint32_t actions[6] = {C_PREV, C_PP, C_NEXT, C_MUTE, C_VOL_DN, C_VOL_UP};
#include "controls.inc"
#include "preferences.inc"
#include "shell.inc"
#include "idle.inc"
static struct return_view origin;
#ifdef CONFIG_SHUNIU_COLOUR
#include "colour_panel.inc"
#endif
// ZMK loads settings before enabling split transport, before LCD startup.
static int boot_policy(const char *key, size_t len, settings_read_cb read, void *arg) {
  return load_policy(key, len, read, arg, NULL);
}
static int boot_seconds(const char *key, size_t len, settings_read_cb read, void *arg) {
  uint32_t sec;
  if ((!key || !*key) && len == sizeof sec && read(arg, &sec, len) == sizeof sec && valid_sleep(sec))
    atomic_set(&adaptive_seconds, sec);
  return 0;
}
SETTINGS_STATIC_HANDLER_DEFINE(shuniu_sleep, "panel/halfsec", NULL, boot_seconds, NULL, NULL);
SETTINGS_STATIC_HANDLER_DEFINE(shuniu_power, "panel/power1", NULL, boot_policy, NULL, NULL);
static void panel(void *a, void *b, void *c) {
  lcd_init();
  settings_load_subtree_direct("panel/timer1", load_timer, NULL);
  settings_load_subtree_direct("panel/rotation", load_angle, NULL);
  settings_load_subtree_direct("panel/angles", load_angles, NULL);
  if (!(angles_enabled & BIT(turn))) turn = next_angle(turn, angles_enabled);
  settings_load_subtree_direct("panel/display1", load_prefs, NULL);
  brightness = lights[prefs.light];
  settings_load_subtree_direct("panel/light1", load_light, NULL);
  settings_load_subtree_direct("panel/ambient1", load_idle_display, NULL);
  settings_load_subtree_direct("panel/receiver1", load_receiver_mode, NULL);
  receiver_power_update(&supply, usb_connected(), k_uptime_get_32());
  settings_load_subtree_direct("panel/agents1", load_agents, NULL);
  settings_load_subtree_direct("panel/usage1", load_usage_mode, NULL);
  if (atomic_get(&usage_mode) == MODE_LOADING) atomic_set(&usage_mode, AUTO_TAP);
  settings_load_subtree_direct("panel/pad1", load_pad, NULL);
  settings_load_subtree_direct("panel/names1", load_labels, NULL);
  settings_load_subtree_direct("panel/btpad1", load_bt_pad, NULL);
#ifdef CONFIG_SHUNIU_COLOUR
  settings_load_subtree_direct("panel/scene1", load_scene, NULL);
  colour_buf = shared_multi_heap_aligned_alloc(SMH_REG_ATTR_EXTERNAL, 32, sizeof *colour_buf);
  colour_enabled = colour_buf != NULL;
  if (colour_buf) {
    settings_load_subtree_direct("panel/style1", load_style, NULL);
    settings_load_subtree_direct("panel/aa1", load_aa, NULL);
    memset(colour_buf->wire, 0, sizeof colour_buf->wire);
  }
#endif
  battery_init(&history);
  settings_load_subtree_direct("panel/battery1", load_history, NULL);
  bool touch = touch_init();
#ifdef CONFIG_SHUNIU_TOUCH_IRQ
  if (touch) k_sem_give(&touch_start);
#endif
  feed = feed_live();
  redraw(touch);
  present();
  atomic_set(&activity, k_uptime_get_32());
  backlight(brightness);
  // Incoming page only; the fixed header, dots and controls never slide.
  static const int glide[] = {16, 9, 4, 1, 0};

  uint32_t slide_start = 0;
  unsigned frame = ARRAY_SIZE(glide);
  unsigned menu_frame = ARRAY_SIZE(glide);
  int direction = 1;
  int lit = -1;
  uint32_t since = 0, last_marks = 0, last_pad_header = 0;
  bool celebrating = false, blanked = false;
  struct finish_time last_finish = {0};
  for (unsigned tick = 0;; tick++) {
    bool supply_changed = receiver_power_update(&supply, usb_connected(), k_uptime_get_32());
    unsigned last_timer = timer_stamp(), last_controls = timer_controls();
    timer_action(FT_STATUS, 0);
    bool timer_changed = last_timer != timer_stamp();
    if (timer_changed && countdown.phase == FT_DONE)
      atomic_set(&activity, k_uptime_get_32());
    // Never reinterpret a held button if another input changed the controls.
    if (menu == TIMER_PANEL && finger_down && last_controls != timer_controls())
      cancel_touch = true;
    bool visible = menu == CONNECTIONS_MENU && !ambient && !timer_celebrating();
    if (menu != CONNECTIONS_MENU) editing_slot = -1;
    host_tick(visible);
    static struct host_view previous_host;
    struct host_view link = host_status();
    if (link.phase != HOST_PIN || !visible) pin_clear();
    bool link_changed = link.phase != previous_host.phase || link.slot != previous_host.slot ||
        link.mouse != previous_host.mouse || link.digitizer != previous_host.digitizer ||
        link.seconds != previous_host.seconds ||
        link.saved != previous_host.saved;
    if (visible && finger_down && link.phase != previous_host.phase) cancel_touch = true;
    if (visible && host_pending(link.phase)) atomic_set(&activity, k_uptime_get_32());
    static unsigned old_output;
    unsigned output = host_output_slot();
    bool route_changed = output != old_output || (output &&
        (link.mouse != previous_host.mouse || link.digitizer != previous_host.digitizer));
    if (route_changed) {
      // A held gesture must not become a fresh tap/drag on the next host.
      // An endpoint handoff sends neutral reports, but a change of mouse
      // subscription alone doesn't. Drop held buttons and resync on resume.
      if (output && output == old_output) {
        zmk_hid_mouse_clear();
        if (link.mouse) zmk_endpoints_send_mouse_report();
      }
      if (tracking) cancel_touch = true;
      buttons = 0;
      release_pending = false;
      mt_reset(output);
      if (output && !link.digitizer) pending.count = 0;
      stop_pad();
      old_output = output;
      link_changed = true;
    }
    previous_host = link;
    sample_speed();
    slap_events();
    if (touch) panel_gt_service(finger_down || tracking);
    uint32_t req = atomic_set(&sleep_request, 0);
    if (req) {
      save_sleep(req & 0x1ffffu);
      atomic_set(&sleep_receipt, req | (save_error ? BIT(31) : 0));
      stats_stamp = k_uptime_get_32() - 1000;
    }
    uint32_t policy = atomic_set(&power_request, 0);
    if (policy) {
      set_policy(policy & 255, true);
      // Echo this request's token only after the NVS write completes.
      atomic_set(&power_receipt, policy | (save_error ? 0x80u : 0u));
      stats_stamp = k_uptime_get_32() - 1000;
    }
    record_battery();
    capture();
    if (timer_celebrating()) {
      badge.pending = false;
      atomic_set(&switch_request, 0);
      if (!celebrating) {
        menu_interrupt();
#ifdef CONFIG_SHUNIU_COLOUR
        swipe_clear();
#endif
        cancel_touch = finger_down || tracking;
        stop_pad();
        frame = menu_frame = ARRAY_SIZE(glide);
        lit = -1;
        ambient = blanked = false;
        last_finish.frame = UINT32_MAX;
        celebrating = true;
      }
      unsigned previous_extra = extra_seconds;
      if (touch) tap();
      if (finger_down) atomic_set(&activity, k_uptime_get_32());
      if (timer_celebrating()) {
        // Refresh even with animation disabled or after the alarm settles.
        if (previous_extra != extra_seconds) {
          last_finish.frame = UINT32_MAX;
          atomic_set(&activity, k_uptime_get_32());
        }
        uint32_t quiet = k_uptime_get_32() - (uint32_t)atomic_get(&activity);
        if (supply.portable && quiet >= RX_OFF_MS) {
          // Keep the result pending. The first touch only wakes the display.
          blanked = cancel_touch = true;
          backlight(0);
          panel_wait(standby_ms(touch_irq, 0, k_uptime_get()));
          continue;
        }
        if (blanked) {
          blanked = false;
          last_finish.frame = UINT32_MAX;
        }
        struct finish_time current = finish_time();
        if (current.frame != last_finish.frame || current.seconds != last_finish.seconds) {
          last_finish = current;
          finish_view(current);
          present();
        }
        backlight(quiet < 30000 ? brightness : MIN(12, brightness));
        panel_wait(12);
        continue;
      }
    }
    if (celebrating) {
      celebrating = false;
      if (finger_down) cancel_touch = true;
      atomic_set(&activity, k_uptime_get_32());
      if (menu == TIMER_PANEL) menu = 0;
      if (menu) draw_menu(0);
      else redraw(touch);
    }
#ifdef CONFIG_SHUNIU_COLOUR
    swipe_tick();
#endif
    // Keep the touch map stable until release. Do not wake a sleeping panel.
    bool live = feed_live();
    if (!finger_down && feed != live) {
      menu_interrupt();
#ifdef CONFIG_SHUNIU_COLOUR
      swipe_clear();
#endif
      feed = live;
      if (!page_available(page, feed)) page = PAGE_HOME;
      frame = menu_frame = ARRAY_SIZE(glide);
      lit = -1;
      if (!ambient) {
        if (menu) draw_menu(0);
        else redraw(touch);
      }
    }
    bool was_down = finger_down;
    int i = touch ? tap() : -1;
#ifdef CONFIG_SHUNIU_TOUCH_IRQ
    // Coalesce paints, not inputs. Preserve the final scroll redraw across
    // stationary samples/lift, and never consume the next gesture or action.
    if (touch && colour_enabled && menu == 1 && !ambient && finger_down) {
      unsigned queued = k_msgq_num_used_get(&touch_packets);
      while (queued && finger_down && (i < 0 || i == 33)) {
        --queued;
        int result = tap();
        if (result >= 0) i = result;
      }
    }
    // Drain in order through the lift, not one packet per expensive frame.
    // Stop at gesture boundaries so the next tap gets fresh hit testing.
    if (touch && !menu && page == PAGE_PAD) {
      unsigned queued = k_msgq_num_used_get(&touch_packets);
      while (i < 0 && tracking && queued) {
        --queued;
        i = tap();
      }
    }
#endif
#if defined(CONFIG_SHUNIU_LIVE_SWIPE)
    // Never paint a train of stale positions. Keep processing in order,
    // stopping on lift, cancellation or the first non-drag action.
    if (touch && swipe.dragging && !swipe.settling) {
      unsigned queued = k_msgq_num_used_get(&touch_packets);
      while (i < 0 && finger_down && swipe.dragging && queued) {
        --queued;
        i = tap();
      }
    }
#endif
    // A second gesture that became a drag, multi-touch or cancelled lift must
    // never trigger the earlier pending switch.
    if (was_down && !finger_down && i < 0) badge.pending = false;
    if (i == 28) save_light();
    if (i == 35) save_prefs();
    uint32_t idle = k_uptime_get_32() - (uint32_t)atomic_get(&activity);
    unsigned sleep_ms = receiver_timeout(supply.portable, minutes[prefs.timeout] * 60000u);
    if (i >= 0) {
      atomic_set(&activity, k_uptime_get_32());
      if (sleep_ms && idle > sleep_ms)
        i = -1;
      idle = 0;
    }
    int rotation = atomic_set(&rotate_request, 0);
    int request = atomic_set(&page_request, 0),
        show = atomic_set(&tray_request, 0), pet = atomic_set(&pet_request, 0);
    int open = atomic_set(&menu_request, 0);
    if (request && !page_available(request - 1, feed)) request = 0;
    unsigned key_switch = atomic_set(&switch_request, 0);
    if (key_switch || request || show || pet || open || rotation || menu || ambient || page == PAGE_PAD)
      badge.pending = false;
    if (key_switch) {
      if (key_switch == 1 + host_output_slot() && !host_pending(link.phase) && !switch_destination())
        open = CONNECTIONS_MENU;
      if (finger_down) cancel_touch = true;
      i = -1;
    } else if (!menu && !ambient && page != PAGE_PAD && !open && !request && !show && !pet && !rotation) {
      if (badge_update(i, finger_down, k_uptime_get_32())) open = CONNECTIONS_MENU;
    }
    if (request || show || pet || open || rotation) {
      menu_interrupt();
#ifdef CONFIG_SHUNIU_COLOUR
      if (swipe.dragging) {
        swipe_clear();
        redraw(touch);
      }
#endif
      if (finger_down) cancel_touch = true;
      i = -1;
      atomic_set(&activity, k_uptime_get_32());
      idle = 0;
    }
    bool expired = settings_expire(k_uptime_get_32(),
        finger_down || was_down || i >= 0 || open || request || show || pet || rotation, link.phase);
    bool keep_timer = !supply.portable && idle_display && (timer_prefs.flags & FT_AMBIENT) && countdown.deadline;
    bool screen_off = !keep_timer && sleep_ms && idle >= sleep_ms;
    if (!finger_down && (screen_off || (idle_display && idle >= ambient_delay(sleep_ms)))) {
      if (!ambient) {
        menu_interrupt();
#ifdef CONFIG_SHUNIU_COLOUR
        swipe_clear();
#endif
        stop_pad();
        frame = menu_frame = ARRAY_SIZE(glide);
        lit = -1;
        box(0, 0, PANEL_W, PANEL_H, BG);
      }
      // Keep input, host commands and timers live, but do no invisible draws.
      if (!screen_off) {
        bool fresh_ambient = !ambient || blanked;
        ambient = true;
        if (fresh_ambient || tick % 25 == 0) ambient_view();
        notify_agents(true);
        present();
      }
      ambient = true;
      blanked = screen_off;
      backlight(screen_off ? 0 : MIN(8, brightness));
      bool quiet = screen_off && !release_pending && !pending.count &&
                   (lcd_state.phase == LCD_ACTIVE || lcd_state.phase == LCD_ASLEEP);
      panel_wait(quiet ? standby_ms(touch_irq, countdown.deadline, k_uptime_get()) : 16);
      continue;
    }
    if (ambient || expired) {
      ambient = blanked = false;
      if (menu) draw_menu(0);
      else redraw(touch);
    }
#ifdef CONFIG_SHUNIU_COLOUR
    if (swipe.dragging) {
      frame = ARRAY_SIZE(glide);
      lit = -1;
      backlight(brightness);
      present();
      panel_wait(4);
      continue;
    }
#endif
    if (route_changed && !menu && page == PAGE_PAD) redraw(touch);
    if (rotation) {
      stop_pad();
      frame = ARRAY_SIZE(glide);
      if (rotation >= 16) {
        set_angles(rotation - 16);
      } else {
        turn = (rotation - 1) % 4;
        if (rotation > 4)
          settings_save_one("panel/rotation", &turn, 1);
      }
      lit = -1;
      i = -1;
      idle = 0;
      atomic_set(&activity, k_uptime_get_32());
      redraw(touch);
    }
    if (i == TIMER_OPEN) {
      timer_open();
      open = TIMER_PANEL;
      i = -1;
    } else if (i == TIMER_QUICK) {
      timer_action(FT_TOGGLE, 0);
      i = -1;
    }
    if (i == TOGGLE_USAGE) {
      usage_hidden = !usage_hidden;
      i = -1;
    } else if (i == REFRESH_USAGE) {
      if (atomic_get(&usage_mode) != AUTO_ONLY) atomic_set(&usage_tap, 1);
      i = -1;
    }
    if (i == 15 || i == 16) {
      change_pad(i == 15);
      redraw(touch);
      i = -1;
    }
    backlight(brightness);
    if (i == 18) {
      stop_pad();
      frame = menu_frame = ARRAY_SIZE(glide);
      lit = -1;
      page = !page_available(origin.page, feed) || (prefs.hidden & BIT(origin.page))
                 ? PAGE_HOME : origin.page;
      menu = origin.menu;
      tray = origin.tray;
      if (menu) draw_menu(0);
      else redraw(touch);
      i = -1;
    }
    if (i == 17) {
      menu_interrupt();
      request = PAGE_PAD + 1;
      show = 1; // Start with the full touch surface, even from the button tray.
      open = 0;
      i = -1;
    }
    if (request == PAGE_PAD + 1 && (page != PAGE_PAD || menu))
      origin = (struct return_view){page, menu, tray};
    if (open || i==14 || request || show || pet || i==7 || i==8) stop_pad();
    if (menu || open || i == 14) {
      frame = ARRAY_SIZE(glide);
      lit = -1;
      unsigned previous_menu = menu;
      if (open || i == 14) {
        menu = open ? open : 1;
        if (menu == 1) category_scroll = 0;
        atomic_set(&activity, k_uptime_get_32());
      } else if (request || show || pet) {
        menu = 0;
      } else if (i == 8 && !is_diagnostic(menu)) {
        // A rightward swipe recognized on lift also acts as Back / Done.
        i = 20; // Redraw even when Back only closes the preset picker.
        menu_action(i);
      } else if (i == 7 || i == 8) {
        menu = menu_step(menu, i == 7);
        if (menu == 1) i = 33;
      } else if (i >= 20) {
        menu_action(i);
      }
      if (colour_enabled && (previous_menu != menu || i == 20)) {
        menu_interrupt();
        if (!rotation) menu_transition(previous_menu, i == 20 || i == 8);
      }
      if (previous_menu != menu || rotation) {
        direction = menu_index(menu) > menu_index(previous_menu) ? 1 : -1;
        slide_start = k_uptime_get_32();
        menu_frame = !colour_enabled && previous_menu && menu && !prefs.still && !rotation
                       ? 0 : ARRAY_SIZE(glide);
      }
      if (!menu) {
        redraw(touch);
      } else {
        if (menu_frame < ARRAY_SIZE(glide)) {
          uint32_t t=k_uptime_get_32();
          menu_frame = MIN(ARRAY_SIZE(glide)-1, MAX(menu_frame, (t-slide_start)/17));
          draw_menu(direction*glide[menu_frame++]);
          notify_agents(false);
          present();
          uint32_t dt=k_uptime_get_32()-t;
          k_msleep(dt<17?17-dt:1);
          continue;
        }
        uint32_t paint_start = k_uptime_get_32();
        bool coast = colour_enabled && motion.travel;
        if (colour_enabled && menu_motion_tick() && i < 0) i = 33;
        menu_knob_tick();
        if (i == 34 && display_settings() && !open && !rotation) {
          timeout_card();
        } else if (i == 34 && menu == PAD_MENU && !open && !rotation) {
          speed_card();
        } else if (i == 19 && display_settings() && !open && !rotation) {
          light_card();
        } else if ((supply_changed && (menu == POWER_MENU || menu == RECEIVER_MENU)) ||
                   (menu == CONNECTIONS_MENU && link_changed) || open || i >= 14 || rotation ||
                   previous_menu != menu || (menu == TIMER_PANEL && timer_changed)) {
          draw_menu(0);
        } else if ((is_diagnostic(menu) || menu == 5 || menu == 9 || menu == STATUS_MENU) && k_uptime_get_32() - stats_stamp >= 1000) {
          if (menu == 9) power_view(); else if (menu == STATUS_MENU) status_view(); else stats_view();
        }
        notify_agents(false);
#ifdef CONFIG_SHUNIU_COLOUR
        list_step = menu == 1 && previous_menu == 1 && i == 33 && !open && !rotation;
#endif
        present();
#ifdef CONFIG_SHUNIU_COLOUR
        list_step = false;
#endif
        unsigned wait = menu_animating() || finger_down ? 4 : 10;
        if (coast && i == 33 && motion.travel)
          wait = menu_coast_wait(k_uptime_get_32() - paint_start);
        panel_wait(wait);
        continue;
      }
      i = -1;
    }
    // While deciding an ordinary dashboard gesture, sample input before
    // spending a frame on telemetry or scenery. Never defer a commit, a
    // held pad contact, a commanded page change or the initial wake redraw.
    if (colour_enabled && finger_down && i < 0 && page != PAGE_PAD && !menu &&
        !request && !show && !pet && !rotation && !open && !cache.pending &&
        !timer_celebrating()) {
      panel_wait(4);
      continue;
    }
    if (lit >= 0 && (i >= 0 || k_uptime_get_32() - since >= 100)) {
      highlight(lit, lit == 1 ? AMBER : TILE);
      lit = -1;
    }
    if (i == 7 || i == 8 || request || i == 11 || i == 12 || show || i == 13 || i == 113 ||
        pet) {
      bool page_only = (i == 7 || i == 8 || request) && !show && !pet;
      unsigned old_page = page, next = adjacent(true), prev = adjacent(false);
      if (request)
        page = request - 1;
      else if (i == 7 || i == 8) {
        page = adjacent(i == 7);
        if (page == PAGE_PAD)
          origin = (struct return_view){old_page, 0, tray};
      }
      if (show)
        tray = show == 2;
      else if (i == 11 || i == 12)
        tray = i == 11;
      if (i == 113) orbit_toggle(k_uptime_get_32());
      if (pet)
        silver = pet == 2;
      else if (i == 13)
        silver = !silver;
      lit = -1;
      frame = ARRAY_SIZE(glide);
      if (!page_only) {
        redraw(touch);
      } else if (!colour_enabled && !prefs.still && page != old_page && (page == next || page == prev)) {
        direction = page == next ? 1 : -1;
        slide_start = k_uptime_get_32();
        frame = 0;
      } else {
#ifdef CONFIG_SHUNIU_COLOUR
        if (colour_buf && !prefs.still && page != old_page && (page == next || page == prev)) {
          reveal.from_home = old_page == PAGE_HOME;
          reveal.direction = i == 8 ? -1 : i == 7 || page == next ? 1 : -1;
        }
#endif
        redraw_middle(0);
      }
    } else if (tray && i >= 0 && i < 6 && (usb_ready() || output)) {
      uint32_t code = actions[i];
      lit = i;
      since = k_uptime_get_32();
      highlight(i, MINT);
      raise_zmk_keycode_state_changed_from_encoded(code, true, k_uptime_get());
      present(); // Show feedback during the key hold.
      k_msleep(16);
      raise_zmk_keycode_state_changed_from_encoded(code, false, k_uptime_get());
    }
    uint32_t start = k_uptime_get_32();
#ifdef CONFIG_SHUNIU_TOUCH_IRQ
    bool pad_page = touch && !menu && page == PAGE_PAD && frame >= ARRAY_SIZE(glide);
    // Keep retries and newly arrived taps ahead of purely visual work.
    if (pad_page && (k_msgq_num_used_get(&touch_packets) ||
                     (!mt_slot && pending.count && usb_ready() && start - last_marks < 32))) {
      panel_wait(1);
      continue;
    }
    bool lent = pad_page && lend_mt();
#endif
    if (frame < ARRAY_SIZE(glide)) {
      frame = MIN(ARRAY_SIZE(glide)-1, MAX(frame, (start-slide_start)/17));
      redraw_middle(direction * glide[frame++]);
    }
    else if (page == PAGE_PAD && pad_feedback_due(start - last_marks)) {
      pad_marks();
      last_marks = start;
    } else if (page == PAGE_PAD) {
      // Keep header work independent of the faster input loop.
      if (!tracking && start - last_pad_header >= 80) {
        refresh(0);
        last_pad_header = start;
      }
    } else if ((page == PAGE_HOME && footer_rolling) || tick % 8 == 0 || page == PAGE_TYPING || page == PAGE_LAYERS)
      refresh(0);
    notify_agents(false);
    present();
#ifdef CONFIG_SHUNIU_TOUCH_IRQ
    if (lent) reclaim_mt();
#endif
    if (frame < ARRAY_SIZE(glide)) {
      uint32_t elapsed = k_uptime_get_32() - start;
      k_msleep(elapsed < 17 ? 17 - elapsed : 1);
    } else if (touch && !menu && page == PAGE_PAD) {
      // Retry pending USB edges promptly, even just after the last lift.
      panel_wait(finger_down || pending.count || release_pending ? 1 : 2);
    } else {
      unsigned wait_ms = finger_down ? 4 : 10;
#ifdef CONFIG_SHUNIU_COLOUR
      wait_ms = orbit_wait(wait_ms);
#endif
      panel_wait(wait_ms);
    }
  }
}
K_THREAD_DEFINE(panel_thread, 4096, panel, NULL, NULL, NULL, 10, 0, 1000);
