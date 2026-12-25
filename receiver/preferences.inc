static bool save_error;
static uint8_t idle_display = 1;
static int load_agents(const char *key, size_t len, settings_read_cb read,
                       void *arg, void *unused) {
  uint8_t mask;
  if ((!key || !*key) && len == 1 && read(arg, &mask, 1) == 1 && mask <= SHOW_ALL)
    atomic_set(&local_providers, mask);
  return 0;
}
static int load_usage_mode(const char *key, size_t len, settings_read_cb read,
                           void *arg, void *unused) {
  uint8_t mode;
  if ((!key || !*key) && len == 1 && read(arg, &mode, 1) == 1 && mode < MODE_LOADING)
    atomic_set(&usage_mode, mode);
  return 0;
}
static int load_idle_display(const char *key, size_t len, settings_read_cb read,
                             void *arg, void *unused) {
  uint8_t enabled;
  if ((!key || !*key) && len == 1 && read(arg, &enabled, 1) == 1 && enabled <= 1)
    idle_display = enabled;
  return 0;
}
static uint8_t angles_enabled = 15;
static int load_angles(const char *key, size_t len, settings_read_cb read,
                       void *arg, void *unused) {
  uint8_t mask;
  if ((!key || !*key) && len == 1 && read(arg, &mask, 1) == 1 && valid_angles(mask))
    angles_enabled = mask;
  return 0;
}
static void set_angles(uint8_t mask) {
  if (!valid_angles(mask)) return;
  save_error = settings_save_one("panel/angles", &mask, 1) != 0;
  if (save_error) return;
  angles_enabled = mask;
  if (!(mask & BIT(turn))) {
    turn = next_angle(turn, mask);
    save_error = settings_save_one("panel/rotation", &turn, 1) != 0;
  }
}
static int load_prefs(const char *key, size_t len, settings_read_cb read,
                      void *arg, void *unused) {
  struct preferences p;
  if ((!key || !*key) && len == sizeof p && read(arg, &p, len) == sizeof p &&
      prefs_valid(p))
    prefs = p;
  return 0;
}
static void save_prefs(void) {
  save_error = settings_save_one("panel/display1", &prefs, sizeof prefs) != 0;
}
static int load_light(const char *key, size_t len, settings_read_cb read, void *arg, void *unused) {
  uint8_t value;
  if ((!key || !*key) && len == 1 && read(arg, &value, 1) == 1 && value >= 5 && value <= 100)
    brightness = value;
  return 0;
}
static void save_light(void) {
  save_error = settings_save_one("panel/light1", &brightness, 1) != 0;
}
static void cycle_light(void) {
  brightness = brightness > 55 ? 55 : brightness > 20 ? 20 : 100;
  save_light();
}
// Stepped corners keep the buttons in the same pixel style as Hearth.
static void soft_tile(int x, int y, int w, int h, int color) {
  box(x + 5, y, w - 10, h, color);
  for (int side = 0; side < 2; side++) {
    box(x + (side ? w - 5 : 2), y + 2, 3, h - 4, color);
    box(x + (side ? w - 2 : 0), y + 5, 2, h - 10, color);
  }
}
enum { DISPLAY_MENU = 11, PAD_MENU, STATUS_MENU, AGENTS_MENU = 15 };
static bool display_settings(void) { return menu == DISPLAY_MENU; }
#include "adaptive.h"
extern atomic_t power_mode;
// The top-level list is a viewport, never a carousel of detail screens.
static int category_scroll;
static int row_height(void) { return TALL ? 72 : 54; }
static int scroll_limit(void) { return 6 * row_height() - (PANEL_H - 48); }
static bool scroll_to(int offset) {
  int next = MAX(0, MIN(offset, scroll_limit()));
  if (next == category_scroll) return false;
  category_scroll = next;
  return true;
}
static bool speed_hit(int x, int y) {
  return menu == PAD_MENU && !settings_edge(x) && x < PANEL_W-24 &&
         abs(y - speed_y(TALL)) <= 25;
}
static int angle_pitch(void) { return TALL ? 154 : 76; }
static int angle_width(void) { return PANEL_W/2 - 14; }
static int angle_top(void) { return TALL ? 78 : 47; }
static int angle_button(void) { return TALL ? 404 : 210; }
static int settings_hit(int x, int y) {
  if (menu == 14 && x >= PANEL_W-(TALL ? 124 : 232) &&
      y >= (TALL ? 304 : 178) && y < (TALL ? 344 : 198)) return 26;
  if (menu == 3 && y >= 44) {
    if (y >= angle_button() && y < angle_button()+50 && x >= 12 && x < PANEL_W-12) return 26;
    int col = x >= PANEL_W/2, local = x - 10 - col*(PANEL_W/2 - 2);
    int row = y - angle_top();
    if (local < 0 || local >= angle_width() || row < 0 || row >= 2*angle_pitch() ||
        row % angle_pitch() >= angle_pitch()-6) return -1;
    return 21 + col + 2*(row/angle_pitch());
  }
  if (menu == PAD_MENU && y >= 44) {
    int top = TALL ? 104 : 69;
    if (y >= top && y < top + (TALL ? 58 : 42) && x >= 16 && x < PANEL_W-16)
      return x < PANEL_W/2 ? 21 : 22;
    return -1;
  }
  if (menu == 1 && y >= 44) {
    if (y < 48 || x < 10 || x >= PANEL_W - 12) return -1;
    int offset = y - 48 + category_scroll;
    return offset % row_height() < row_height() - 4 ? 21 + offset / row_height() : -1;
  }
  int hit = menu_hit(TALL, x, y, menu == 2 && !feed);
  if (menu == 9 && hit == 25) {
    if (atomic_get(&power_mode) != ADAPTIVE) return -1;
    return x < 62 ? 30 : x >= (TALL ? 210 : 184) ? 31 : -1;
  }
  return hit;
}
static void light_card(void) {
  int y = TALL ? 56 : 48, w = TALL ? 252 : 226;
  char value[8];
  snprintk(value, sizeof value, "%u%%", brightness);
  soft_tile(10, y, w, TALL ? 64 : 66, TILE);
  text(24, y + 9, "BRIGHTNESS", 2, DIM);
  text(10 + w - 14 - 12 * (int)strlen(value), y + 9, value, 2, AMBER);
  int x = light_x(TALL, brightness), cy = y + 44;
  box(30, cy - 2, light_span(TALL), 5, DIM);
  if (x > 30) box(30, cy - 2, x - 30, 5, AMBER);
  box(x - 7, cy - 6, 15, 13, AMBER);
  box(x - 5, cy - 8, 11, 17, AMBER);
  box(x - 2, cy - 4, 5, 9, TILE);
}
static unsigned visible_pages(void) {
  unsigned n = 0;
  for (int i = 0; i < PAGE_COUNT; i++)
    n += page_available(i, feed) && !(prefs.hidden & BIT(i));
  return n;
}
enum card_kind { READOUT, OPEN_PAGE, CYCLE_VALUE, CHOICE, SELECTED };
static void menu_card(int n, const char *label, const char *value, int color,
                      enum card_kind kind) {
  int pitch = menu_pitch(TALL, menu == 2 && !feed), w = TALL ? 252 : 226;
  int x = !TALL && (n & 1) ? 244 : 10;
  int y = (TALL ? 56 : 48) + (TALL ? n : n / 2) * pitch;
  int cy = y + (pitch - 6) / 2, cx = x + w - 24;
  soft_tile(x, y, w, pitch - 6, kind == READOUT ? BG : TILE);
  if (kind == SELECTED) box(x + 4, cy - 15, 3, 30, MINT);
  text(x + 14, cy - 20, label, 2, DIM);
  text(x + 14, cy + 5, value, 2, color);
  if (kind == READOUT) return;
  if (kind == CHOICE || kind == SELECTED) {
    for (int j = -10; j <= 10; j++) {
      int outer = 10;
      while (outer * outer + j * j > 100) outer--;
      box(cx - outer, cy + j, 2 * outer + 1, 1, kind == SELECTED ? MINT : DIM);
      if (abs(j) <= 8) {
        int inner = 8;
        while (inner * inner + j * j > 64) inner--;
        box(cx - inner, cy + j, 2 * inner + 1, 1, TILE);
      }
      if (kind == SELECTED && abs(j) <= 5) {
        int dot = 5;
        while (dot * dot + j * j > 25) dot--;
        box(cx - dot, cy + j, 2 * dot + 1, 1, MINT);
      }
    }
    return;
  }
  for (int j = -4; j <= 4; j++) {
    if (kind == OPEN_PAGE)
      box(cx + 4 - 2 * abs(j), cy + 2 * j, 4, 2, AMBER);
    else {
      box(cx + 2 * j, cy - 12 + 2 * abs(j), 2, 4, AMBER);
      box(cx + 2 * j, cy + 8 - 2 * abs(j), 2, 4, AMBER);
    }
  }
}
static void toggle_card(int n, const char *label, bool on) {
  int pitch = menu_pitch(TALL, menu == 2 && !feed), w = TALL ? 252 : 226;
  int x = !TALL && (n & 1) ? 244 : 10;
  int y = (TALL ? 56 : 48) + (TALL ? n : n / 2) * pitch;
  soft_tile(x, y, w, pitch - 6, TILE);
  int cy = y + (pitch - 6) / 2;
  text(x + 14, cy - 7, label, 2, on ? INK : DIM);
  int left = x + w - 70;
  for (int j = -14; j <= 14; j++) {
    int r = 14;
    while (r * r + j * j > 196)
      r--;
    box(left + 14 - r, cy + j, 27 + 2 * r, 1, on ? MINT : SKY);
    if (abs(j) <= 10) {
      r = 10;
      while (r * r + j * j > 100)
        r--;
      box(left + (on ? 40 : 14) - r, cy + j, 1 + 2 * r, 1, on ? BG : INK);
    }
  }
}
#include "nerds.inc"
static void set_pad(bool native, unsigned speed) {
  stop_pad();
  native_pad = native;
  sensitivity = speed;
  uint8_t value = speed + (native ? 0 : 3);
  save_error = settings_save_one("panel/pad1", &value, 1) != 0;
}
static void change_pad(bool mode) {
  set_pad(mode ? !native_pad : native_pad, mode ? sensitivity : (sensitivity + 1) % 3);
}

