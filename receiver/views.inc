#include "themes/cabin.inc"
#include "paws.h"
#include "themes/pets.inc"

extern atomic_t clock_data, clock_stamp, agent_bits, key_sub[2];
#include "clock.h"
static int wpm;
static void sample_speed(void) {
  static int window[5], last = -1;
  int sec = k_uptime_get_32() / 1000;
  if (sec == last)
    return;
  for (int t = MAX(last + 1, sec - 4); t < sec; t++)
    window[t % 5] = 0;
  window[sec % 5] = atomic_set(&presses, 0);
  last = sec;
  int sum = 0;
  for (int i = 0; i < 5; i++)
    sum += window[i];
  wpm = MIN(999, (sum * 12 + 2) / 5);
}
static const char *layer_name(int l) {
#ifdef SHUNIU_CUSTOM_LAYOUT
  static char short_name[8];
  snprintk(short_name, sizeof(short_name), "%.7s", (unsigned)l < ARRAY_SIZE(layout_names) ? layout_names[l] : "LAYER");
  return short_name;
#else
  return l == 2 ? "SYMBOLS" : l == 1 ? "NAV" : "BASE";
#endif
}
// A negative value encodes elapsed minutes; wall time includes packed date bits.
static int display_time(void) {
  static uint32_t prior_stamp;
  static int64_t anchor;
  uint32_t stamp = atomic_get(&clock_stamp);
  int64_t now = k_uptime_get();
  if (!stamp) { prior_stamp = 0; return -1 - (int)(now / 60000); }
  // Extend the current host sample to 64 bits once. Do not treat it as a
  // new sync each time the lower half of uptime wraps around.
  if (stamp != prior_stamp) {
    prior_stamp = stamp;
    anchor = now - (uint32_t)(now - stamp);
  }
  return hold_time(atomic_get(&clock_data), now - anchor);
}
static void time_label(char *label, int now) {
  // Keep the label within the 12-character date field.
  unsigned days = MIN((unsigned)(-1 - now) / 1440, 9999u);
  if (days) snprintk(label, 16, "UPTIME %uD", days);
  else strcpy(label, "UPTIME");
}
extern void panel_card(char *dst);
struct footer_line {
  char card[46];
  int state, speed;
};
static bool footer_rolling;
// 20x14 pixel marks leave the full 34-character media line available.
static void media_mark(int x, int y, const char *name) {
  const int coral = palette[14];
  if (!strcmp(name, "YOUTUBE") || !strcmp(name, "YT MUSIC")) {
    bool music = name[1] == 'T';
    int inset = music ? 3 : 0;
    box(x + inset + 3, y, 14 - 2*inset, 14, coral);
    box(x + inset + 1, y + 1, 18 - 2*inset, 12, coral);
    box(x + inset, y + 3, 20 - 2*inset, 8, coral);
    if (music) {
      box(x + 6, y + 2, 8, 10, INK);
      box(x + 5, y + 4, 10, 6, INK);
      box(x + 7, y + 3, 6, 8, coral);
      box(x + 6, y + 5, 8, 4, coral);
    }
    for (int i = 0; i < (music ? 2 : 4); ++i)
      box(x + (music ? 9 : 8), y + (music ? 5 : 3) + i, 2*i + 1, (music ? 4 : 8) - 2*i, INK);
  } else if (!strcmp(name, "SPOTIFY")) {
    box(x + 6, y, 8, 14, MINT);
    box(x + 4, y + 1, 12, 12, MINT);
    box(x + 3, y + 3, 14, 8, MINT);
    for (int i = 0; i < 3; i++) {
      int row = y + 3 + 3*i;
      box(x + 5 + i, row + 1, 2, 1, BG);
      box(x + 7 + i, row, 5 - i, 1, BG);
      box(x + 12, row + 1, 3 - i, 1, BG);
    }
  } else if (!strcmp(name, "TWITCH")) {
    box(x + 3, y, 14, 10, DIM);
    box(x + 3, y + 10, 11, 2, DIM);
    box(x + 6, y + 12, 3, 2, DIM);
    box(x + 6, y + 2, 9, 7, BG);
    box(x + 8, y + 3, 2, 4, INK);
    box(x + 12, y + 3, 2, 4, INK);
  } else if (!strcmp(name, "SOUNDCLD") || !strcmp(name, "MEDIA")) {
    const int bars[] = {4, 8, 14, 6, 12, 8, 4};
    for (int i = 0; i < 7; i++)
      box(x + i*3, y + 7 - bars[i]/2, 2, bars[i], AMBER);
  } else {
    // Lettered mini-window for browsers and other players.
    box(x + 1, y + 2, 18, 11, TILE);
    box(x + 2, y + 1, 16, 2, DIM);
    box(x + 3, y + 1, 2, 1, AMBER);
    char tag[3] = {name[0], name[1], 0};
    text(x + 5, y + 4, tag, 1, INK);
  }
}
static void footer_draw(int y, const struct footer_line *line, bool mark) {
  if (line->card[0] == '>') {
    const char *source = line->card + 1;
    const char *sep = strchr(source, ':');
    if (!sep) return;
    char badge[10];
    int n = sep - source;
    if (n < 1 || n > 9) return;
    memcpy(badge, source, n);
    badge[n] = 0;
    if (mark) media_mark(10, y, badge);
    int x = 38;
    int scale = (int)strlen(sep + 1) * 12 <= PANEL_W - x ? 2 : 1;
    text(x, y + (scale == 1 ? 4 : 0), sep + 1, scale, MINT);
  } else if (line->card[0]) {
    text((PANEL_W - 12 * (int)strlen(line->card)) / 2, y, line->card, 2, MINT);
  } else {
    int state = line->state;
    static const char *const labels[] = {"HERDR", "HERDR", "HERDR RUN", "HERDR WAIT",
                                         "LINKING", "LEFT ONLY", "RIGHT ONLY", "BOTH READY", "SLEEPING"};
    int color = state == 8 ? DIM : state == 2 || state == 7 ? MINT : state >= 3 ? AMBER : DIM;
    box(10, y + 1, 10, 10, color);
    text(26, y, labels[state], 2, color);
    char buf[16];
    snprintk(buf, sizeof buf, "%d WPM", line->speed);
    text(PANEL_W - 12 - 12 * strlen(buf), y, buf, 2, INK);
  }
}
static void home_footer(int y, int state) {
  static struct footer_line prior, current;
  static uint32_t started;
  static int last_step;
  struct footer_line next = {.state = state, .speed = wpm};
  if (state >= 0 && state < 3) panel_card(next.card);
  bool changed = strcmp(current.card, next.card) != 0;
  bool status = !next.card[0] && (state != current.state || wpm != current.speed);
  uint32_t t = k_uptime_get_32();
  if (repaint || prefs.still || state < 0 || state >= 3) {
    if (!repaint && !changed && !status && !footer_rolling) return;
    footer_rolling = false;
  } else if (changed) {
    prior = current;
    started = t;
    last_step = -1;
    footer_rolling = true;
  } else if (!status && !footer_rolling) return;
  current = next;
  if (footer_rolling && t - started < 256) {
    // Integer smoothstep; late frames skip to their elapsed position.
    unsigned u = t - started;
    int step = (u * u * (768 - 2 * u) + 524288) >> 20;
    if (step == last_step && !status) return;
    last_step = step;
    // Anchor the mark across continuations, including an artist change.
    const char *sep = prior.card[0] == '>' ? strchr(prior.card, ':') : NULL;
    bool hold = sep && !strncmp(prior.card, current.card, sep - prior.card + 1);
    int left = hold ? 38 : 0;
    box(left, y - 1, PANEL_W - left, 16, BG);
    clip_top = y - 1;
    clip_bottom = clip_top + 16;
    footer_draw(y - step, &prior, !hold);
    footer_draw(y + 16 - step, &current, !hold);
    clip_top = clip_bottom = 0;
  } else {
    footer_rolling = false;
    box(0, y - 1, PANEL_W, 16, BG);
    footer_draw(y, &current, true);
  }
}
static void home_view(void) {
  static int last_clock;
  static unsigned last_timer;
  static const char *const days[] = {"MON", "TUE", "WED", "THU",
                                     "FRI", "SAT", "SUN"};
  static const char *const months[] = {"",    "JAN", "FEB", "MAR", "APR",
                                       "MAY", "JUN", "JUL", "AUG", "SEP",
                                       "OCT", "NOV", "DEC"};
  int ground = CONTENT_END - 56;
  int now = display_time();
  char buf[24];
  unsigned stamp = timer_stamp();
  bool themed = custom_face();
  if ((themed ? repaint : living_hearth(ground, now, repaint || (last_timer && !stamp))) ||
      last_clock != now || last_timer != stamp) {
    // Keep a useful indexed clock for the USB mirror, but skip cabin motion.
    if (themed) box(0, 39, PANEL_W, ground - 39, TILE);
    last_timer = stamp;
    int scale = TALL ? 8 : 7, x = TALL ? 20 : 14, y = TALL ? 66 : 46;
    bool compact = stamp && !TALL && tray;
    if (compact) {
      // Clear the full clock including the previous date before shrinking it.
      box(x, y, 29 * scale, 7 * scale + 20, TILE);
      scale = 6;
    }
    int date_y = y + scale * 7 + (compact ? 8 : 6);
    int w = 29 * scale;
    box(x, y, w, 7 * scale, TILE);
    if (stamp) {
      int tint = timer_ink();
      clock_text(buf, focus_left(countdown));
      text(x, y, buf, scale, tint);
      box(x, date_y, w, 14, TILE);
      text(x, date_y, timer_label(), 2, tint);
      if (now >= 0) {
        clock_text(buf, display_minutes(now));
        text(x + w - 58, date_y, buf, 2, estimated_time(now) ? DIM : INK);
      }
      if (!compact && countdown.round)
        for (int i = 0; i < timer_prefs.rounds; i++)
          box(x + 78 + i * 8, date_y + 4, 5, 6,
              i < countdown.round ? tint : SKY);
      if (!compact) {
        int bar = y + 7 * scale + 1;
        box(x, bar, w, 3, SKY);
        int fill = w * ((countdown.total_ms - countdown.left_ms) / 1000) /
                   (countdown.total_ms / 1000);
        if (fill)
          box(x, bar, fill, 3, tint);
      }
    } else {
      clock_text(buf, display_minutes(now));
      text(x, y, buf, scale, INK);
      if (estimated_time(now)) strcpy(buf, "ESTIMATED");
      else if (now >= 0)
        snprintk(buf, sizeof buf, "%s %02d %s", days[(now >> 11) & 7],
                 (now >> 14) & 31, months[(now >> 19) & 15]);
      else
        time_label(buf, now);
      box(x, date_y, 144, 14, TILE);
      text(x, date_y, buf, 2, AMBER);
    }
    last_clock = now;
  }
  unsigned links = panel_links();
  int ready = 0;
  for (int i = 0; i < 2; i++)
    if ((links & BIT(i)) && atomic_get(&key_sub[i]) == 1) ready |= BIT(i);
  int state = feed && (visible_agents() & SHOW_HERDR) ? atomic_get(&agent_bits) & 3 : 4 + ready;
  if (!feed && !links && panel_sleeping(0) && panel_sleeping(1)) state = 8;
  home_footer(ground + 9, state);
}
static void typing_view(void) {
  static int prior_rate = -1;
  static bool prior_game;
  uint32_t now = k_uptime_get_32();
  bool full = repaint || prior_game != play.game;
  // Games are counted in actions, not in five-letter words.
  int rate = play.game ? MIN(999, wpm * 5) : wpm;
  int x = TALL ? 136 : 131, y = TALL ? 52 : (tray ? 54 : 86);
  if (full || prior_rate != rate) {
    char buf[12];
    snprintk(buf, sizeof buf, "%d", rate);
    box(x - 72, y, 144, 56, BG);
    text(x - 24 * (int)strlen(buf) + 4, y, buf, 8, INK);
    prior_rate = rate;
  }
  if (full) {
    box(x - 17, y + 66, 34, 14, BG);
    text(x - 17, y + 66, play.game ? "APM" : "WPM", 2, AMBER);
    prior_game = play.game;
  }
  if (orbit_on) {
    slap_watch(now);
    return;
  }
  // With the landscape tray open she moves right, clear of the page dots.
  int cat = TALL ? 146 : tray ? 394 : 362;
  int top = TALL ? (tray ? 147 : 210) : (tray ? 49 : 62);
  slap_cat(cat, top, now, repaint);
}
static void layers_view(void) {
  static int previous = -1, mods = -1;
  int l = zmk_keymap_highest_layer_active(), m = zmk_hid_get_explicit_mods();
  m = (m | (m >> 4)) & 15;
  if (!repaint && previous == l && mods == m)
    return;
  bool changed = repaint || previous != l;
  int flags = repaint ? 15 : mods ^ m;
  previous = l;
  mods = m;
#ifndef SHUNIU_CUSTOM_LAYOUT
  const char *hint[] = {"MO 1  NAV", "F1-F12   ARROWS", "ARROWS   ALTGR"};
  const char *hint2[] = {"HOLD ENTER  SYMBOLS", "VOLUME   DELETE",
                         "PUNCTUATION"};
#endif
  const char *mod[] = {"CTL", "SFT", "ALT", "GUI"};
  int y = TALL ? 67 : 47;
  if (changed) {
    box(12, y, 210, 35, BG);
    // In landscape the hints start at 238; keep the label inside that column.
    box(TALL ? 14 : 238, TALL ? 144 : 53, 228, 14, BG);
    box(TALL ? 14 : 238, TALL ? 172 : 78, 228, 14, BG);
    text(12, y, layer_name(l), 5, INK);
#ifdef SHUNIU_CUSTOM_LAYOUT
    char info[20];
    snprintk(info, sizeof(info), "LAYER %d OF %d", l+1, (int)ARRAY_SIZE(layout_names));
    text(TALL ? 14 : 238, TALL ? 144 : 53, info, 2, AMBER);
    if ((unsigned)l < ARRAY_SIZE(layout_names) && strlen(layout_names[l]) > 7)
      text(TALL ? 14 : 238, TALL ? 172 : 78, layout_names[l], 2, DIM);
#else
    if (l >= 0 && l < 3) {
      text(TALL ? 14 : 238, TALL ? 144 : 53, hint[l], 2, AMBER);
      text(TALL ? 14 : 238, TALL ? 172 : 78, hint2[l], 2, DIM);
    }
#endif
  }
  for (int i = 0; i < 4; i++) {
    if (!(flags & BIT(i)))
      continue;
    int w = (PANEL_W - 30) / 4, x = 9 + (w + 4) * i, t = TALL ? 233 : 112;
    box(x, t, w, 40, m & BIT(i) ? AMBER : TILE);
    text(x + w / 2 - 18, t + 13, mod[i], 2, m & BIT(i) ? BG : INK);
  }
}
