// Host fixtures replace hardware only. All composition is compiled from
// receiver/.
#include <assert.h>
#include <time.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define BIT(i) (1u << (i))
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#define MAX(a, b) ((a) > (b) ? (a) : (b))
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define snprintk snprintf
#define MT_SLOTS 5
typedef int32_t atomic_t;
#define atomic_get(p) (*(p))
static int atomic_set(atomic_t *v, int x) {
  int old = *v;
  *v = x;
  return old;
}
static uint32_t now = 600000;
static uint32_t k_uptime_get_32(void) { return now; }
static int64_t k_uptime_get(void) { return now; }
static int layer, mods, levels[] = {84, 72};
static unsigned links = 3, asleep;
bool panel_sleeping(unsigned i) { return asleep & (1u << i); }
static int zmk_keymap_highest_layer_active(void) { return layer; }
static int zmk_hid_get_explicit_mods(void) { return mods; }
static bool usb_ready(void) { return true; }
bool panel_fixed_skip(void) { return false; }
unsigned panel_links(void) { return links; }
int panel_battery(unsigned side) { return levels[side == 2]; }
int panel_signal(int i) { return i ? -53 : -45; }
#include "dashboard_state.h"
static atomic_t usage_mode, usage_active, usage_tap;
static atomic_t host_providers = SHOW_ALL, local_providers = SHOW_ALL;
static bool usage_hidden; // View only; leave companion polling and saved settings alone.
static unsigned visible_agents(void) { return host_providers & local_providers; }
static uint8_t sample[DASHBOARD_BYTES] = {1, 3, 1, 0, 1, 0, 0, 1, 0,  0,  1,
                             0, 0, 2, 1, 0, 0, 0, 0, 18, 42, 22};
static void sample_usage(void) {
  // Claude: weekly and three hours. Codex: weekly only, no session slot.
  const uint8_t rows[] = {1, 96, 39, 32, 24, 21, 180, 0, 76, 80, 0,
                          96, 39, 8, 84, 1, 0, 0, 0, 0, 0};
  memcpy(sample + USAGE_VERSION, rows, sizeof rows);
  usage_active = sample[USAGE_BUSY] = 1;
  sample[CODEX_BANK] = 1; // Synthetic, explicitly empty bank.
}
void panel_host(uint8_t *dst) { memcpy(dst, sample, sizeof sample); }
static const char *fixture_card = "";
void panel_card(char *dst) { strcpy(dst, fixture_card); }
atomic_t agent_stamp, page_request, clock_data, clock_stamp,
    agent_bits = 1, key_sub[2] = {1, 1};
#include "orientation.h"
#include "preferences.h"
#include "theme.h"
static bool tray, silver, feed = true, marks_changed, native_pad = true;
static unsigned page, menu, mark_count, sensitivity = 1;
static uint8_t turn;
#define TALL (turn & 1)
static struct preferences prefs;
static struct {
  int x, y;
} marks[MT_SLOTS];
static atomic_t presses, beats;
#include "paws.h"
static struct paw_event paw_queue[64];
static unsigned paw_head, paw_tail;
static bool paw_overflow;
bool panel_paw(struct paw_event *event) {
  if (paw_head == paw_tail) {
    if (!paw_overflow) return false;
    paw_overflow = false;
    *event = (struct paw_event){.key = PAW_LOST};
    return true;
  }
  *event = paw_queue[paw_tail++ % 64];
  return true;
}
static void press(int key, bool down) {
  if (paw_head - paw_tail == 64) { paw_overflow = true; return; }
  paw_queue[paw_head++ % 64] = (struct paw_event){now, key, down};
}
#include "canvas.inc"
#include "controls.inc"
#include "pages.inc"
#include "tall.inc"
#include "views.inc"
typedef int (*settings_read_cb)(void *, void *, size_t);
#define settings_save_one(...) 0
atomic_t adaptive_seconds = 1800, dynamic_half[2] = {1,1};
atomic_t power_mode = 1, power_ack[2] = {1, 1}, frames[2],
         link_timing[2] = {6 | (30 << 16), 6 | (30 << 16)}, remembered[2],
         presses_by_side[2], transfer_us, transfer_count;
