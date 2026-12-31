// Offline NV3041A experiment: keep 48 header rows fixed and wrap only the
// 224 list rows. Count whole 16x8 tiles, including the scrollbar, not just
// the theoretically exposed strip. Never send scan commands to hardware.
static unsigned preview_scroll_pixels(uint16_t *gram, int offset) {
  unsigned pixels = 0;
  for (int y = 0; y < 272; y += 8) {
    uint16_t band[8][480];
    for (int row = 0; row < 8; row++) {
      int logical = y < 48 ? y + row : 48 + (y + row - 48 + 224 - offset) % 224;
      memcpy(band[row], surface + logical * 480, sizeof band[row]);
    }
    for (int x = 0; x < 480; x += 16) {
      bool changed = false;
      for (int j = 0; j < 8; j++)
        if (memcmp(gram + (y + j) * 480 + x, &band[j][x], 32)) changed = true;
      if (!changed) continue;
      pixels += 128;
      for (int j = 0; j < 8; j++)
        memcpy(gram + (y + j) * 480 + x, &band[j][x], 32);
    }
  }
  for (int y = 0; y < 272; y++) {
    int physical = y < 48 ? y : 48 + (y - 48 + offset) % 224;
    assert(!memcmp(gram + physical * 480, surface + y * 480, 480 * sizeof *gram));
  }
  return pixels;
}
static void preview_scroll_checks(void) {
  static uint16_t gram[SIM_PIXELS];
  unsigned linear = 0, rolling = 0, frames = 0;
  turn = 0;
  menu = 1;
  scroll_to(0);
  paint();
  render_preview(surface);
  memcpy(neighbor, surface, sizeof gram);
  memcpy(gram, surface, sizeof gram);
  const int strides[] = {1, 4, 8, 17, 26, 54};
  for (unsigned j = 0; j < ARRAY_SIZE(strides); j++) {
    for (int direction = 1; direction >= -1; direction -= 2) {
      int limit = direction > 0 ? scroll_limit() : 0;
      while (category_scroll != limit) {
        scroll_to(category_scroll + direction * strides[j]);
        paint();
        render_preview(surface);
        linear += preview_scroll_pixels(neighbor, 0);
        rolling += preview_scroll_pixels(gram, category_scroll % 224);
        frames++;
      }
    }
  }
  assert(frames && rolling && rolling < linear && !memcmp(gram, neighbor, sizeof gram));
  printf("Settings scroll model: %u frames, %u linear vs %u circular pixels\n", frames, linear, rolling);
  menu = 0;
}
static void preview_menu_checks(uint8_t *prior, uint8_t *out) {
  for (unsigned elapsed = 0; elapsed <= 40; ++elapsed)
    assert(elapsed + menu_coast_wait(elapsed) == MAX(17u, elapsed + 1));
  for (turn = 0; turn < 4; turn++) {
    // Each rotation replays the same timeline; rewind before opening Settings.
    menu = 0;
    sim_frame(5000, prior);
    sim_input('s', 0, 0);
    category_scroll = prefs.still = 0;
    for (int pos = 0; pos <= scroll_limit(); pos += 13) {
      scroll_to(pos);
      paint();
      render_preview(surface);
      memcpy(neighbor, surface, sizeof surface);
      memset(neighbor + 48 * PANEL_W, 0x5a, (PANEL_H - 48) * PANEL_W * 2);
      for (int y = 48; y < PANEL_H; y += TALL ? 32 : 16)
        colour_rows(neighbor, slots, 0, 0, y, MIN(PANEL_H, y + (TALL ? 32 : 16)), 0, PANEL_W);
      assert(!memcmp(neighbor, surface, sizeof surface));
    }
    scroll_to(0);
    paint();
    sim_frame(5000, prior);
    sim_input(0, 100, 72);
    sim_frame(5004, out);
    assert(pressed_tile.w && memcmp(prior, out, SIM_PIXELS * 3));
    assert(!memcmp(prior, out, 48 * PANEL_W * 3));
    sim_input(2, 100, 72);
    assert(menu == DISPLAY_MENU && !pressed_tile.w && motion.offset == 16);
    sim_frame(5040, prior);
    assert(motion.offset == 4);
    sim_frame(5076, out);
    assert(!motion.offset && !menu_animating());
    assert(!memcmp(prior, out, 44 * PANEL_W * 3));
    assert(memcmp(prior, out, SIM_PIXELS * 3));

    // Toggle Idle Display; the second press must settle the first instantly.
    int x = TALL ? 210 : 416, y = TALL ? 436 : 220;
    int saved = idle_display;
    sim_input(0, x, y); sim_input(2, x, y);
    assert(knob.owner == menu && idle_display != saved);
    sim_frame(5108, prior);
    assert(abs(knob.shift) == 6);
    sim_input(0, x, y);
    assert(!knob.owner);
    sim_input(2, x, y);
    sim_frame(5172, prior);
    assert(!knob.owner && saved == idle_display && !memcmp(prior,out,SIM_PIXELS * 3));

    // Exercise the new action through the touch dispatcher, not just the painter.
    int ax = TALL ? 210 : 240, ay = TALL ? 405 : 220;
    assert(aa_mode == AA_AUTO && settings_hit(ax, ay) == 27);
    for (int step = 0; step < 3; step++) {
      sim_input(0, ax, ay); sim_input(2, ax, ay);
      assert(aa_mode == step && !knob.owner);
      sim_frame(5218 + 46*step, prior);
      assert(!menu_animating() && saved == idle_display && !prefs.still);
      assert(!!memcmp(prior, out, SIM_PIXELS * 3) == (step != AA_AUTO));
    }

    // Swipe from outside the slider track, reverse, then interrupt the return.
    sim_input(0, 12, 88); sim_input(1, 60, 88);
    assert(motion.offset == 48);
    sim_input(1, 27, 88); sim_input(2, 27, 88);
    assert(menu == DISPLAY_MENU && motion.slide == 15);
    sim_input(0, 12, 88);
    assert(!motion.offset && !menu_animating());
    sim_input(1, 50, 88); sim_input(2, 50, 88);
    assert(menu == 1 && motion.offset < 0);
    sim_frame(5382, out);
    assert(!motion.offset);

    // Flick then touch to stop. A slow release must not coast or select.
    sim_input(0, 100, 200); sim_frame(5396, out);
    sim_input(1, 100, 174); sim_input(2, 100, 174);
    assert(menu == 1 && category_scroll == 26 && motion.travel > 2 * row_height());
    sim_frame(5418, out);
    int stopped = category_scroll;
    assert(stopped > 26 && stopped < 26 + row_height());
    sim_input(0, 100, 190); sim_frame(5538, out);
    assert(category_scroll == stopped && !menu_animating());
    sim_input(2, 100, 190); // brake tap: never opens a category
    assert(menu == 1 && category_scroll == stopped && !pressed_tile.w);
    sim_input(0, 100, 190); sim_frame(5618, out);
    sim_input(1, 100, 160); sim_input(2, 100, 160);
    assert(!motion.travel && category_scroll == stopped + 30);
    sim_input(0, 100, 190); sim_frame(5628, out);
    sim_input(1, 100, 150); sim_input(2, 100, 150);
    assert(motion.travel);
    sim_frame(5948, out);
    assert(!motion.travel && category_scroll == scroll_limit());
    // Reverse flick, including a small final step before lift.
    sim_input(0, 100, 90); sim_frame(5968, out);
    sim_input(1, 100, 112); sim_frame(5976, out);
    sim_input(1, 100, 113); sim_input(2, 100, 113);
    assert(motion.travel < -row_height());
    int before = category_scroll;
    sim_frame(6078, out);
    assert(category_scroll < before && motion.travel);
    sim_input(0, 100, 120); // catch and drag in the opposite direction
    int caught = category_scroll;
    sim_frame(6088, out); sim_input(1, 100, 108);
    sim_frame(6168, out); sim_input(2, 100, 108);
    assert(!motion.travel && category_scroll == caught + 12 && menu == 1);
    int position = category_scroll;
    prefs.still = 1;
    sim_input(0, 100, 190); sim_frame(6184, out);
    sim_input(1, 100, 210); sim_input(2, 100, 210);
    assert(!menu_animating() && position - 20 == category_scroll);
    scroll_to(0); paint();
    sim_input(0, 100, 72); sim_input(2, 100, 72);
    assert(menu == DISPLAY_MENU && !menu_animating());
    sim_input(0, x, y); sim_input(2, x, y);
    assert(!menu_animating() && idle_display != saved);
    idle_display = saved;
  }
  turn = 0;
  menu = 0;
  puts("Settings: press, slide, reversal, switch, momentum and interruption checks passed");
}
static void preview_orbit_checks(uint8_t *prior, uint8_t *out) {
  sim_input('5', 0, 0);
  assert(page == PAGE_TYPING);
  orbit_on = false;
  for (turn = 0; turn < 4; turn++) {
    for (int open = 0; open < 2; open++) {
      tray = open;
      prefs.still = false;
      paint();
      struct orbit_box b = orbit_bounds();
      int x = b.x + b.size / 2, y = b.y + b.size / 2;
      assert(b.x >= 0 && b.x + b.size <= PANEL_W);
      assert(b.y >= 42 && b.y + b.size <= CONTENT_END - 31);
      bool coat = silver;
      sim_input(0, x, y);
      now += HOLD_MS - 1;
      sim_input(2, x, y);
      assert(coat != silver && !orbit_on);
      sim_input(0, x, y);
      now += HOLD_MS;
      sim_input(2, x, y);
      assert(orbit_visible() && coat != silver);
      uint32_t t = now - 600000;
      sim_frame(t, prior);
      sim_frame(t + 700, out);
      assert(memcmp(out, prior, SIM_PIXELS * 3));
      prefs.still = true;
      sim_frame(t + 800, prior);
      sim_frame(t + 2200, out);
      assert(!memcmp(out, prior, SIM_PIXELS * 3));
      prefs.still = false;
      play.last = now;
      uint32_t quiet = now + SLAP_NAP;
      assert(!orbit_asleep(quiet - 1) && orbit_asleep(quiet));
      orbit_draw(surface, orbit_depth, quiet);
      orbit_draw(neighbor, orbit_depth, quiet + 4000);
      for (int row = b.y; row < b.y + b.size; row++) {
        int base = row * PANEL_W + b.x;
        assert(!memcmp(surface + base, neighbor + base, b.size * sizeof(*surface)));
      }
      play.last = quiet + 4001;
      assert(!orbit_asleep(quiet + 4001));
      play.last = now;
      sim_input('o', 0, 0);
      assert(!orbit_on);
    }
  }
  assert(orbit_press(12, UINT32_MAX - 10) == 12);
  assert(!orbit_press(169, 1));
  turn = 0;
  puts("Orbit: 8 layouts, coat, hold, motion, still and rollover passed");
}
static int read_theme_byte(void *ctx, void *dest, size_t len) {
  assert(len == 1);
  memcpy(dest, ctx, len);
  return 1;
}
static void preview_theme_checks(void) {
  page = PAGE_HOME;
  feed = true;
  ambient = tray = false;
  prefs.theme = prefs.still = 0;
  menu = DISPLAY_MENU;
  uint8_t aa = 3;
  assert(aa_mode == AA_AUTO && !use_aa());
  load_aa(NULL, 1, read_theme_byte, &aa, NULL);
  assert(aa_mode == AA_AUTO);
  aa = AA_ON;
  load_aa(NULL, 2, read_theme_byte, &aa, NULL);
  assert(aa_mode == AA_AUTO);
  for (aa = AA_OFF; aa <= AA_AUTO; ++aa) {
    load_aa(NULL, 1, read_theme_byte, &aa, NULL);
    assert(aa_mode == aa && use_aa() == (aa == AA_ON));
  }
  assert(theme_count() >= 6 && !strcmp(current_theme()->name, "HEARTH"));
  for (unsigned i = 0; i < theme_count(); i++) {
    assert(prefs.theme == i && strlen(current_theme()->name) <= 14);
    assert(aa_mode == AA_AUTO && use_aa() == current_theme()->prefer_aa);
    paint();
    aa_mode = AA_OFF;
    render_preview(surface);
    aa_mode = AA_ON;
    render_preview(neighbor);
    assert(memcmp(surface, neighbor, sizeof surface));
    aa_mode = AA_AUTO;
    struct preferences p = legacy_prefs();
    assert(prefs_valid(p) && p.theme == (i < LEGACY_THEMES ? i : 0));
    uint8_t id = i;
    prefs = p;
    load_style(NULL, 1, read_theme_byte, &id, NULL);
    assert(prefs.theme == i);
    menu_action(24);
  }
  assert(!prefs.theme);
  colour_enabled = false;
  uint8_t id = 3;
  load_style(NULL, 1, read_theme_byte, &id, NULL);
  assert(!prefs.theme && theme_count() == LEGACY_THEMES);
  colour_enabled = true;
  menu = 0;
  now = 600000;
  for (int timer = 0; timer < 2; timer++) {
    if (timer) {
      timer_action(FT_POMODORO, 0);
      now += 244000;
      timer_action(FT_STATUS, 0);
      assert(timer_stamp());
    }
    for (int mode = AA_OFF; mode <= AA_AUTO; ++mode)
    for (turn = 0; turn < 4; turn++) for (int open = 0; open < 2; open++) {
      aa_mode = mode;
      tray = open;
      for (unsigned t = LEGACY_THEMES; t < theme_count(); ++t) {
        prefs.theme = t;
        paint();
        render_preview(surface);
        memset(neighbor, 0xa5, sizeof neighbor);
        render_preview(neighbor);
        assert(!memcmp(surface, neighbor, sizeof surface));
        if (custom_face()) {
          assert(timer_hit(PANEL_W/2, 60));
          assert(!timer_hit(PANEL_W/2, 38) && !timer_hit(0, CONTENT_END-56));
          now += 1000;
          render_preview(neighbor);
          assert(!!memcmp(surface, neighbor, sizeof surface) == !!current_theme()->period);
          now -= 1000;
        }
        menu = DISPLAY_MENU;
        paint();
        render_preview(surface);
        memset(neighbor, 0, sizeof neighbor);
        for (int y = 0; y < PANEL_H; y += 16)
          colour_rows(neighbor, slots, 0, 0, y, MIN(PANEL_H,y+16), 0, PANEL_W);
        assert(!memcmp(surface, neighbor, sizeof surface));
        menu = 0;
      }
      prefs.theme = 4;
      paint(); render_preview(surface);
      prefs.theme = 5;
      paint(); render_preview(neighbor);
      for (int i = 0; i < SIM_PIXELS; i++) {
        // Half-way RGB565 blends may round one channel up on both polarities.
        unsigned a = surface[i], b = neighbor[i];
        assert(abs((int)(a>>11) + (int)(b>>11) - 31) <= 1);
        assert(abs((int)((a>>5)&63) + (int)((b>>5)&63) - 63) <= 1);
        assert(abs((int)(a&31) + (int)(b&31) - 31) <= 1);
      }
    }
  }
  aa_mode = AA_AUTO;
  puts("Themes: anti-alias toggle, saved state, picker, fallback, clock, timer, motion, partial Settings and NOIR inversions passed");
}
static void preview_settings_expiry(uint8_t *out) {
  turn = 0;
  menu = category_scroll = 0;
  ambient = false;
  page = PAGE_TYPING;
  tray = true;
  sim_frame(0, out);
  sim_input('s', 0, 0);
  sim_frame(59999, out);
  assert(menu == 1);
  sim_input(0, 100, 72);
  sim_frame(120000, out); // A held contact never expires.
  assert(menu == 1);
  sim_input(2, 100, 72);
  assert(menu == DISPLAY_MENU);
  sim_frame(179999, out);
  sim_input('z', 0, 0); // Keyboard activity is not a Settings interaction.
  assert(menu == DISPLAY_MENU);
  sim_frame(180000, out);
  assert(!menu && page == PAGE_HOME && !tray && !menu_animating());
  page = PAGE_TYPING;
  sim_frame(260000, out);
  assert(page == PAGE_TYPING); // Ordinary pages don't time out.
  sim_input('s', 0, 0);
  sim_input('a', 0, 0);
  sim_frame(320000, out);
  assert(ambient && !menu && page == PAGE_HOME);
  sim_input('a', 0, 0);
  menu = CONNECTIONS_MENU;
  assert(!settings_expire(400000, false, HOST_PIN));
  editing_slot = 0;
  strcpy(draft, connection_names.name[0][0] ? "" : "A");
  assert(!settings_expire(500000, false, HOST_READY));
  editing_slot = -1;
  assert(settings_expire(560000, false, HOST_READY));
  menu = TIMER_PANEL;
  assert(!settings_expire(700000, false, HOST_IDLE));
  menu = TIMER_SETTINGS;
  uint32_t start = UINT32_MAX - 1000;
  assert(!settings_expire(start, true, HOST_IDLE));
  assert(!settings_expire(start + 59999, false, HOST_IDLE));
  assert(settings_expire(start + 60000, false, HOST_IDLE));
  puts("Settings timeout: touch, typing, idle clock, pairing, rename, timer and rollover passed");
}
// Exercise the interactive event path as well as deterministic frame exports.
static void preview_checks(void) {
  static uint8_t prior[SIM_PIXELS * 3], out[SIM_PIXELS * 3];
  static uint16_t normal[2][2][SIM_PIXELS];
  static bool seen[65536];
  unsigned scenes = 0, colors = 0;
  for (int angle = 0; angle < 4; angle++)
    for (int open = 0; open < 2; open++) {
      now = 600000; // Compare rotations at the same cloud and smoke phase.
      turn = angle;
      tray = open;
      int w = PANEL_W, stride = w * 3;
      for (int scene = WINTER; scene <= LAKESIDE; scene++) {
        landscape = scene;
        for (int t = 0; t < 3; t++)
          for (hour = 0; hour < 24; hour++) {
            prefs.theme = t;
            paint();
            render_preview(surface);
            // A fresh frame must not depend on pixels left by a previous page.
            memset(neighbor, 0x5a, sizeof neighbor);
            render_preview(neighbor);
            assert(!memcmp(surface, neighbor, sizeof surface));
            if (scene == WINTER) {
              // Poison both independent bands; the middle must stay untouched.
              int bottom = CONTENT_END - 56;
              memset(neighbor, 0x66, HEADER_ROWS*w*2);
              memset(neighbor + bottom*w, 0x66, (PANEL_H-bottom)*w*2);
              colour_rows(neighbor, slots, hour, 0, 0, HEADER_ROWS, 0, w);
              colour_rows(neighbor, slots, hour, 0, bottom, PANEL_H, 0, w);
              assert(!memcmp(surface, neighbor, sizeof surface));
            }
            // Header negative space must reproduce the sky exactly, not TILE.
            landscape_draw(neighbor, slots, hour, 0);
            if (scene == WINTER) {
              if (!TALL) {
                // The eave stays with the shifted cabin. Both outer edges
                // and the gap between the left firs and peak stay open.
                int ground = CONTENT_END - 56;
                assert(surface[(ground - 33) * w + 289] == display_color(0));
                for (int y = ground - 60; y < ground; y++) {
                  assert(surface[y * w] != display_color(0));
                  assert(surface[y * w + 76] != display_color(0));
                  assert(surface[y * w + w - 1] != display_color(0));
                }
              }
              // Each row behind the native clock and date is uninterrupted
              // sky, including with the tray open. The ink remains exact.
              int end = TALL ? 142 : 115;
              for (int y = 39; y < end; y++) {
                int row = y * w;
                for (int x = 0; x < (TALL ? w : 220); x++) {
                  unsigned slot = slots[row + x];
                  assert(surface[row + x] ==
                         (slot == 4 ? surface[row] : display_color(slot)));
                }
              }
            }
            for (int i = 0; i < 39 * w; i++)
              if (slots[i] == 4)
                assert(surface[i] == neighbor[i]);
            if (turn < 2 && !open && !t && hour == 19) {
              memcpy(normal[scene][TALL], surface, sizeof surface);
              for (int i = 0; i < SIM_PIXELS; i++)
                seen[surface[i]] = true;
            }
            if (turn >= 2 && !open && !t && hour == 19)
              assert(!memcmp(normal[scene][TALL], surface, sizeof surface));
            // Neither smoothing nor animation should change the chunky clock
            // ink.
            int left = TALL ? 20 : 14, top = TALL ? 66 : 46,
                scale = TALL ? 8 : 7;
            for (int y = top; y < top + scale * 7; y++)
              for (int x = left; x < left + 29 * scale; x++)
                if (slots[y * w + x] == 1)
                  assert(surface[y * w + x] == display_color(1));
            scenes++;
          }
      }
      assert(
          memcmp(normal[WINTER][TALL], normal[LAKESIDE][TALL], sizeof surface));
      hour = 21;
      sim_input('w', 0, 0);
      assert(landscape == WINTER);
      paint();
      rgb(prior);
      sim_input(0, w / 2, 80);
      sim_input(1, w / 2 - 34, 80);
      assert(swipe.dragging && swipe.offset == -34 && !menu);
      rgb(out);
      // Dark sky and BG can round to the same RGB565 shade after 34px.
      // Check the actual interpolation, including the stationary status ink.
      for (int i = 0; i < HEADER_ROWS * w; ++i) {
        uint16_t c = slots[i] == 4 ? mix565(sky_strip.rgb[i], display_color(0),
                                            (34 * 256 + w / 2) / w) : surface[i];
        assert(out[3*i] == (c >> 11) * 255 / 31);
        assert(out[3*i+1] == ((c >> 5) & 63) * 255 / 63);
        assert(out[3*i+2] == (c & 31) * 255 / 31);
      }
      assert(!memcmp(out + (CONTENT_END - 31) * stride,
                     prior + (CONTENT_END - 31) * stride,
                     (PANEL_H - CONTENT_END + 31) * stride));
      for (int y = 39; y < CONTENT_END - 31; y++)
        assert(!memcmp(out + y * stride, prior + y * stride + 34 * 3,
                       (w - 34) * 3));
      sim_input(2, w / 2 - 34, 80);
      swipe_tick();
      assert(swipe.settling && !swipe.to);
      now += 108;
      swipe_tick();
      assert(!swipe.dragging && page == PAGE_HOME && !menu);
      rgb(out);
      assert(!memcmp(out, prior, HEADER_ROWS * stride));
      hour = 12;
      paint();
      rgb(prior);
      sim_input(0, w / 2, 80);
      sim_input(1, w / 4, 80);
      assert(swipe.target == PAGE_AGENTS);
      rgb(out);
      assert(memcmp(out, prior, HEADER_ROWS * stride));
      uint16_t quarter = mix565(sky_strip.rgb[0], display_color(0), 64);
      assert(out[0] == (quarter >> 11) * 255 / 31);
      assert(out[1] == ((quarter >> 5) & 63) * 255 / 63);
      assert(out[2] == (quarter & 31) * 255 / 31);
      now += 350; // Holding a page mid-drag must not finish the transition.
      swipe_tick();
      assert(swipe.dragging && !swipe.settling && swipe.offset == w / 4 - w / 2);
      sim_input(1, 3 * w / 4, 80); // reverse direction without lifting
      assert(swipe.target == PAGE_PAD);
      sim_input(2, 3 * w / 4, 80);
      now += 54;
      swipe_tick();
      assert(swipe.offset > w / 4 && swipe.offset < w);
      now += 54;
      swipe_tick();
      assert(page == PAGE_PAD && !swipe.dragging);
      sim_input(0, 100, 100);
      sim_input(1, 200, 100);
      assert(mark_count && !swipe.dragging);
      sim_input(2, 200, 100);
      assert(!mark_count);
      hour = 21; // Repaint the clock at the evening hour on re-entry.
      sim_input('>', 0, 0);
      swipe_tick();
      assert(swipe.offset == -1);
      now += 24;
      swipe_tick();
      rgb(out);
      assert(swipe.offset < -1 && swipe.offset > -w);
      uint16_t returning = mix565(sky_strip.rgb[0], display_color(0),
                                  256 - (-swipe.offset * 256 + w / 2) / w);
      assert(out[0] == (returning >> 11) * 255 / 31);
      assert(out[1] == ((returning >> 5) & 63) * 255 / 63);
      assert(out[2] == (returning & 31) * 255 / 31);
      now += 85;
      swipe_tick();
      assert(page == PAGE_HOME);
    }
  for (int i = 0; i < 65536; i++)
    colors += seen[i];
  assert(colors > 64);
  now = 600000;
  sim_frame(0, prior);
  sim_frame(1200, out);
  assert(memcmp(out, prior, sizeof out));
  prefs.still = true;
  sim_frame(1500, prior);
  sim_frame(3000, out);
  assert(!memcmp(out, prior, sizeof out));
  sim_input('f', 0, 0);
  sim_input('>', 0, 0);
  assert(page == PAGE_LAYERS && !swipe.dragging);
  sim_input('<', 0, 0);
  sim_input(0, 60, 80);
  sim_input(1, 60, 124);
  sim_input(2, 60, 124);
  assert(!menu && page == PAGE_HOME);
  sim_input(0, 60, 80);
  sim_input(2, 60, 80);
  assert(menu == TIMER_PANEL);
  menu = 0;
  sim_input(0, 18, 19); sim_input(2, 18, 19);
  sim_frame(3000 + DOUBLE_MS, out);
  assert(menu == CONNECTIONS_MENU && sim_host.phase == HOST_IDLE);
  sim_host = (struct host_view){.slot=2, .phase=HOST_READY, .digitizer=true};
  menu = 0;
  sim_input(0, 18, 19); sim_input(2, 18, 19);
  sim_frame(3000 + 2 * DOUBLE_MS - 1, out);
  assert(!sim_output);
  sim_frame(3000 + 2 * DOUBLE_MS, out);
  assert(sim_output == 2 && pad_route(false) == BT_NATIVE);
  sim_input('k', 0, 0);
  assert(!sim_output);
  uint8_t prior_light = brightness;
  sim_input(0, 18, 19); sim_input(2, 18, 19);
  sim_input(0, 18, 19); sim_input(2, 18, 19);
  sim_frame(4000, out);
  assert(!sim_output && !menu && brightness != prior_light);
  sim_input(0, 18, 19); sim_input(2, 18, 19);
  sim_input(0, 18, 19); sim_input(2, 18, 60);
  sim_frame(4400, out);
  assert(!sim_output && !menu);
  sim_input(0, 18, 19);
  sim_frame(4400 + HOLD_MS, out);
  sim_input(2, 18, 19);
  assert(menu == CONNECTIONS_MENU && !sim_output);
  preview_menu_checks(prior, out);
  preview_scroll_checks();
  preview_orbit_checks(prior, out);
  preview_theme_checks();
  preview_settings_expiry(out);
  printf("Preview: %u landscapes, %u sunset colours; swipe and tap checks "
         "passed\n",
         scenes, colors);
}
