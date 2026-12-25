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
static struct preferences prefs;
atomic_t usage_mode = MODE_LOADING, usage_tap, usage_active;
atomic_t host_providers = SHOW_ALL, local_providers = SHOW_ALL;
static bool usage_hidden; // View only; leave companion polling and saved settings alone.
static unsigned visible_agents(void) {
  return atomic_get(&host_providers) & atomic_get(&local_providers);
}
static unsigned menu;
atomic_t menu_request;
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
    serial(regs[i][1]);
    end();
  }
  cmd(0x11);
  k_msleep(120);
  cmd(0x21);
  cmd(0x29);
  k_msleep(50);
}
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
  if (!read_gt(0x8047, gt_snapshot, sizeof gt_snapshot)) {
    if (gt_scale(gt_snapshot) == 4) gt_factor = 4;
    bool supported = !id[3] && gt_supported(gt_snapshot);
    k_spinlock_key_t key = k_spin_lock(&gt_lock);
    if (supported) gt_generation = k_cycle_get_32() | 1u;
    atomic_set(&gt_valid, 1);
    k_spin_unlock(&gt_lock, key);
  }
  return true;
}
static atomic_t activity;
#include "pad.inc"
#include "shortcut.h"
// Require a release between taps. Never synthesize a held key.
static bool finger_down, ambient, cancel_touch;
#include "gt911.inc"
static int settings_hit(int x, int y);
static bool speed_hit(int x, int y);
static bool scroll_to(int offset);
static int category_scroll;
static bool display_settings(void);
static bool is_diagnostic(unsigned id);
static int tap(void) {
  static bool ignore;
  static struct pad_shortcut shortcut;
  static uint32_t started;
  static int start_x, start_y, dx, dy;
  static bool dragging_light, list_drag, dragging_speed;
  static uint8_t prior_speed, prior_timeout;
  static bool dragging_timeout;
  static int list_origin;
  static uint8_t previous_light;
  // Keep the transfer buffer owned by USB until its completion callback.
  // Only reset the panel-owned backlog, even on a quick suspend/resume.
  extern uint32_t mt_usb_epoch(void);
  static uint32_t previous_epoch;
  uint32_t epoch = mt_usb_epoch();
  if (epoch != previous_epoch) {
    previous_epoch = epoch;
    if (pending.count || mt_active) {
      mt_neutral(&pending, &contacts);
      mt_active = false;
    }
  }
  mt_flush();
  uint8_t b[1 + 8 * MT_SLOTS];
  if (release_pending) pointer_report((struct pad_event){0});
  if (tracking && (menu || page!=PAGE_PAD || k_uptime_get_32()-pad_seen>1500)) {
    stop_pad();
    finger_down=false;
    ignore=true;
  }
  atomic_inc(&touch_polls);
  int points = read_contacts(b, finger_down || tracking);
  if (points < 0) return -1;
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
    if (shortcut_sample(&shortcut, b, points, k_uptime_get_32())) {
      finger_down = false;
      ignore = false;
      return 17;
    }
  }
  if (!finger_down && points && !menu && page==PAGE_PAD) {
    int a=b[2]+256*b[3], c=b[4]+256*b[5];
    logical_point(turn,&a,&c);
    if (c>=60 && c<CONTENT_END-31) {
      unsigned timeout=minutes[prefs.timeout]*60000u;
      ignore=true;
      tracking=!timeout || k_uptime_get_32()-(uint32_t)atomic_get(&activity)<=timeout;
      finger_down=true;
      if(!tracking) { atomic_set(&activity,k_uptime_get_32()); return -1; }
    }
  }
  if (tracking) {
    finger_down=points!=0;
    int action=pad_input(b,points);
    if(!points) tracking=false;
    return action;
  }
  if (!points) {
    if (!finger_down)
      return -1;
    finger_down = false;
    if (ignore)
      return -1;
    if (!menu && page==PAGE_PAD && start_y<60 && abs(dx)>=32 && abs(dx)>abs(dy))
      return dx<0 ? 7 : 8;
    if (abs(dx) > 60 && abs(dx) > abs(dy))
      return dx < 0 ? 7 : 8;
    if (abs(dy) > 52 && abs(dy) > abs(dx))
      return dy < 0 ? 11 : 12;
    if (abs(dx) > 25 || abs(dy) > 25)
      return -1;
    if (!menu && page==PAGE_PAD && start_y<60 && start_x<60) return 18;
    if (!menu && page==PAGE_PAD && start_y<60 && k_uptime_get_32()-started>=600) return 15;
    if (!menu && page == PAGE_PAD && start_x < 86 && start_y >= CONTENT_END-31 && start_y < CONTENT_END)
      return 16;
    if (menu) return settings_hit(start_x, start_y);
    if (page == PAGE_AGENTS && feed && atomic_get(&usage_active)) {
      int action = usage_gesture(visible_agents(), TALL, tray, usage_hidden,
                                 start_x, start_y, k_uptime_get_32() - started);
      if (action >= 0) return action;
    }
    int result =
        dashboard_hit(TALL, start_x, start_y, tray, page == PAGE_TYPING);
    return result == 9 && k_uptime_get_32() - started >= 750 ? 10 : result;
  }
  bool was = finger_down;
  finger_down = points != 0;
  int x = b[2] + 256 * b[3], y = b[4] + 256 * b[5];
  logical_point(turn, &x, &y);
  if (!was) {
    started = k_uptime_get_32();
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
  }
  if (points != 1)
    ignore = true;
  dx = x - start_x;
  dy = y - start_y;
  if (menu && !ignore && (!is_diagnostic(menu) || start_x < 72) &&
      settings_back( start_x, dx, dy)) {
    shortcut.cancelled = ignore = true;
    return 20;
  }
  if (menu == 1 && start_y >= 44 && points == 1 &&
      (list_drag || (!ignore && abs(dy) >= 14 && abs(dy) > abs(dx)))) {
    list_drag = ignore = shortcut.cancelled = true;
    return scroll_to(list_origin - dy) ? 33 : -1;
  }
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
static void backlight(int pct) {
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
#include "pages.inc"
static atomic_t presses, beats;
static int count_press(const zmk_event_t *ev) {
  const struct zmk_keycode_state_changed *e = as_zmk_keycode_state_changed(ev);
  if (e && e->state) {
    atomic_inc(&beats);
    atomic_set(&activity, k_uptime_get_32());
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
  settings_load_subtree_direct("panel/rotation", load_angle, NULL);
  settings_load_subtree_direct("panel/angles", load_angles, NULL);
  if (!(angles_enabled & BIT(turn))) turn = next_angle(turn, angles_enabled);
  settings_load_subtree_direct("panel/display1", load_prefs, NULL);
  brightness = lights[prefs.light];
  settings_load_subtree_direct("panel/light1", load_light, NULL);
  settings_load_subtree_direct("panel/ambient1", load_idle_display, NULL);
  settings_load_subtree_direct("panel/agents1", load_agents, NULL);
  settings_load_subtree_direct("panel/usage1", load_usage_mode, NULL);
  if (atomic_get(&usage_mode) == MODE_LOADING) atomic_set(&usage_mode, AUTO_TAP);
  settings_load_subtree_direct("panel/pad1", load_pad, NULL);
  battery_init(&history);
  settings_load_subtree_direct("panel/battery1", load_history, NULL);
  bool touch = touch_init();
  feed = feed_live();
  redraw(touch);
  present();
  backlight(brightness);
  atomic_set(&activity, k_uptime_get_32());
  // Incoming page only; the fixed header, dots and controls never slide.
  static const int glide[] = {16, 9, 4, 1, 0};
  struct return_view origin = {0};
  uint32_t slide_start = 0;
  unsigned frame = ARRAY_SIZE(glide);
  unsigned menu_frame = ARRAY_SIZE(glide);
  int direction = 1;
  int lit = -1;
  uint32_t since = 0, last_marks = 0, last_pad_header = 0;
  for (unsigned tick = 0;; tick++) {
    sample_speed();
    slap_events();
    if (touch) gt_service(finger_down || tracking);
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
    // Keep the touch map stable until release. Do not wake a sleeping panel.
    bool live = feed_live();
    if (!finger_down && feed != live) {
      feed = live;
      if (!page_available(page, feed)) page = PAGE_HOME;
      frame = menu_frame = ARRAY_SIZE(glide);
      lit = -1;
      if (!ambient) {
        if (menu) draw_menu(0);
        else redraw(touch);
      }
    }
    int i = touch ? tap() : -1;
    if (i == 28) save_light();
    if (i == 35) save_prefs();
    uint32_t idle = k_uptime_get_32() - (uint32_t)atomic_get(&activity);
    unsigned sleep_ms = minutes[prefs.timeout] * 60000u;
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
    if (request || show || pet || open || rotation) {
      if (finger_down) cancel_touch = true;
      i = -1;
      atomic_set(&activity, k_uptime_get_32());
      idle = 0;
    }
    bool screen_off = sleep_ms && idle >= sleep_ms;
    if (!finger_down && (screen_off || (idle_display && idle >= ambient_delay(sleep_ms)))) {
      if (!ambient) {
        stop_pad();
        frame = menu_frame = ARRAY_SIZE(glide);
        lit = -1;
        box(0, 0, PANEL_W, PANEL_H, BG);
      }
      if (idle_display && (!ambient || tick % 25 == 0)) ambient_view();
      ambient = true;
      backlight(screen_off ? 0 : MIN(8, brightness));
      notify_agents(true);
      present();
      k_msleep(16);
      continue;
    }
    if (ambient) {
      ambient = false;
      if (menu) draw_menu(0);
      else redraw(touch);
    }
    if (i == 10 || rotation) {
      stop_pad();
      frame = ARRAY_SIZE(glide);
      if (rotation >= 16) {
        set_angles(rotation - 16);
      } else {
        turn = i == 10 ? next_angle(turn, angles_enabled) : (rotation - 1) % 4;
        if (i == 10 || rotation > 4)
          settings_save_one("panel/rotation", &turn, 1);
      }
      lit = -1;
      i = -1;
      idle = 0;
      atomic_set(&activity, k_uptime_get_32());
      redraw(touch);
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
    if (i == 9) {
      cycle_light();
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
        menu_action(20);
      } else if (i == 7 || i == 8) {
        menu = menu_step(menu, i == 7);
        if (menu == 1) i = 33;
      } else if (i >= 20) {
        menu_action(i);
      }
      if (previous_menu != menu || rotation) {
        direction = menu_index(menu) > menu_index(previous_menu) ? 1 : -1;
        slide_start = k_uptime_get_32();
        menu_frame=previous_menu && menu && !prefs.still && !rotation ? 0 : ARRAY_SIZE(glide);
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
        if (i == 19 && display_settings() && !open && !rotation) {
          light_card();
        } else if (open || i >= 14 || rotation || previous_menu!=menu) {
          draw_menu(0);
        } else if ((is_diagnostic(menu) || menu == 5 || menu == 9 || menu == STATUS_MENU) && k_uptime_get_32() - stats_stamp >= 1000) {
          if (menu == 9) power_view(); else if (menu == STATUS_MENU) status_view(); else stats_view();
        }
        notify_agents(false);
        present();
        k_msleep(10);
        continue;
      }
      i = -1;
    }
    if (lit >= 0 && (i >= 0 || k_uptime_get_32() - since >= 100)) {
      highlight(lit, lit == 1 ? AMBER : TILE);
      lit = -1;
    }
    if (i == 7 || i == 8 || request || i == 11 || i == 12 || show || i == 13 ||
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
      if (pet)
        silver = pet == 2;
      else if (i == 13)
        silver = !silver;
      lit = -1;
      frame = ARRAY_SIZE(glide);
      if (!page_only) {
        redraw(touch);
      } else if (!prefs.still && page != old_page && (page == next || page == prev)) {
        direction = page == next ? 1 : -1;
        slide_start = k_uptime_get_32();
        frame = 0;
      } else {
        redraw_middle(0);
      }
    } else if (tray && i >= 0 && i < 6 && usb_ready()) {
      uint32_t code = actions[i];
      lit = i;
      since = k_uptime_get_32();
      highlight(i, MINT);
      raise_zmk_keycode_state_changed_from_encoded(code, true, k_uptime_get());
      present(); // Show feedback during the USB key hold.
      k_msleep(16);
      raise_zmk_keycode_state_changed_from_encoded(code, false, k_uptime_get());
    }
    uint32_t start = k_uptime_get_32();
    if (frame < ARRAY_SIZE(glide)) {
      frame = MIN(ARRAY_SIZE(glide)-1, MAX(frame, (start-slide_start)/17));
      redraw_middle(direction * glide[frame++]);
    }
    else if (page == PAGE_PAD && marks_changed && (!mark_count || start - last_marks >= 16)) {
      pad_marks();
      last_marks = start;
    } else if (page == PAGE_PAD) {
      // Keep header work independent of the faster input loop.
      if (start - last_pad_header >= 80) {
        refresh(0);
        last_pad_header = start;
      }
    } else if ((page == PAGE_HOME && footer_rolling) || tick % 8 == 0 || page == PAGE_TYPING || page == PAGE_LAYERS)
      refresh(0);
    notify_agents(false);
    present();
    if (frame < ARRAY_SIZE(glide)) {
      uint32_t elapsed = k_uptime_get_32() - start;
      k_msleep(elapsed < 17 ? 17 - elapsed : 1);
    } else if (touch && !menu && page == PAGE_PAD) {
      // Retry pending USB edges promptly, even just after the last lift.
      k_msleep(finger_down || pending.count || release_pending ? 1 : 2);
    } else {
      k_msleep(finger_down ? 4 : 10);
    }
  }
}
K_THREAD_DEFINE(panel_thread, 4096, panel, NULL, NULL, NULL, 10, 0, 1000);