extern atomic_t power_mode, power_ack[2];
extern void panel_profile_changed(void);
extern unsigned panel_half_policy(unsigned mode);
extern void panel_set_latency(unsigned latency);
atomic_t power_request, power_receipt;
extern atomic_t adaptive_seconds, dynamic_half[2];
atomic_t sleep_request, sleep_receipt;
static void save_sleep(uint32_t seconds) {
  if (!valid_sleep(seconds)) return;
  save_error = settings_save_one("panel/halfsec", &seconds, sizeof seconds) != 0;
  if (!save_error) {
    atomic_set(&adaptive_seconds, seconds);
    panel_profile_changed();
  }
}
static void step_sleep(bool longer) {
  if (atomic_get(&power_mode) != ADAPTIVE) return;
  static const unsigned choices[] = {30,60,120,300,600,900,1800,2700,3600,5400,7200,
                                     10800,14400,21600,28800,43200,86400};
  unsigned seconds = atomic_get(&adaptive_seconds);
  if (longer && !seconds) return;
  unsigned next = 0;
  for (unsigned i = 0; i < ARRAY_SIZE(choices); i++) {
    if (longer && choices[i] > seconds) { next = choices[i]; break; }
    if (!longer && (!seconds || choices[i] < seconds)) next = choices[i];
  }
  if (longer || next) save_sleep(next);
}
static void timer_card(unsigned sec) {
  int w = TALL ? 252 : 226, cy = TALL ? 368 : 225;
  char value[18];
  if (!sec) snprintk(value, sizeof value, "NEVER");
  else if (!(sec % 3600)) snprintk(value, sizeof value, "%u HR", sec / 3600);
  else if (!(sec % 60)) snprintk(value, sizeof value, "%u MIN", sec / 60);
  else snprintk(value, sizeof value, "%u SEC", sec);
  soft_tile(10, cy - 32, w, 64, TILE);
  text(10 + w/2 - 60, cy - 19, "DEEP SLEEP", 2, DIM);
  text(10 + w/2 - 6*(int)strlen(value), cy + 5, value, 2, AMBER);
  for (int i = 0; i < 2; ++i) {
    int x = i ? 10 + w - 27 : 37;
    int color = (i ? sec != 0 : sec != 30) ? AMBER : DIM;
    soft_tile(x - 19, cy - 22, 38, 44, BG);
    box(x - 9, cy - 2, 18, 4, color);
    if (i) box(x - 2, cy - 9, 4, 18, color);
  }
}
static void set_policy(uint8_t mode, bool save) {
  if (mode < 1 || mode > ADAPTIVE) return;
  if (save && (save_error = settings_save_one("panel/power1", &mode, 1) != 0)) return;
  atomic_set(&power_mode, mode);
  if (mode != ADAPTIVE) panel_set_latency(mode == 1 ? 30 : 60);
  panel_profile_changed();
}
static int load_policy(const char *key, size_t len, settings_read_cb read, void *arg, void *unused) {
  uint8_t mode;
  if ((!key || !*key) && len == 1 && read(arg, &mode, 1) == 1) set_policy(mode, false);
  return 0;
}
static void power_view(void) {
  static const char *const names[] = {"PERFORMANCE", "BALANCED", "ENDURANCE", "ADAPTIVE"};
  static const char *const times[] = {"ALWAYS AWAKE", "SLEEP 60 MIN", "SLEEP 15 MIN", "AUTO TIMER"};
  int mode = atomic_get(&power_mode);
  for (int i = 0; i < 4; i++) {
    bool chosen = mode == i + 1;
    const char *label = times[i];
    if (chosen && mode == ADAPTIVE) {
      extern bool panel_fixed_skip(void);
      unsigned target = panel_latency();
      label = panel_half_policy(mode) == 3 ? "SLEEP ARMED" :
          panel_fixed_skip() ? "FIXED 120" : target == 30 ? "ACTIVE  30" : target == 60 ? "ECO  60" : "LIGHT 120";
    }
    menu_card(i, names[i], label, chosen ? MINT : INK, chosen ? SELECTED : CHOICE);
  }
  char status[18];
  if (mode == ADAPTIVE) timer_card(atomic_get(&adaptive_seconds));
  else menu_card(4, "DEEP SLEEP", times[mode - 1], DIM, READOUT);
  mode = panel_half_policy(mode);
  const char *side[2];
  for (int i = 0; i < 2; i++) {
    int ack = atomic_get(&power_ack[i]);
    side[i] = !(panel_links() & BIT(i)) ? (panel_sleeping(i) ? "ZZZ" : "OFF") : ack < 0 ? "ERR" :
              ack != mode ? "WAIT" : atomic_get(&dynamic_half[i]) ? "V2" : "V1";
  }
  snprintk(status, sizeof status, "L %s R %s", side[0], side[1]);
  menu_card(5, "HALVES", status, INK, READOUT);
  stats_stamp = k_uptime_get_32();
}
// Keep USB menu IDs stable. Diagnostics and rotation are nested, not categories.
static const uint8_t categories[] = {1, DISPLAY_MENU, 2, PAD_MENU, 9, 5, STATUS_MENU};
static const uint8_t diagnostics[] = {4, 10, 14, 6, 7, 8};
static bool is_diagnostic(unsigned id) {
  return id == 4 || (id >= 6 && id <= 8) || id == 10 || id == 14;
}
static unsigned menu_index(unsigned id) {
  if (id == 3) return 2;
  for (unsigned i = 0; i < ARRAY_SIZE(categories); i++) if (categories[i] == id) return i;
  for (unsigned i = 0; i < ARRAY_SIZE(diagnostics); i++)
    if (diagnostics[i] == id) return ARRAY_SIZE(categories) + i;
  return 0;
}
static unsigned menu_step(unsigned id, bool next) {
  if (id == 1) {
    scroll_to(category_scroll + (next ? 2 : -2) * row_height());
    return id;
  }
  if (!is_diagnostic(id)) return id;
  unsigned pos = menu_index(id) - ARRAY_SIZE(categories);
  if (next && pos + 1 < ARRAY_SIZE(diagnostics)) pos++;
  else if (!next && pos) pos--;
  return diagnostics[pos];
}
static void category_list(void) {
  static const char *const names[] = {"DISPLAY", "PAGES", "TOUCHPAD", "POWER", "BATTERY", "STATUS"};
  // 9x9 pixel icons, expanded to match the type scale.
  static const uint16_t icons[][9] = {
    {16,146,56,68,325,68,56,146,16}, {124,0,254,0,511,257,257,257,511},
    {511,257,257,257,257,511,273,273,511}, {16,84,146,273,273,257,130,68,56},
    {0,0,254,130,443,130,254,0,0}, {0,0,0,384,384,432,432,438,438}
  };
  scroll_to(category_scroll);
  int h = row_height();
  for (int i = 0; i < 6; i++) {
    int top = 48 + i*h - category_scroll, cy = top + h/2 - 2;
    if (top >= PANEL_H || top + h <= 48) continue;
    soft_tile(10, top, PANEL_W - 22, h - 4, TILE);
    int tint = i < 2 ? AMBER : i == 2 || i == 5 ? INK : MINT;
    for (int j = 0; j < 9; j++) for (int k = 0; k < 9; k++)
      if (icons[i][j] & BIT(k)) box(26 + k*2, cy - 9 + j*2, 2, 2, tint);
    text(62, cy - 7, names[i], 2, INK);
    for (int j = -4; j <= 4; j++) box(PANEL_W - 32 - 2*abs(j), cy + j*2, 4, 2, DIM);
  }
  if (scroll_limit()) {
    int view = PANEL_H - 48, thumb = view * view / (6*h);
    box(PANEL_W - 7, 48 + category_scroll * (view-thumb)/scroll_limit(), 3, thumb, DIM);
  }
  // Mask any partial first row behind the fixed toolbar.
  box(0, 0, PANEL_W, 48, BG);
}
static const char *const pad_speeds[] = {"80%", "100%", "120%"};
static void pad_options(void) {
  int w = PANEL_W, top = TALL ? 104 : 69, h = TALL ? 58 : 42;
  text(22, top - (TALL ? 32 : 21), "INPUT MODE", 2, DIM);
  soft_tile(16, top, w - 32, h, TILE);
  for (int i = 0; i < 2; i++) {
    int x = 16 + i*(w/2 - 16), span = w/2 - 16;
    bool selected = i == !native_pad;
    if (selected) soft_tile(x+4, top+4, span-8, h-8, MINT);
    text(x + span/2 - (i ? 30 : 36), top + h/2 - 7, i ? "MOUSE" : "NATIVE", 2, selected ? BG : INK);
  }
  int y = speed_y(TALL);
  soft_tile(16, y-47, w-32, 96, TILE);
  text(30, y-35, "SPEED", 2, DIM);
  text(w-30-12*(int)strlen(pad_speeds[sensitivity]), y-35, pad_speeds[sensitivity], 2, AMBER);
  int x = 42 + (w-84)*sensitivity/2;
  box(42,y-2,w-84,4,DIM);
  if (x > 42) box(42,y-2,x-42,4,AMBER);
  for (int i = 0; i < 3; i++) {
    int cx = 42 + (w-84)*i/2;
    box(cx-3,y-4,6,8,i <= sensitivity ? AMBER : DIM);
  }
  soft_tile(x-10,y-10,20,20,AMBER);
  box(x-2,y-5,4,10,TILE);
  text(30,y+22,"SLOW",2,DIM);
  text(w-78,y+22,"FAST",2,DIM);
  int hint = TALL ? 385 : 243;
  text(w/2-72,hint,"3 FINGER TAP",2,MINT);
  if (TALL) text(w/2-96,hint+26,"TO OPEN TOUCHPAD",2,DIM);
}
static void status_view(void) {
  unsigned links = panel_links();
  for (int i = 0; i < 2; i++) {
    bool ready = (links & BIT(i)) && atomic_get(&key_sub[i]) == 1;
    menu_card(i, i ? "RIGHT HALF" : "LEFT HALF", ready ? "READY" :
              panel_sleeping(i) ? "ASLEEP" : (links & BIT(i)) ? "CONNECTING" : "OFFLINE",
              ready ? MINT : DIM, READOUT);
  }
  menu_card(2, "USB", usb_ready() ? "READY" : "OFFLINE", INK, READOUT);
  menu_card(3, "COMPANION", feed ? "ONLINE" : "OFFLINE", INK, READOUT);
  menu_card(4, "AGENTS", "SETTINGS", MINT, OPEN_PAGE);
  menu_card(5, "STATS FOR NERDS", "DIAGNOSTICS", AMBER, OPEN_PAGE);
  stats_stamp = k_uptime_get_32();
}
static void agent_options(void) {
  static const char *const modes[] = {"AUTO + TAP", "TAP ONLY", "AUTO ONLY", "LOADING"};
  static const char *const labels[] = {"HERDR", "CLAUDE", "CODEX"};
  for (int i = 0; i < 3; i++) {
    if (feed && !(atomic_get(&host_providers) & BIT(i)))
      menu_card(i, labels[i], "HOST OFF", DIM, READOUT);
    else
      toggle_card(i, labels[i], atomic_get(&local_providers) & BIT(i));
  }
  if (visible_agents() & SHOW_CODEX)
    menu_card(3, "CODEX REFRESH", modes[atomic_get(&usage_mode)], MINT, CYCLE_VALUE);
}
static void timeout_card(void) {
  int y = TALL ? 196 : 120, w = TALL ? 252 : 226, cy = y+44;
  char value[12];
  snprintk(value, sizeof value, "%u MIN", minutes[prefs.timeout]);
  const char *label = minutes[prefs.timeout] ? value : "NEVER";
  soft_tile(10,y,w,TALL ? 64 : 66,TILE);
  text(24,y+9,"SCREEN OFF",2,DIM);
  text(10+w-14-12*(int)strlen(label),y+9,label,2,AMBER);
  int span = light_span(TALL), index = 0;
  while (index < 4 && timeout_steps[index] != prefs.timeout) index++;
  box(30,cy-2,span,5,DIM);
  if (index) box(30,cy-2,span*index/4,5,AMBER);
  for (int j=0; j<5; j++) box(27+span*j/4,cy-4,6,9,j<=index ? AMBER : DIM);
  int cx = 30 + span*index/4;
  soft_tile(cx-8,cy-9,17,19,AMBER);
  box(cx-2,cy-4,5,9,TILE);
}
static const char *const angles[] = {"0 DEG", "90 DEG", "180 DEG", "270 DEG"};
static void angle_view(void) {
  if (TALL) text(16, 51, "ENABLED ANGLES", 2, DIM);
  for (int n=0; n<4; n++) {
    int w=angle_width(), h=angle_pitch()-6;
    int x=10+(n%2)*(PANEL_W/2-2), y=angle_top()+(n/2)*angle_pitch();
    bool on = angles_enabled & BIT(n);
    int tint = on ? MINT : DIM;
    soft_tile(x,y,w,h,n == turn ? AMBER : TILE);
    if (n == turn) soft_tile(x+2,y+2,w-4,h-4,TILE);
    int cx=x+(TALL ? w/2 : 46), cy=y+(TALL ? 64 : h/2);
    int a=(n&1) ? 14 : 25, b=(n&1) ? 25 : 14;
    soft_tile(cx-a,cy-b,2*a,2*b,tint);
    box(cx-a+3,cy-b+3,2*a-6,2*b-6,BG);
    // The short bar follows the top edge of the rotated UI.
    if (n&1) box(cx+(n==1 ? a-8 : -a+5),cy-7,3,14,tint);
    else box(cx-7,cy+(n==0 ? -b+5 : b-8),14,3,tint);
    int label_x = TALL ? cx-6*(int)strlen(angles[n]) : x+84;
    text(label_x,TALL ? y+h-34 : cy-7,angles[n],2,on ? INK : DIM);
    if (n == turn) {
      int bx = TALL ? x+8 : x+84, by = TALL ? y+10 : y+49;
      soft_tile(bx,by,58,15,AMBER);
      text(bx+8,by+4,"CURRENT",1,BG);
    }
    int check = x+w-28;
    box(check,y+12,16,16,tint); box(check+2,y+14,12,12,TILE);
    if (on) box(check+4,y+16,8,8,MINT);
  }
  char label[22];
  snprintk(label,sizeof label,"ROTATE TO %s",angles[next_angle(turn,angles_enabled)]);
  soft_tile(12,angle_button(),PANEL_W-24,50,TILE);
  text(PANEL_W/2-6*(int)strlen(label),angle_button()+18,label,2,AMBER);
}
static void draw_menu(int dx) {
  box(0, 0, PANEL_W, PANEL_H, BG);
  if (menu == 1) {
    content_dx = dx;
    category_list();
    content_dx = 0;
  }
  bool diag = is_diagnostic(menu);
  const char *title = save_error && !diag && menu != 5 && menu != STATUS_MENU ? "SAVE ERROR" :
      diag ? "STATS FOR NERDS" : menu == 1 ? "SETTINGS" : menu == 2 ? "SWIPE PAGES" :
      menu == 3 ? "ROTATION" : menu == 5 ? "BATTERY" : menu == 9 ? "HALF POWER" :
      menu == DISPLAY_MENU ? "DISPLAY" : menu == PAD_MENU ? "TOUCHPAD" : menu == AGENTS_MENU ? "AGENTS" : "STATUS";
  text(TALL && diag ? 4 : 12, 14, title, 2, INK);
  soft_tile(PANEL_W - 86, 4, 76, 32, AMBER);
  text(PANEL_W - 72, 13, menu > 1 ? "BACK" : "DONE", 2, BG);
  if (menu == 1) return;
  if (diag) for (int k = 0; k < (int)ARRAY_SIZE(diagnostics); k++)
    box(PANEL_W/2 - 46 + k*16, 39, 12, 3, menu == diagnostics[k] ? AMBER : SKY);
  content_dx = dx;
  if (menu == STATUS_MENU) status_view();
  else if (menu == AGENTS_MENU) agent_options();
  else if (menu == PAD_MENU) pad_options();
  else if (menu == 9) power_view();
  else if (diag || menu == 5) stats_view();
  if (menu != 2 && menu != 3 && menu != DISPLAY_MENU) { content_dx = 0; return; }
  if (menu == 2) {
    static const char *const names[] = {"HOME",   "AGENTS", "SYSTEM",
                                        "LAYERS", "TYPING", "TOUCHPAD"};
    for (unsigned i = 0; i < page_count(feed); i++) {
      int id = page_at(i, feed);
      bool hidden = prefs.hidden & BIT(id);
      if (id == PAGE_HOME)
        menu_card(i, "HOME", "ALWAYS ON", DIM, READOUT);
      else
        toggle_card(i, names[id], !hidden);
    }
    content_dx = 0;
    return;
  }
  if (menu == 3) { angle_view(); content_dx = 0; return; }
  static const char *const themes[] = {"HEARTH", "FJORD", "PLUM"};
  light_card();
  menu_card(1, "ROTATION", angles[turn], INK, OPEN_PAGE);
  timeout_card();
  menu_card(3, "THEME", themes[prefs.theme], MINT, CYCLE_VALUE);
  toggle_card(4, "ANIMATION", !prefs.still);
  toggle_card(5, "IDLE DISPLAY", idle_display);
  content_dx = 0;
}
static void menu_action(int i) {
  if (i == 20) {
    menu = (is_diagnostic(menu) || menu == AGENTS_MENU) ? STATUS_MENU : menu == 3 ? DISPLAY_MENU : menu > 1 ? 1 : 0;
    return;
  }
  if (menu == 9 && (i == 30 || i == 31)) step_sleep(i == 31);
  if (i < 21 || i > 26) return;
  if (menu == 1) { menu = categories[i - 20]; return; }
  if (menu == 14 && i == 26) { lat_run(!lat_remaining()); return; }
  if (menu == STATUS_MENU && i == 25) { menu = AGENTS_MENU; return; }
  if (menu == AGENTS_MENU && i <= 23) {
    unsigned bit = BIT(i - 21);
    if (feed && !(atomic_get(&host_providers) & bit)) return;
    uint8_t mask = atomic_get(&local_providers) ^ bit;
    save_error = settings_save_one("panel/agents1", &mask, 1) != 0;
    if (!save_error) {
      atomic_set(&local_providers, mask);
      atomic_set(&usage_tap, 0);
    }
    return;
  }
  if (menu == AGENTS_MENU && i == 24 && (visible_agents() & SHOW_CODEX)) {
    uint8_t mode = (atomic_get(&usage_mode) + 1) % MODE_LOADING;
    save_error = settings_save_one("panel/usage1", &mode, 1) != 0;
    if (!save_error) {
      atomic_set(&usage_mode, mode);
      atomic_set(&usage_tap, 0);
    }
    return;
  }
  if (menu == STATUS_MENU && i == 26) { menu = diagnostics[0]; return; }
  if (menu == PAD_MENU) {
    if (i <= 22 && native_pad != (i == 21)) set_pad(i == 21, sensitivity);
    if (i >= 23 && i <= 25) set_pad(native_pad, i - 23);
    return;
  }
  if (menu == 9 && i <= 24) set_policy(i - 20, true);
  if (menu >= 4 && menu != DISPLAY_MENU) return;
  if (menu == 3) {
    if (i >= 21 && i <= 24)
      set_angles(angles_enabled ^ BIT(i - 21));
    else if (i == 26) {
      turn = next_angle(turn, angles_enabled);
      save_error = settings_save_one("panel/rotation", &turn, 1) != 0;
    }
    return;
  }
  if (menu == 2) {
    unsigned id = page_at(i - 21, feed);
    if (id == PAGE_HOME) return;
    prefs.hidden ^= BIT(id);
    if (prefs.hidden & BIT(page))
      page = PAGE_HOME;
  } else
    switch (i) {
    case 21:
      cycle_light();
      return;
    case 22:
      menu = 3;
      return;
    case 23:
      return; // the slider saves on release
    case 24:
      prefs.theme = (prefs.theme + 1) % 3;
      memset(cache.valid, 0, sizeof cache.valid);
      break;
    case 25:
      prefs.still ^= 1;
      break;
    case 26: {
      uint8_t enabled = !idle_display;
      save_error = settings_save_one("panel/ambient1", &enabled, 1) != 0;
      if (!save_error) idle_display = enabled;
      return;
    }
    default:
      return;
    }
  save_prefs();
}
