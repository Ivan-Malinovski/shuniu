static int load_timer(const char *key, size_t len, settings_read_cb read,
                      void *arg, void *unused) {
  // Older settings contain minutes only. Default their seconds to zero.
  struct focus_options o = {0};
  if ((!key || !*key) &&
      (len == sizeof o ||
       len == offsetof(struct focus_options, preset_seconds)) &&
      read(arg, &o, len) == (int)len && focus_valid(o))
    timer_configure(o);
  return 0;
}
static void timer_settings(void) {
  if (menu == TIMER_OPTIONS) {
    static const char *const labels[] = {"AUTO BREAK", "AUTO FOCUS",
                                         "IDLE TIMER", "MUTE AGENTS",
                                         "DESKTOP",    "FULL SCREEN"};
    for (int i = 0; i < (int)ARRAY_SIZE(labels); i++)
      toggle_card(i, labels[i], timer_prefs.flags & BIT(i));
    return;
  }
  static const char *const labels[] = {"FOCUS", "SHORT BREAK", "LONG BREAK",
                                       "ROUNDS"};
  unsigned values[] = {timer_prefs.work, timer_prefs.short_rest,
                       timer_prefs.long_rest, timer_prefs.rounds};
  for (int i = 0; i < 4; i++) {
    char value[16];
    snprintk(value, sizeof value, i == 3 ? "%u" : "%u MIN", values[i]);
    menu_card(i, labels[i], value, MINT, CYCLE_VALUE);
  }
  menu_card(4, "OPTIONS", "AUTO AND ALERTS", INK, OPEN_PAGE);
}
static void save_timer(struct focus_options o) {
  save_error = settings_save_one("panel/timer1", &o, sizeof o) != 0;
  if (!save_error)
    timer_configure(o);
}
static void timer_option(int i) {
  if (i < 21 || i > (menu == TIMER_OPTIONS ? 26 : 25))
    return;
  struct focus_options o = timer_prefs;
  if (menu == TIMER_OPTIONS)
    o.flags ^= BIT(i - 21);
  else if (i == 25) {
    menu = TIMER_OPTIONS;
    return;
  } else if (i == 24)
    o.rounds = 1 + o.rounds % 8;
  else {
    uint8_t *v = i == 21 ? &o.work : i == 22 ? &o.short_rest : &o.long_rest;
    static const uint8_t choices[] = {1,  3,  5,  10, 15, 20, 25, 30,
                                      35, 40, 45, 50, 55, 60, 75, 90};
    unsigned n = 0;
    while (n < ARRAY_SIZE(choices) && choices[n] <= *v)
      n++;
    *v = choices[n % ARRAY_SIZE(choices)];
  }
  save_timer(o);
}
// A negative pointer draws the same controls used for hit testing.
struct timer_ui {
  int px, py, hit;
};
static void timer_control(struct timer_ui *ui, int action, int x, int y, int w,
                          int h, const char *label, int ink, int bg) {
  if (ui->px < 0) {
    if (bg != BG)
      soft_tile(x, y, w, h, bg);
    text(x + w / 2 - 6 * (int)strlen(label), y + h / 2 - 7, label, 2, ink);
  } else if (ui->px >= x && ui->px < x + w && ui->py >= y && ui->py < y + h)
    ui->hit = action;
}
static void preset_row(struct timer_ui *ui) {
  int w = (PANEL_W - 36) / FT_PRESETS;
  for (int n = 0; n < FT_PRESETS; n++) {
    char label[8];
    unsigned minutes = timer_prefs.presets[n];
    unsigned seconds = timer_prefs.preset_seconds[n];
    int x = 10 + n * (w + 4), y = TALL ? 285 : 115;
    int duration = 60 * minutes + seconds;
    int ink = duration == timer_seconds ? MINT : INK;
    bool stacked = TALL && minutes && seconds;
    if (!minutes)
      snprintk(label, sizeof label, "%uS", seconds);
    else if (!seconds || stacked)
      snprintk(label, sizeof label, "%uM", minutes);
    else
      clock_text(label, duration);
    timer_control(ui, TIMER_PRESET + n, x, y, w, 61, stacked ? "" : label, ink,
                  TILE);
    if (stacked && ui->px < 0) {
      text(x + w / 2 - 6 * (int)strlen(label), y + 12, label, 2, ink);
      snprintk(label, sizeof label, "%uS", seconds);
      text(x + w / 2 - 6 * (int)strlen(label), y + 35, label, 2, ink);
    }
  }
}
static int timer_panel(int px, int py) {
  struct timer_ui ui = {px, py, -1};
  bool draw = px < 0, active = focus_active(countdown);
  bool pomo = active ? countdown.round != 0 : timer_pomo;
  int color = active ? timer_ink() : MINT;
  int cx = PANEL_W / 2, mid = TALL ? 211 : 122;
  int scale = TALL ? 5 : 8;
  char value[16];
  clock_text(value, active ? focus_left(countdown)
                    : pomo ? 60 * timer_prefs.work
                           : timer_seconds);
  if (!TALL) {
    // One header, one value, one primary action. Presets are a drill-down.
    timer_control(&ui, 20, 384, 0, 96, 48, "BACK", DIM, BG);
    if (!active && !pomo && picking_preset) {
      if (draw) {
        text(20, 17, "PRESETS", 2, INK);
        text(cx - 43, 65, value, 3, MINT);
        text(cx - 72, 209, "HOLD TO SAVE", 2, DIM);
      }
      preset_row(&ui);
      return ui.hit;
    }
    if (active && draw) {
      text(20, 17, timer_label(), 2, color);
      if (pomo)
        for (int n = 0; n < timer_prefs.rounds; n++)
          box(110 + 11 * n, 21, 6, 6, n < countdown.round ? color : SKY);
    }
  }
  if (!active) {
    if (TALL) {
      timer_control(&ui, TIMER_SINGLE, 10, 48, 123, 61, "TIMER",
                    pomo ? INK : MINT, pomo ? BG : TILE);
      timer_control(&ui, TIMER_POMO, 139, 48, 123, 61, "POMODORO",
                    pomo ? MINT : INK, pomo ? TILE : BG);
    } else {
      timer_control(&ui, TIMER_SINGLE, 0, 0, 100, 48, "TIMER",
                    pomo ? DIM : MINT, BG);
      timer_control(&ui, TIMER_POMO, 100, 0, 136, 48, "POMODORO",
                    pomo ? MINT : DIM, BG);
      if (draw)
        box(pomo ? 120 : 20, 39, pomo ? 94 : 58, 2, MINT);
    }
  }
  if (draw) {
    text(cx - 29 * scale / 2, mid - 7 * scale / 2, value, scale, color);
    if (TALL && (active || pomo)) {
      const char *phase = active ? timer_label() : "FOCUS";
      text(cx - 6 * (int)strlen(phase), 124, phase, 2, color);
    }
    if (pomo && (!active || TALL)) {
      if (active)
        snprintk(value, sizeof value, "ROUND %u", countdown.round);
      else
        snprintk(value, sizeof value, "%u + %u MIN", timer_prefs.work,
                 timer_prefs.short_rest);
      text(cx - 6 * (int)strlen(value), TALL ? 289 : 165, value, 2, DIM);
    }
  }
  if (!active && !pomo) {
    int w = TALL ? 46 : 68, x = TALL ? 10 : 24;
    // The two digit pairs each occupy 11 glyph pixels; include the gaps in
    // their touch targets, stopping at the edges of the +/- buttons.
    if (draw) {
      int left = cx - 29 * scale / 2 + (editing_seconds ? 18 * scale : 0);
      box(left, mid + 7 * scale / 2 + 7, 11 * scale, 3, MINT);
    } else if (px >= x + w && px < PANEL_W - x - w && py >= mid - 37 &&
               py < mid + 42) {
      ui.hit = px < cx ? TIMER_MINUTES : TIMER_SECONDS;
    }
    timer_control(&ui, TIMER_MINUS, x, mid - 30, w, 61, "-", INK, TILE);
    timer_control(&ui, TIMER_PLUS, PANEL_W - x - w, mid - 30, w, 61, "+", INK,
                  TILE);
    if (TALL)
      preset_row(&ui);
    else
      timer_control(&ui, TIMER_PICK, 338, 199, 136, 55, "PRESETS", DIM, BG);
  }
  const char *go = !active || countdown.waiting ? "START"
                   : countdown.deadline         ? "PAUSE"
                                                : "RESUME";
  bool empty = !active && !pomo && !timer_seconds;
  if (empty)
    color = SKY;
  if (TALL) {
    timer_control(&ui, empty ? -1 : TIMER_GO, 10, 391, active ? 123 : 252, 79,
                  go, BG, color);
    if (active)
      timer_control(&ui, TIMER_STOP, 139, 391, 123, 79, "CANCEL", AMBER, TILE);
    if (active && pomo)
      timer_control(&ui, TIMER_NEXT, 190, 48, 72, 44, "SKIP", INK, TILE);
  } else {
    timer_control(&ui, empty ? -1 : TIMER_GO, 150, 199, 180, 55, go, BG, color);
    if (active)
      timer_control(&ui, TIMER_STOP, 338, 199, 136, 55, "CANCEL", DIM, BG);
    if (active && pomo)
      timer_control(&ui, TIMER_NEXT, 6, 199, 136, 55, "SKIP", DIM, BG);
  }
  if (draw && save_error && !TALL)
    text(240, 17, "SAVE ERROR", 2, AMBER);
  return ui.hit;
}
static void timer_button(int i) {
  picking_preset = i == TIMER_PICK;
  if (i == TIMER_GO) {
    if (focus_active(countdown))
      timer_action(FT_TOGGLE, 0);
    else if (timer_pomo || timer_seconds)
      timer_action(timer_pomo ? FT_POMODORO : FT_START, timer_seconds);
    else
      return;
    menu = 0;
  } else if (i == TIMER_STOP) {
    timer_action(FT_CANCEL, 0);
    menu = 0;
  } else if (i == TIMER_NEXT)
    timer_action(FT_SKIP, 0);
  else if (i == TIMER_SINGLE || i == TIMER_POMO) {
    timer_pomo = i == TIMER_POMO;
    editing_seconds = false;
  } else if (i == TIMER_MINUTES || i == TIMER_SECONDS) {
    editing_seconds = i == TIMER_SECONDS;
  } else if (i >= TIMER_MINUS && i <= TIMER_UP) {
    int step = i <= TIMER_PLUS ? 1 : 5;
    if (i == TIMER_MINUS || i == TIMER_DOWN)
      step = -step;
    int minutes = timer_seconds / 60, seconds = timer_seconds % 60;
    if (editing_seconds)
      seconds = (seconds + step + 60) % 60;
    else
      minutes = MAX(0, MIN(99, minutes + step));
    timer_seconds = minutes * 60 + seconds;
  } else if (i >= TIMER_PRESET && i < TIMER_STORE) {
    int n = i - TIMER_PRESET;
    timer_seconds = 60 * timer_prefs.presets[n] + timer_prefs.preset_seconds[n];
    editing_seconds = false;
  } else if (i >= TIMER_STORE && i < TIMER_STORE + FT_PRESETS &&
             timer_seconds) {
    struct focus_options o = timer_prefs;
    o.presets[i - TIMER_STORE] = timer_seconds / 60;
    o.preset_seconds[i - TIMER_STORE] = timer_seconds % 60;
    save_timer(o);
  }
}

#include "celebration.inc"