unsigned panel_latency(void) { return 30; }
unsigned panel_mv(unsigned side) { return side == 1 ? 4020 : 3950; }
#include "../receiver/latency.h"
static bool timing_active;
void lat_run(bool on) { timing_active = on; }
unsigned lat_remaining(void) { return timing_active ? 60 : 0; }
void lat_read(unsigned stream, struct lat_summary *out, uint16_t *error) {
  *out = (struct lat_summary){128,12,8,18,28,44};
  if (stream == LAT_RIGHT) out->count = 0;
  *error = 78;
}
int panel_counter(unsigned index) { return 0; }
void panel_set_latency(unsigned value) {}
void panel_profile_changed(void) {}
unsigned panel_half_policy(unsigned mode) { return mode == 4 ? 2 : mode; }
static unsigned skipped_batches;
atomic_t secure_ms[2] = {35, 38}, discover_ms[2] = {60, 140}, subscribe_ms[2] = {18, 29};
atomic_t connect_ms[2] = {195, 220}, ready_ms[2] = {308, 427}, timing_requests[2], timing_rc[2];
static atomic_t activity;
static void stop_pad(void) { mark_count = 0; }
#include "preferences.inc"
#include "shell.inc"
#include "idle.inc"
static uint8_t lcd[sizeof pixels];
static unsigned windows, bursts, packed, hashes;
static void send(int x, int y, int w, int h) {
  assert(x >= 0 && y >= 0 && x + w <= 480 && y + h <= 272 && w % 16 == 0 &&
         h % 8 == 0);
  windows++;
  bursts += ((w + 31) / 32) * h;
  packed += w * h / 32;
  for (int j = y; j < y + h; j++)
    memcpy(lcd + j * 240 + x / 2, pixels + j * 240 + x / 2, w / 2);
}
static void flush(void) {
  for (int i = 0; i < TILE_ROWS; i++)
    hashes += __builtin_popcount(cache.touched[i]);
  present_tiles(&cache, pixels, send);
  assert(!memcmp(lcd, pixels, sizeof pixels));
}
static int hour = 21, ambient;
static void paint(void) {
  clock_data = (12 << 19) | (22 << 14) | (1 << 11) | (hour * 60 + 7);
  clock_stamp = agent_stamp = feed ? now : 0;
  if (ambient) {
    box(0, 0, PANEL_W, PANEL_H, BG);
    ambient_view();
  } else if (menu)
    draw_menu(0);
  else
    redraw(true);
  flush();
}
static void rgb(uint8_t *dst) {
  for (int y = 0; y < PANEL_H; y++)
    for (int x = 0; x < PANEL_W; x++) {
      int a = x, b = y, w = 1, h = 1;
      native_rect(turn, &a, &b, &w, &h);
      unsigned v =
          display_color((pixels[b * 240 + a / 2] >> ((a & 1) * 4)) & 15);
      *dst++ = (v >> 11) * 255 / 31;
      *dst++ = ((v >> 5) & 63) * 255 / 63;
      *dst++ = (v & 31) * 255 / 31;
    }
}
static void init(void) {
  battery_init(&history);
  wpm = 58;
  for (int i = 0; i < BAT_COLUMNS; i++) {
    history.plot[0][i] = 99 - i / 6;
    history.plot[1][i] = 95 - i / 4;
  }
}
#ifdef HEADLESS
static unsigned scenes;
static uint64_t digest = 14695981039346656037ULL;
static void check(void) {
  paint();
  unsigned prior = windows;
  paint();
  assert(prior == windows);
  for (size_t i = 0; i < sizeof pixels; i++)
    digest = (digest ^ pixels[i]) * 1099511628211ULL;
  for (int i = 0; i < 16; i++)
    digest = (digest ^ display_color(i)) * 1099511628211ULL;
  scenes++;
}
// Shunya: one frame at `now`. Nothing outside her box may change.
static uint8_t before[sizeof pixels];
static int cat_left, cat_top;
static void cat_frame(void) {
  memcpy(before, pixels, sizeof pixels);
  slap_events();
  refresh(0);
  flush();
  int wx = TALL ? 64 : 59, wy = TALL ? 52 : tray ? 54 : 86;  // the WPM readout
  for (int y = 0; y < PANEL_H; y++)
    for (int x = 0; x < PANEL_W; x++) {
      if (x >= cat_left && x < cat_left + 190 && y >= cat_top && y < cat_top + 142)
        continue;
      if (x >= wx && x < wx + 144 && y >= wy && y < wy + 80) continue;
      int a = x, b = y, w = 1, h = 1;
      native_rect(turn, &a, &b, &w, &h);
      int at = b * 240 + a / 2;
      assert(!((before[at] ^ pixels[at]) & (15 << ((a & 1) * 4))));
    }
}
static bool same(const uint8_t *image) {
  return !memcmp(image, pixels, sizeof pixels);
}
static void cat_reset(void) {
  memset(&play, 0, sizeof play);
  now = 600000 + 3700 * 26 * 10;  // eyes open, tail still
  press(0, true); press(0, false); slap_events();
  now += 3700 * 26 / 13 + 400;
}
static void cat_suite(void) {
  for (int i = 0; i < GSHIFT; i++) {
    cat_reset();
    slap_key(slap_keys[i], true, 100);
    slap_key(24, true, 150); slap_key(53, true, 160);
    slap_watch(1500); assert(!play.game);
    slap_key(slap_keys[i], false, 1510);
    slap_key(slap_keys[i], true, 1520);
    slap_watch(2220); assert(!play.game);
    slap_key(slap_keys[(i+1)%GSHIFT], true, 2221);
    slap_watch(2221); assert(play.game);
  }
  for (int gap = 3000; gap <= 3001; gap++) {
    cat_reset();
    slap_key(14, true, 10); slap_key(14, false, 20);
    slap_key(25, true, 10 + gap);
    slap_watch(709 + gap); assert(!play.game);
    slap_watch(710 + gap); assert(play.game == (gap == 3000));
  }
  cat_reset();
  static uint8_t rest[sizeof pixels], hit[sizeof pixels], nap[sizeof pixels];
  page = PAGE_TYPING;
  menu = ambient = 0;
  for (turn = 0; turn < 4; turn++) for (int t = 0; t < 2; t++) for (int coat = 0; coat < 2; coat++) {
    tray = t;
    silver = coat;
    cat_left = (TALL ? 146 : t ? 394 : 362) - 105;
    cat_top = (TALL ? (t ? 147 : 210) : t ? 49 : 62) - 10;
    // The page dots and tray must stay clear of her box.
    assert(cat_left >= 0 && cat_left + 190 <= PANEL_W && cat_top >= 39);
    assert(cat_left >= PANEL_W / 2 + 48 || cat_top + 142 <= CONTENT_END - 22);
    cat_reset();
    paint();
    memcpy(rest, pixels, sizeof pixels);
    for (int key = 0; key < 58; key++) {
      uint32_t t0 = now;
      press(key, true);
      cat_frame();
      assert(!same(rest));        // the very first frame is the slap
      memcpy(hit, pixels, sizeof pixels);
      for (int age = 5; age < 340; age += 5) {
        now = t0 + age;
        if (age == 90) press(key, false);
        cat_frame();
        if (age == 100) assert(!same(hit));
      }
      play.run = play.moves = 0;  // one key at a time, never a game
      now = t0 + 3700 * 26;       // same phase of blink and tail
      play.hit[0].stamp = play.hit[1].stamp = now - 1500;
      cat_frame();
      assert(same(rest));
    }
    // A stalled panel drops the release, then resets held animation state.
    press(14, true);
    for (int i = 1; i < 64; i++) press(16, false);
    press(14, false);
    assert(paw_overflow);
    cat_frame();
    assert(!play.held && !paw_overflow);
    // Ordinary typing never gears up. WASD, shift and space do.
    for (int i = 0; i < 60; i++) {
      press((i * 7) % 36, true); press((i * 7) % 36, false);
      now += 90;
      cat_frame();
      assert(!play.game);
    }
    static const int moves[] = {14, 25, 53, 27, 14, 24, 25, 14, 27, 26};
    now += 4000;
    for (int i = 0; i < 10; i++) {
      press(moves[i], true);
      for (int j = 0; j < 9; j++) { now += 17; cat_frame(); }
      press(moves[i], false);
    }
    assert(play.game);
    paint();
    // A half that disconnects while holding a key must not leave it stuck.
    press(14, true); cat_frame(); assert(play.held);
    press(PAW_LOST, false); cat_frame(); assert(!play.held);
    for (int i = 0; i < 3; i++) { press(16, true); press(16, false); }
    cat_frame();
    assert(!play.game);
    // Asleep she is still between breaths, and any key wakes her at once.
    now += 25000;
    cat_frame();
    memcpy(nap, pixels, sizeof pixels);
    unsigned quiet = windows;
    now += 1;
    cat_frame();
    assert(quiet == windows && same(nap));
    press(30, true);
    cat_frame();
    assert(!same(nap));
  }
  memset(&play, 0, sizeof play);
  tray = silver = false;
}
static void suite(void) {
  for (turn = 0; turn < 4; turn++) {
    menu = 1;
    assert(settings_back(8,48,5));
    assert(settings_back(30,80,0));
    assert(settings_back(54,32,10));
    assert(settings_back(PANEL_W/2,80,10));
    assert(!settings_back(PANEL_W/2,30,10));
    assert(!settings_back(PANEL_W-5,-60,0));
    assert(!settings_back(8,48,50));
    assert(!timeout_hit(TALL,12,TALL ? 240 : 164));
    menu = 3;
    for (int i=0;i<4;i++)
      assert(settings_hit(40+(i%2)*(PANEL_W/2-2),angle_top()+32+(i/2)*angle_pitch()) == 21+i);
    assert(settings_hit(100,angle_button()+25) == 26);
    for (int i=0; i<5; i++) {
      int x = 30 + light_span(TALL)*i/4;
      assert(timeout_hit(TALL,x,TALL ? 240 : 164));
      assert(timeout_at(TALL,x) == timeout_steps[i]);
    }
    menu = PAD_MENU;
    for (int i = 0; i < 3; i++) {
      int x = 42 + (PANEL_W-84)*i/2;
      assert(speed_hit(x,speed_y(TALL)) && speed_at(PANEL_W,x) == i);
    }
    assert(!speed_hit(PANEL_W-8, speed_y(TALL)));
    menu = 1;
    menu_action(28); assert(menu == 1); // brightness release
    scroll_to(0);
    assert(settings_hit(100, 65) == 21 && menu_step(1,true) == 1);
    assert(category_scroll == scroll_limit());
    menu_action(settings_hit(100, PANEL_H - 22));
    assert(menu == STATUS_MENU && menu_step(menu, true) == STATUS_MENU);
    menu_action(26); assert(menu == 4 && menu_step(4, false) == 4);
    menu_action(20); assert(menu == STATUS_MENU);
    menu_action(20);
    assert(category_scroll == scroll_limit());
    menu_action(24); assert(menu == 9);
    int y = TALL ? 368 : 225;
    assert(settings_hit(37, y) == -1);
    power_mode = ADAPTIVE;
    int minus = settings_hit(37,y), plus = settings_hit(TALL ? 235 : 209,y);
    assert(minus == 30 && plus == 31 && settings_hit(120,y) == -1);
    adaptive_seconds = 7200;
    menu_action(minus); assert(adaptive_seconds == 5400);
    menu_action(plus); assert(adaptive_seconds == 7200);
    adaptive_seconds = 30; menu_action(minus); assert(adaptive_seconds == 30);
    adaptive_seconds = 86400; menu_action(plus); assert(!adaptive_seconds);
    menu_action(plus); assert(!adaptive_seconds);
    menu_action(minus); assert(adaptive_seconds == 86400);
    adaptive_seconds = 1800; power_mode = 1;
  }
  turn = 0;
  menu = 1;
  menu_action(21); assert(menu == DISPLAY_MENU);
  menu_action(22); assert(menu == 3);
  menu_action(20); assert(menu == DISPLAY_MENU);
  menu_action(26); assert(!idle_display);
  menu_action(26); assert(idle_display);
  menu_action(20); assert(menu == 1);
  menu_action(23); assert(menu == PAD_MENU);
  menu_action(22); assert(!native_pad);
  menu_action(21); assert(native_pad);
  menu_action(20); assert(menu == 1 && menu_step(menu, false) == 1);
  for (unsigned i = 1; i < ARRAY_SIZE(categories); i++) {
    menu = 1;
    menu_action(20 + i);
    assert(menu == categories[i] && menu_step(menu, true) == menu && menu_step(menu, false) == menu);
    menu_action(20); assert(menu == 1);
  }
  scroll_to(0);
  menu = 14;
  stats_view(); assert(!timing_active);
  menu_action(settings_hit(PANEL_W-65,stats_y(6)+10)); assert(timing_active);
  menu_action(26); assert(!timing_active);
  assert(menu_step(10,true) == 14 && menu_step(14,false) == 10);
  assert(menu_step(8, true) == 8 && menu_step(4,true) == 10);
  for (turn = 0; turn < 4; turn++)
    for (prefs.theme = 0; prefs.theme < 3; prefs.theme++)
      for (int f = 0; f < 2; f++)
        for (int t = 0; t < 2; t++) {
          feed = f;
          tray = t;
          page = menu = ambient = 0;
          for (hour = 0; hour < 24; hour++)
            check();
          hour = 21;
          for (page = 0; page < PAGE_COUNT; page++)
            if (page_available(page, feed)) {
              check();
              static const int offsets[] = {16, 9, 4, 1, 0};
              for (int j = 0; j < 5; j++) {
                redraw_middle(offsets[j]);
                flush();
              }
              unsigned prior = windows;
              paint();
              assert(prior == windows);
            }
          page = 0;
          for (menu = 1; menu <= STATUS_MENU; menu++)
            check();
          menu = 0;
          ambient = 1;
          check();
        }
  printf("%u scenes %016llx | tiles %u windows %u FIFO %u -> %u\n", scenes,
         (unsigned long long)digest, hashes, windows, bursts, packed);
  // Extra sleep fixtures leave the normal scene golden digest unchanged.
  static uint8_t offline[sizeof pixels];
  prefs.theme = 0;
  menu = ambient = 0;
  feed = 1;
  usage_active = 1;
  menu = STATUS_MENU;
  menu_action(25); assert(menu == AGENTS_MENU);
  for (turn = 0; turn < 4; turn++) {
    paint();
    host_providers = SHOW_CLAUDE;
    paint();
    host_providers = SHOW_ALL;
  }
  for (int i = 0; i < 3; i++) {
    menu_action(21+i); assert(visible_agents() == (SHOW_ALL ^ (1u << i)));
    menu_action(21+i); assert(visible_agents() == SHOW_ALL);
  }
  host_providers = SHOW_CLAUDE;
  menu_action(23); assert(local_providers == SHOW_ALL && visible_agents() == SHOW_CLAUDE);
  host_providers = SHOW_ALL;
  menu_action(24); assert(usage_mode == MANUAL_ONLY);
  menu_action(24); assert(usage_mode == AUTO_ONLY);
  menu_action(24); assert(usage_mode == AUTO_TAP);
  menu_action(20); assert(menu == STATUS_MENU);
  usage_active = menu = 0;
  page = PAGE_AGENTS;
  for (turn = 0; turn < 4; turn++) {
    for (int t = 0; t < 2; t++) {
      tray = t;
      paint();
      // Exercise the long CPU ACTIVE label beside the bank in portrait.
      uint8_t sessions = sample[13], activity = sample[18];
      if (TALL) { sample[13] = 0; sample[18] = 2; paint(); }
      for (int step = 0; step < 8; step++) {
        memcpy(offline, pixels, sizeof pixels);
        if (step == 0) sample_usage();
        if (step == 1) sample[USAGE_VERSION + 3] = 100;
        if (step == 2) memset(sample + USAGE_VERSION + 1, 0, 2 * USAGE_PAIR);
        // One usable reset, overflow, then empty and unavailable must look identical.
        if (step == 3) sample[CODEX_BANK] = 2;
        if (step == 4) sample[CODEX_BANK] = 101;
        if (step == 5) sample[CODEX_BANK] = 1;
        if (step == 6) sample[CODEX_BANK] = 0;
        if (step == 7) usage_active = sample[USAGE_BUSY] = sample[USAGE_VERSION] = 0;
        refresh(0);
        assert((memcmp(offline, pixels, sizeof pixels) == 0) == (step == 6));
        memcpy(offline, pixels, sizeof pixels);
        paint();
        assert(!memcmp(offline, pixels, sizeof pixels));
        if (step == 0 || step == 4 || step == 7) {
          for (int mask = 0; mask <= SHOW_ALL; mask++) {
            local_providers = mask;
            refresh(0);
            memcpy(offline, pixels, sizeof pixels);
            paint();
            assert(!memcmp(offline, pixels, sizeof pixels));
            if (step == 0 && (mask & (SHOW_CLAUDE | SHOW_CODEX))) {
              usage_hidden = true;
              refresh(0);
              assert(memcmp(offline, pixels, sizeof pixels));
              static uint8_t compact[sizeof pixels];
              memcpy(compact, pixels, sizeof pixels);
              sample[USAGE_VERSION] = 0;
              usage_hidden = false;
              paint(); // Compact view must match a feed without usage.
              assert(!memcmp(compact, pixels, sizeof pixels));
              sample[USAGE_VERSION] = 1;
              refresh(0);
              assert(!memcmp(offline, pixels, sizeof pixels));
            }
          }
        }
      }
      sample[13] = sessions;
      sample[18] = activity;
    }
  }
  page = PAGE_HOME;
  agent_bits = 2;
  for (turn = 0; turn < 4; turn++) {
    paint();
    const char *cards[] = {"TRACK", "ARTIST", ">YOUTUBE:SHORT", ">YOUTUBE:NEXT",
        ">YT MUSIC:TRACK", ">SPOTIFY:TRACK", ">TWITCH:TRACK", ">MEDIA:TRACK",
        ">ABCDEFGHI:1234567890123456789012345678901234", ""};
    for (unsigned c = 0; c < ARRAY_SIZE(cards); c++) {
      memcpy(offline, pixels, sizeof pixels);
      fixture_card = cards[c];
      refresh(0);
      assert(footer_rolling && !memcmp(offline, pixels, sizeof pixels));
      now += 128;
      refresh(0);
      assert(footer_rolling && !footer_clip && memcmp(offline, pixels, sizeof pixels));
      now += 128;
      refresh(0);
      assert(!footer_rolling);
      memcpy(offline, pixels, sizeof pixels);
      paint();
      assert(!memcmp(offline, pixels, sizeof pixels));
    }
    prefs.still = 1;
    fixture_card = "TRACK";
    refresh(0);
    assert(!footer_rolling);
    prefs.still = 0;
    agent_bits = 3;
    refresh(0);
    assert(!footer_rolling);
    fixture_card = "";
    agent_bits = 2;
  }
  cat_suite();
  turn = 0;
  page = PAGE_HOME;
  // The media tray must never move or replace a single header pixel.
  page = menu = ambient = 0;
  for (turn = 0; turn < 4; turn++) {
    tray = 0;
    paint();
    memcpy(offline, pixels, sizeof pixels);
    tray = 1;
    paint();
    for (int y = 0; y < 39; y++) for (int x = 0; x < PANEL_W; x++) {
      int a = x, b = y, w = 1, h = 1;
      native_rect(turn, &a, &b, &w, &h);
      int at = b * 240 + a / 2;
      assert(!((offline[at] ^ pixels[at]) & (15 << ((a & 1) * 4))));
    }
  }
  for (turn = 0; turn < 4; turn++) {
    menu = DISPLAY_MENU;
    ambient = 0;
    for (brightness = 5; brightness <= 100; brightness += 5) {
      light_card();
      flush();
      paint();
    }
  }
  brightness = 100;
  feed = tray = links = 0;
  page = 0;
  for (turn = 0; turn < 4; turn++) {
    for (int view = 0; view < 4; view++) {
      menu = view == 1 ? 5 : view == 2 ? 9 : 0;
      ambient = view == 3;
      asleep = 0;
      paint();
      memcpy(offline, pixels, sizeof pixels);
      for (asleep = 1; asleep <= 3; asleep++) {
        paint();
        assert(memcmp(offline, pixels, sizeof pixels));
      }
    }
  }
}
int main(int argc, char **argv) {
  init();
  if (argc == 2 && !strcmp(argv[1], "bench")) {
    // CPU time, including composition, dirty detection and simulated LCD copy.
    clock_t start = clock();
    for (unsigned i = 0; i < 6000; i++) {
      turn = (i / PAGE_COUNT) % 4;
      page = i % PAGE_COUNT;
      tray = (i / (4 * PAGE_COUNT)) % 2;
      paint();
    }
    printf("6000 redraws: %.2f ms (%u windows)\n",
           (clock() - start) * 1000.0 / CLOCKS_PER_SEC, windows);
    return 0;
  }
  if (argc == 1) {
    suite();
    return 0;
  }
  if (argc != 8) {
    fprintf(stderr,
            "page(0..5) angle theme(0..2) hour tray feed menu(0..9,10=idle,11=timing,12=latency)\n");
    return 2;
  }
  int v[7];
  for (int i = 0; i < 7; i++) {
    char *end;
    long n = strtol(argv[i + 1], &end, 10);
    if (*end || end == argv[i + 1] || n < 0 ||
        n > (int[]){5, 270, 2, 23, 1, 1, 11}[i])
      return 2;
    v[i] = n;
  }
  if (v[1] % 90)
    return 2;
  page = v[0];
  turn = v[1] / 90;
  prefs.theme = v[2];
  hour = v[3];
  tray = v[4];
  feed = v[5];
  menu = v[6];
  ambient = menu == 10;
  if (menu == 11) menu = 10;
  if (menu == 12) menu = 14;
  if (!page_available(page, feed))
    page = 0;
  if (getenv("SHUNIU_SIM_USAGE")) sample_usage();
  static uint8_t image[480 * 272 * 3];
  paint();
  rgb(image);
  printf("P6\n%d %d\n255\n", PANEL_W, PANEL_H);
  return fwrite(image, sizeof image, 1, stdout) != 1;
}
#else
void sim_init(void) {
  init();
  if (getenv("SHUNIU_SIM_USAGE")) sample_usage();
  paint();
}
int sim_width(void) { return PANEL_W; }
static unsigned slide;
static int direction;
void sim_input(int key, int x, int y) {
  static bool edge_down, speed_down, list_down;
  static int list_y, list_offset;
  static int edge_x, edge_y;
  if (key == 0 && menu && !ambient) {
    speed_down = speed_hit(x,y);
    bool slider = speed_down || (display_settings() && !settings_edge(x) &&
                  (light_hit(TALL,x,y) || timeout_hit(TALL,x,y)));
    edge_down = !slider && (!is_diagnostic(menu) || x < 72);
    edge_x = x; edge_y = y;
  }
  if (edge_down && key >= 0 && key <= 2) {
    if (key == 1 && menu == 1 && abs(y-edge_y) >= 14 && abs(y-edge_y) > abs(x-edge_x)) {
      edge_down = false;
      list_down = true;
      list_y = edge_y; list_offset = category_scroll;
      scroll_to(list_offset+list_y-y); paint(); return;
    }
    if (key == 2) {
      edge_down = false;
      if (settings_back(edge_x,x-edge_x,y-edge_y)) menu_action(20);
      else if (abs(x-edge_x)<15 && abs(y-edge_y)<15) menu_action(settings_hit(x,y));
      paint();
    }
    return;
  }
  if (speed_down && key >= 0 && key <= 2) {
    sensitivity = speed_at(PANEL_W,x);
    if (key == 2) speed_down = false;
    paint(); return;
  }
  if (list_down && (key == 1 || key == 2)) {
    if (menu == 1) scroll_to(list_offset + list_y - y);
    if (key == 2) list_down = false;
    paint(); return;
  }
  static bool timeout_drag;
  if (key == 0) timeout_drag = !ambient && display_settings() && timeout_hit(TALL,x,y);
  if (key == 2 || !display_settings()) timeout_drag = false;
  if (timeout_drag && (key == 0 || key == 1)) {
    prefs.timeout = timeout_at(TALL,x); paint(); return;
  }
  static bool light_drag;
  if (key == 0) light_drag = !ambient && display_settings() && light_hit(TALL, x, y);
  if (key == 2 || !display_settings()) light_drag = false;
  if (light_drag && (key == 0 || key == 1)) {
    brightness = light_value(TALL, x);
    paint();
    return;
  }
  if (key == '>' || key == '<') {
    direction = key == '>' ? 1 : -1;
    if (menu)
      menu = menu_step(menu, direction == 1);
    else {
      page = adjacent(direction == 1);
      slide = prefs.still ? 0 : 5;
    }
  } else if (key == 'r')
    turn = next_angle(turn, angles_enabled);
  else if (key == 't') {
    prefs.theme = (prefs.theme + 1) % 3;
    memset(cache.valid, 0, sizeof cache.valid);
  } else if (key == 'b')
    levels[0] = (levels[0] + 90) % 101;
  else if (key == 'l')
    layer = (layer + 1) % 3;
  else if (key == 'h')
    hour = (hour + 1) % 24;
  else if (key == 's')
    menu = menu ? 0 : 1;
  else if (key == 'a')
    ambient = !ambient;
  else if (key == 'f') {
    feed = !feed;
    if (!page_available(page, feed))
      page = 0;
  } else if (key == 'g') {
    agent_bits = (agent_bits + 1) % 4;
    sample[2] = agent_bits == 1;
    sample[3] = agent_bits == 2;
    sample[4] = agent_bits == 3;
  } else if (key == 'p')
    silver = !silver;
  else if (key == ' ')
    tray = !tray;
  else if (key >= '1' && key <= '6') {
    if (page_available(key - '1', feed)) {
      page = key - '1';
      menu = ambient = 0;
    }
  } else if (key == 'z' || key == 'x') {
    press(key == 'x' ? 30 : 16, true);
    press(key == 'x' ? 30 : 16, false);
    presses++;
  } else if (key == 0) {
    if (ambient)
      ambient = 0;
    else if (menu) {
      int hit = settings_hit(x, y);
      if (hit >= 20)
        menu_action(hit);
    } else {
      int hit = dashboard_hit(TALL, x, y, tray, page == PAGE_TYPING);
      if (hit == 14)
        menu = 1;
      if (hit == 13)
        silver = !silver;
      if (hit == 11 || hit == 12)
        tray = hit == 11;
      if (hit == 9)
        page = 0;
    }
  } else if (key == 1 && page == PAGE_PAD) {
    mark_count = 1;
    marks[0].x = x;
    marks[0].y = y;
    pad_marks();
    flush();
    return;
  } else if (key == 2) {
    mark_count = 0;
    if (page == PAGE_PAD)
      pad_marks();
    flush();
    return;
  }
  if (slide && key != '<' && key != '>')
    slide = 0;
  if (!slide)
    paint();
}
void sim_frame(uint32_t time, uint8_t *dst) {
  now = 600000 + time;
  slap_events();
  if (feed)
    clock_stamp = now;
  if (slide) {
    static const int steps[] = {0, 1, 4, 9, 16};
    redraw_middle(direction * steps[--slide]);
  } else if (!menu && !ambient) {
    if (presses || page == PAGE_TYPING)
      sample_speed();
    refresh(0);
  }
  flush();
  rgb(dst);
}
#endif
