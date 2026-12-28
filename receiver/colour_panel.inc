// Panel-thread only. The live indexed canvas remains authoritative for UI
// state. Never write into a frozen page while the finger owns the display.
static struct header_sky *header_sky(void) { return &colour_buf->sky; }
#include "colour.inc"
#include "orbit_view.inc"
static unsigned scene_hour(void) {
  int t = display_time();
  return t < 0 ? 0 : display_minutes(t) / 60;
}
#include "reveal.h"
// The current wire image stays immutable until the gesture is over. Keep
// the last expensive art pages in the spare external heap, never internal
// SRAM. A missing cache just means a cold preview, not a missing gesture.
static struct art_preview {
  uint16_t *wire;
  unsigned key;
} art[2];
static struct art_preview *drag_art(void) {
  return page == PAGE_HOME ? &art[0] : page == PAGE_TYPING ? &art[1] : NULL;
}
static unsigned art_key(void) {
  return 1u + turn + 4u * (tray + 2u * (silver + 2u * (orbit_on +
              2u * (landscape + 2u * (prefs.theme + 256u * use_aa())))));
}
static struct {
  uint32_t began, ready;
  unsigned frames, target;
  uint32_t total_us, peak_us;
  int shown;
  bool prepared, active, interrupted, faded;
} drag;
// Cold art needs one composition. Other pages can be expanded straight
// from native packed pixels; the settled view uses the selected edge treatment.
static void build_neighbor(void) {
  unsigned source = page;
  page = drag.target;
  struct art_preview *a = drag_art();
  if (a && a->wire && a->key == art_key()) {
    memcpy(colour_buf->neighbor, a->wire, sizeof colour_buf->neighbor);
  } else {
    redraw_middle(0);
    if (page == PAGE_HOME || orbit_visible()) {
      uint32_t now = k_uptime_get_32();
      compose_colour(colour_buf->surface, colour_buf->slots, scene_hour(), now);
      if (orbit_visible()) orbit_draw(colour_buf->surface, colour_buf->depth, now);
      for (int y = 0; y < PANEL_H; ++y) {
        int x0 = 0, y0 = y, u = 1, v = 1;
        native_rect(turn, &x0, &y0, &u, &v);
        int step = (turn & 1 ? 480 : 1) * (turn >= 2 ? -1 : 1);
        int at = y0 * 480 + x0;
        for (int x = 0; x < PANEL_W; ++x, at += step)
          colour_buf->neighbor[at] = __builtin_bswap16(colour_buf->surface[y * PANEL_W + x]);
      }
    }
#ifdef CONFIG_SHUNIU_TWIN
    else if (!twin_preview(colour_buf->neighbor))
#else
    else
#endif
    {
      for (unsigned i = 0; i < FRAME_PIXELS / 2; ++i)
        memcpy(colour_buf->neighbor + 2 * i, &pair_words[pixels[i]], sizeof(uint32_t));
    }
    // The packed page is scratch until release. Restore its view caches
    // now as well: timer/rotation/host events can cancel before a lift.
    page = source;
    redraw_middle(0);
  }
  page = source;
  drag.prepared = true;
}
static void swipe_prepare(unsigned target, bool first) {
  // Recognition can consume several queued movements and reversals. Defer
  // the actual preview until the latest pose is about to be sent.
  if (first) {
    drag.began = k_uptime_get_32();
    drag.frames = 0;
    drag.total_us = drag.peak_us = 0;
    drag.active = true;
    drag.interrupted = drag.faded = false;
    drag.shown = 0;
    struct art_preview *a = drag_art();
    if (a && !cache.pending) {
      if (!a->wire) a->wire = shared_multi_heap_aligned_alloc(
          SMH_REG_ATTR_EXTERNAL, 32, sizeof colour_buf->wire);
      if (a->wire) {
        memcpy(a->wire, colour_buf->wire, sizeof colour_buf->wire);
        a->key = art_key();
      }
    }
  }
  drag.target = target;
  drag.prepared = false;
}
#include "swipe.inc"
static void swipe_end(void) {
  if (swipe.to) {
    stop_pad();
    if (swipe.target == PAGE_PAD) origin = (struct return_view){page, 0, tray};
    page = swipe.target;
  }
  swipe_clear();
  redraw_middle(0);
}
static void drag_cancel(void) {
  if (!swipe.dragging) return;
  drag.interrupted = true;
  swipe.to = 0;
  swipe_end();
}
static void drag_interrupt(void) {
  if (swipe.settling) {
    drag.interrupted = true;
    swipe_end();
    present(); // Establish the next outgoing wire image before re-grabbing.
  }
}
static bool drag_release(void) {
  if (!swipe.dragging || swipe.settling) return false;
  swipe_release(swipe_commit(swipe.offset));
  return true;
}
static bool drag_update(int dx, int dy, int start_y) {
  if (!IS_ENABLED(CONFIG_SHUNIU_LIVE_SWIPE) || (!swipe.dragging && !fifo_ready)) return false;
  if (!colour_buf || menu || ambient || prefs.still || start_y >= CONTENT_END ||
      (page == PAGE_PAD && start_y >= 60)) return false;
  if (!swipe.dragging && (abs(dx) <= 8 || abs(dx) < 2 * abs(dy))) return false;
  swipe_move(dx);
  if (swipe.dragging) atomic_set(&activity, k_uptime_get_32());
  return swipe.dragging;
}
static struct page_reveal reveal;
static void collect_reveal(int x, int y, int w, int h) {
  reveal_add(&reveal, x, y, w, h);
}
static bool slide_interrupted(void) {
#ifdef CONFIG_SHUNIU_TOUCH_IRQ
  bool held = finger_down;
  unsigned count = k_msgq_num_used_get(&touch_packets);
  for (unsigned j = 0; j < count; ++j) {
    struct touch_packet p;
    if (k_msgq_peek_at(&touch_packets, &p, j)) break;
    if (slide_new_touch(&held, p.raw[0] & 15)) return true;
  }
#endif
  return false;
}
// The synchronous writer reads wire for the live page, neighbor for the
// preview. A programmed page change uses the same pieces in reverse.
static unsigned send_body(int direction, int dx, bool live, bool collect) {
  struct page_piece a = slide_piece(turn, CONTENT_END - 31, direction, dx, false);
  struct page_piece b = slide_piece(turn, CONTENT_END - 31, direction, dx, true);
  bool old_first = a.y < b.y || (a.y == b.y && a.x < b.x);
  // Never send the left side of every row before sending the right.
  // In portrait the two pieces are already consecutive native row bands.
  if (!(turn & 1) && a.w && b.w) {
    bool left_neighbor = live ? !old_first : old_first;
    joined = (struct joined_rows){
      .left = left_neighbor ? colour_buf->neighbor : colour_buf->wire,
      .right = left_neighbor ? colour_buf->wire : colour_buf->neighbor,
      .split = (old_first ? a.w : b.w) / 2,
    };
    write_native(0, a.y, 480, a.h);
    joined = (struct joined_rows){0};
    if (collect) reveal_add(&reveal, 0, a.y, 480, a.h);
    return 480 * a.h;
  }
  for (int k = 0; k < 2; ++k) {
    bool old = k == 0 ? old_first : !old_first;
    struct page_piece p = old ? a : b;
    if (!p.w || !p.h) continue;
    prior_window = live ? !old : old;
    write_region(p.x, p.y, p.w, p.h, p.sx, p.sy);
    if (collect) reveal_add(&reveal, p.x, p.y, p.w, p.h);
  }
  prior_window = false;
  return a.w * a.h + b.w * b.h;
}
static unsigned send_position(int direction, int dx, bool live, bool collect) {
  bool from = live ? page == PAGE_HOME : reveal.from_home;
  bool to = live ? drag.target == PAGE_HOME : page == PAGE_HOME;
  bool fade = from != to;
  // Reversing past the origin can select a different non-Home neighbour.
  // Restore the original header once before resuming body-only updates.
  bool restore = live && drag.faded && !fade;
  if (live) drag.faded = fade;
  if (!fade && !restore) return send_body(direction, dx, live, collect);
  int x = 0, y = 0, w = PANEL_W, h = TALL ? 48 : 40;
  native_rect(turn, &x, &y, &w, &h);
  unsigned sent = 0;
  if (turn == 2) sent = send_body(direction, dx, live, collect);
  if (fade) fading = (struct header_fade){
    .sky = header_sky(), .ink = colour_buf->wire, .other = colour_buf->neighbor,
    .opacity = header_opacity(from, dx, PANEL_W), .bg = display_color(0), .turn = turn,
    // During a programmed slide wire is the destination, not the source.
    .offset = direction * (live ? dx : dx - PANEL_W),
  };
  write_native(x, y, w, h);
  fading = (struct header_fade){0};
  if (collect) reveal_add(&reveal, x, y, w, h);
  if (turn != 2) sent = send_body(direction, dx, live, collect);
  return sent + w * h;
}
static unsigned present_drag(void) {
  int x = drag_position(swipe.offset, IS_ENABLED(CONFIG_SHUNIU_VECTOR));
  if (x == drag.shown) return UINT32_MAX;
  if (x && !drag.prepared) build_neighbor();
  if (!drag.frames) {
    drag.ready = k_uptime_get_32();
    if (swipe.settling) swipe.started = drag.ready;
  }
  drag.shown = x;
  ++drag.frames;
  uint32_t start = k_cycle_get_32();
  unsigned sent = send_position(x < 0 ? 1 : -1, abs(x), true, false);
  uint32_t us = k_cyc_to_us_floor32(k_cycle_get_32() - start);
  drag.total_us += us;
  drag.peak_us = MAX(drag.peak_us, us);
  return sent;
}
// Wire holds the complete destination. The normal swipe scratch holds
// the previous frame in native order. Neither changes during the slide.
static unsigned send_slide(uint32_t began, unsigned changed) {
  uint32_t start = k_uptime_get_32();
  unsigned extra = 0, steps = 0;
  bool interrupted = false;
  for (unsigned frame = 0; frame <= SLIDE_STEPS; ++frame) {
    if (slide_interrupted()) { interrupted = true; break; }
    unsigned wait = slide_wait(frame, k_uptime_get_32() - start);
    if (wait) {
      k_msleep(wait);
      if (slide_interrupted()) { interrupted = true; break; }
    }
    int dx = slide_distance(PANEL_W, frame, k_uptime_get_32() - start);
    if (dx == PANEL_W) break;
    extra += send_position(reveal.direction, dx, false, !frame);
    ++steps;
  }
  if (extra) {
    changed = 0;
    for (int i = 0; i < TILE_ROWS; ++i) changed += 128 * __builtin_popcount(reveal.rows[i]);
  }
  send_tiles(reveal.rows, write_native);
  uint32_t elapsed = k_uptime_get_32() - start;
  k_spinlock_key_t key = k_spin_lock(&orbit_lock);
  slide_result = (struct slide_stats){slide_result.count + 1, start - began,
                                     elapsed, steps, interrupted, 0, 0};
  k_spin_unlock(&orbit_lock, key);
  reveal.direction = 0;
  return changed + extra;
}
// Include rendering and transfer time in the frame period. A late frame
// starts from the current pose after yielding, never from a backlog.
static uint32_t last_orbit;
static unsigned orbit_wait(unsigned normal) {
  uint32_t now = k_uptime_get_32();
  if (!colour_buf || !orbit_visible() || prefs.still || orbit_asleep(now)) return normal;
  uint32_t period = supply.portable ? 125u : 40u;
  uint32_t elapsed = now - last_orbit;
  return elapsed >= period ? 1u : MIN(normal, period - elapsed);
}
// Include the final changed offset even when motion.travel just reached zero.
static bool list_step;
static unsigned present_colour(void) {
  static uint32_t last_scene;
  static int last_menu_shift;
  const uint32_t now_ms = k_uptime_get_32();
  int first = 0, end = PANEL_H, left = 0, right = PANEL_W;
  bool measured = false;
  int shift = menu && !ambient && !timer_celebrating() ? motion.offset : 0;
  bool sliding = shift != last_menu_shift;
  last_menu_shift = shift;
  if (swipe.dragging) return present_drag();
  bool was_dragging = drag.active;
  // Keep the header fixed while scrolling. No PSRAM slot pass, edge
  // smoothing, or full-screen comparison until the list comes to rest.
  static int refine_row;
  static uint32_t list_stamp;
  bool list = menu == 1 && !ambient && !timer_celebrating() && !shift && !sliding &&
              !was_dragging && fifo_ready;
  if (list && (list_step || motion.scrolling || motion.travel)) {
    if (!cache.pending) return UINT32_MAX;
    // Glass still needs its bevels restored even with crisp edges.
    refine_row = use_aa() || current_theme()->finish == GLASS ? 48 : 0;
    cache.pending = false;
    memset(cache.touched, 0, sizeof cache.touched);
    uint32_t started = k_cycle_get_32();
    list_window = true;
    unsigned n = colour_list(turn, write_native);
    list_window = false;
    uint32_t us = k_cyc_to_us_floor32(k_cycle_get_32() - started);
    k_spinlock_key_t key = k_spin_lock(&orbit_lock);
    list_stamp = k_uptime_get_32();
    list_us = us;
    if (list_frames < UINT16_MAX) ++list_frames;
    k_spin_unlock(&orbit_lock, key);
    return n;
  }
  // The wire mirror already holds the correct final offset. Restore only
  // the missing antialiasing, a band at a time between touch checks. A
  // fresh flick restarts at row 48, and real dirty paints take priority.
  if (refine_row && !list) {
    refine_row = 0;
    touch_rect(&cache, 0, 0, 480, 272);
  }
  if (refine_row && !cache.pending) {
    if (finger_down || now_ms - list_stamp < 48) return UINT32_MAX;
    int lo = refine_row, hi = MIN(PANEL_H, lo + (TALL ? 32 : 16));
    refine_row = hi == PANEL_H ? 0 : hi;
    colour_rows(colour_buf->surface, colour_buf->slots, scene_hour(), now_ms,
                lo, hi, 0, PANEL_W);
    return colour_scan(colour_buf, &cache, turn, lo, hi, 0, 0, 0, display_color(0), write_native);
  }
  if (was_dragging && drag.frames) {
    // The LCD was displaced without modifying wire. Even a cancellation
    // must retransmit tiles whose final colour matches the saved frame.
    memset(cache.valid, 0, sizeof cache.valid);
  }
  {
    bool home = colour_home();
    unsigned period = custom_face() ? current_theme()->period : landscape == LAKESIDE ? 115u : 0;
    bool due = home && period && !prefs.still &&
               now_ms - last_scene >= (supply.portable ? MAX(500u, period) : period);
    static uint32_t last_hit[2];
    bool pet = orbit_visible();
    bool pressed = last_hit[0] != play.hit[0].stamp || last_hit[1] != play.hit[1].stamp;
    static bool last_nap;
    bool nap = pet && orbit_asleep(now_ms);
    bool animate = pet && !prefs.still && (pressed || nap != last_nap ||
        (!nap && now_ms - last_orbit >= (supply.portable ? 125u : 40u)));
    if (!cache.pending && !was_dragging && !due && !animate) {
      if (!sliding) return UINT32_MAX;
      // The destination is already composed in PSRAM. Only rescan its body.
      return colour_scan(colour_buf, &cache, turn, 44, end, 0, 0, shift, display_color(0), write_native);
    }
    bool only_pet = animate && !cache.pending && !was_dragging && !sliding;
    if (!only_pet) {
      unsigned hour = scene_hour();
      static unsigned winter_key;
      unsigned key = home && !custom_face() && landscape == WINTER ? (art_key() << 5) | hour : 0;
      if (!home && !was_dragging) colour_band(&cache, turn, &first, &end);
      if (key && key == winter_key && !was_dragging && !sliding && !reveal.direction) {
        int lo, hi;
        colour_band(&cache, turn, &lo, &hi);
        // Only the header and footer are independent of the transformed
        // foreground. Other changes (including the plume) need the whole scene.
        if (hi <= HEADER_ROWS || lo >= CONTENT_END - 56) { first = lo; end = hi; }
      }
      winter_key = key;
      if (!was_dragging && !sliding && !menu && !ambient && !timer_celebrating() &&
          page == PAGE_PAD && !reveal.direction)
        colour_span(&cache, turn, &left, &right);
      colour_rows(colour_buf->surface, colour_buf->slots, hour, now_ms,
                  first, end, left, right);
    }
    if (pet) {
      struct orbit_box b = orbit_bounds();
      if (only_pet) {
        left = b.x;
        right = b.x + b.size;
        first = b.y;
        end = b.y + b.size;
      }
      if (animate || (first < b.y + b.size && end > b.y)) {
        uint32_t start = k_cycle_get_32();
        trial.triangles = orbit_draw(colour_buf->surface, colour_buf->depth, now_ms);
        trial.draw_us = k_cyc_to_us_floor32(k_cycle_get_32() - start);
        trial.side = b.size;
        measured = true;
        first = MIN(first, b.y);
        end = MAX(end, b.y + b.size);
        last_nap = nap;
        last_orbit = now_ms;
        for (int i = 0; i < 2; i++) last_hit[i] = play.hit[i].stamp;
      }
    }
    if (sliding) { first = 0; end = PANEL_H; }
    last_scene = now_ms;
  }
  uint32_t start = measured ? k_cycle_get_32() : 0;
  if (reveal.direction) {
    if (!fifo_ready || swipe.dragging || menu || ambient || sliding || prefs.still)
      reveal.direction = 0;
    else
      memcpy(colour_buf->neighbor, colour_buf->wire, sizeof colour_buf->wire);
  }
  unsigned count = colour_scan_rect(colour_buf, &cache, turn, first, end, left, right,
                                    0, CONTENT_END - 31, shift, display_color(0),
                                    reveal.direction ? collect_reveal : write_native);
  if (was_dragging) {
    drag.active = false;
    if (drag.frames) {
      uint32_t elapsed = k_uptime_get_32() - drag.ready;
      k_spinlock_key_t key = k_spin_lock(&orbit_lock);
      slide_result = (struct slide_stats){slide_result.count + 1, drag.ready - drag.began,
                                         elapsed, MIN(255u, drag.frames), drag.interrupted,
                                         drag.total_us / drag.frames, drag.peak_us};
      k_spin_unlock(&orbit_lock, key);
    }
  }
  if (reveal.direction) count = send_slide(now_ms, count);
  if (measured) {
    orbit_publish(count, start, orbit_start, !prefs.still && now_ms - orbit_start < 4096);
  }
  return count;
}
