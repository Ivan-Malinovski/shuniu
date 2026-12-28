extern atomic_t tray_request, pet_request;
// Reserve room for a four-character reading even with portrait controls open.
static void battery_badge(int x, int value, int side, int scale, int offset) {
  bool known = value >= 0 && value <= 100;
  int color = !known ? DIM : value <= 15 ? AMBER : side ? MINT : INK;
  int w = scale == 1 ? 18 : 24;
  int h = scale == 1 ? 9 : 11;
  int y = offset + 19 - h / 2;
  text(x, offset + (scale == 1 ? 16 : 12), side ? "R" : "L", scale, DIM);
  x += scale == 1 ? 9 : 14;
  box(x, y, w, h, color);
  box(x + w, offset + 17, 2, 5, color);
  box(x + 1, y + 1, w - 2, h - 2, TILE);
  if (known && value > 0)
    box(x + 3, y + 3, MAX(1, ((w - 6) * value + 50) / 100), h - 6, color);
}
static void settings_cog(void) {
  // Mirrored 22px pixel gear, centered in a 42px touch target.
  static const uint16_t rows[] = {0x070, 0x272, 0x3fe, 0x1fc, 0x78f, 0x78f};
  for (int y = 0; y < 11; y++) {
    unsigned bits = rows[MIN(y, 10 - y)];
    for (int x = 0; x < 11; x++)
      if (bits & BIT(x))
        box(PANEL_W - 32 + x * 2, 9 + y * 2, 2, 2, INK);
  }
}
static void header(bool stationary) {
  static bool was_pad;
  bool full = repaint && (!stationary || was_pad != (page == PAGE_PAD));
  was_pad = page == PAGE_PAD;
  static int oldusb, oldlayer, last[2];
  unsigned wireless = host_output_slot();
  int usb = wireless ? 1 + wireless : usb_ready(), l = zmk_keymap_highest_layer_active();
  if (full)
    box(0, 0, PANEL_W, 39, TILE);
  if (full || oldusb != usb) {
    const char *alias = connection_names.name[wireless];
    int y = *alias ? 6 : 13;
    box(0, 4, 58, 32, TILE);
    if (page == PAGE_PAD)
      text(6, 13, "EXIT", 2, AMBER);
    else if (wireless) {
      char indicator[] = "BT1";
      indicator[2] = '0' + wireless;
      text(8, y, indicator, 2, MINT);
    } else text(8, y, "USB", 2, usb ? MINT : AMBER);
    if (page != PAGE_PAD && *alias) text(3, 25, alias, 1, INK);
  }
  if (!TALL && (full || oldlayer != l)) {
    box(62, 13, 86, 14, TILE);
    text(62, 13, layer_name(l), 2, DIM);
  }
  static bool had_leaf;
  if (full || had_leaf != supply.portable) {
    // Between the transport and left battery in portrait; clear of aliases.
    int x = TALL ? 58 : 170;
    box(x, 12, 12, 12, TILE);
    if (supply.portable) {
      static const uint8_t leaf[] = {7, 31, 61, 59, 23, 8};
      for (int row = 0; row < 6; row++)
        for (int col = 0; col < 6; col++)
          if (leaf[row] & BIT(5-col)) box(x + col*2, 12 + row*2, 2, 2, MINT);
    }
    had_leaf = supply.portable;
  }
  oldusb = usb;
  oldlayer = l;
  for (int i = 0; i < 2; i++) {
    bool up = panel_links() & BIT(i);
    int b = !up ? (panel_sleeping(i) ? -3 : -1)
            : atomic_get(&key_sub[i]) != 1 ? -2
                                           : panel_battery(BIT(i));
    if (!full && last[i] == b)
      continue;
    bool compact = TALL;
    int x = TALL ? 70 + 84 * i : 226 + 108 * i;
    int scale = compact ? 1 : 2;
    battery_badge(x, b, i, scale, 0);
    int reading = x + (compact ? 32 : 44);
    box(reading, 11, scale * 24, 17, TILE);
    char str[12];
    if (b >= 0 && b <= 100)
      snprintk(str, sizeof str, "%d%%", b);
    else
      strcpy(str, b == -3 ? "ZZZ" : b == -1 ? "OFF" : b == -2 ? "WAIT" : "--");
    text(reading, compact ? 16 : 12, str, scale, b == -3 ? DIM : b <= 15 ? AMBER : INK);
    last[i] = b;
  }
  if (full) settings_cog();
  if (repaint) {
    int y = CONTENT_END - 22;
    if (page == PAGE_PAD) {
      static const char *const speeds[] = {"80%", "100%", "120%"};
      text(12, y, speeds[sensitivity], 2, MINT);
      text(66, y, ">", 2, DIM);
    }
    int dot = PANEL_W / 2 - 8 * (int)visible_pages() + 2;
    for (int n = 0; n < PAGE_COUNT; n++) {
      if (!page_available(sequence[n], feed) || (prefs.hidden & BIT(sequence[n]))) continue;
      box(dot, y, 12, 3, sequence[n] == page ? AMBER : SKY);
      dot += 16;
    }
    box(PANEL_W / 2 - 30, y + 11, 60, 4, DIM);
  }
}
static void signal_line(void) {
  static int last[2];
  for (int i = 0; i < 2; i++) {
    int d = (panel_links() & BIT(i)) ? panel_signal(i) : 127;
    if (!repaint && last[i] == d)
      continue;
    last[i] = d;
    char buf[20];
    int x = TALL ? 10 : 14 + i * 241, y = TALL ? 51 + 24 * i : 47;
    box(x, y, 224, 16, BG);
    if (d != 127)
      snprintk(buf, sizeof buf, "%s %d DBM", i ? "RIGHT" : "LEFT", d);
    else
      snprintk(buf, sizeof buf, "%s --", i ? "RIGHT" : "LEFT");
    text(x, y, buf, 2, d < -80 ? AMBER : DIM);
  }
}
// Only changed tiles reach the LCD. Rate-limit feedback, not USB reports.
#include "pad_marks.inc"
#ifdef CONFIG_SHUNIU_PAD_PROBE
#include "pad_probe.inc"
#endif
static inline bool pad_feedback_due(uint32_t elapsed) {
#ifdef CONFIG_SHUNIU_PAD_PROBE
  if (!menu && probe_due()) return true;
#endif
  return marks_changed && (!mark_count || elapsed >= 16);
}
static void pad_marks(void) {
  int w = PANEL_W, h = CONTENT_END - 97;
  restore_marks();
#ifdef CONFIG_SHUNIU_PAD_PROBE
  if (probe_due()) probe_draw();
#endif
  for (unsigned i = 0; i < mark_count; i++) {
    int x = marks[i].x, y = marks[i].y;
    for (int dy = -16; dy <= 16; dy++) {
      if (y + dy < 60 || y + dy >= 60 + h)
        continue;
      int dx = 16;
      while (dx * dx + dy * dy > 256)
        dx--;
      for (int side = -1; side <= 1; side += 2) {
        int px = x + side * dx;
        if (px >= 9 && px < w - 10)
          pad_stroke(px, y + dy);
      }
    }
  }
  marks_changed = false;
}
static void pad_surface(void) {
  int w = PANEL_W, h = CONTENT_END - 97, cy = 60 + h / 2;
  box(9, 60, w - 18, h, TILE);
  for (int y = 70; y < 60 + h - 5; y += 16)
    for (int x = 20; x < w - 15; x += 16)
      if (abs(y - cy) > 38 || abs(x - w / 2) > 114)
        box(x, y, 2, 2, SKY);
#ifdef CONFIG_SHUNIU_PAD_PROBE
  if (pad_route(native_pad) == USB_NATIVE) probe_draw();
  else
#endif
  {
    text(w / 2 - 72, cy - 33, "TOUCHPAD", 3, AMBER);
    enum pad_route route = pad_route(native_pad);
    const char *label = route == BT_KEYS_ONLY ? "KEYBOARD ONLY" :
                        route == BT_NATIVE ? "BT MULTITOUCH" :
                        route == BT_MOUSE ? "BT MOUSE  2 SCROLL" :
                        route == USB_NATIVE ? "NATIVE MULTITOUCH" : "MOUSE   2 SCROLL";
    text(w / 2 - 6 * (int)strlen(label), cy - 2, label, 2, INK);
    if (host_output_slot()) {
      char info[] = "BLUETOOTH 1";
      info[10] = '0' + host_output_slot();
      text(w / 2 - 66, cy + 21, info, 2, DIM);
    } else text(w / 2 - 102, cy + 21, "HOLD TOP FOR MODE", 2, DIM);
  }
  stroke_count = 0; // the new background supersedes every saved stroke
  pad_marks();
}
static void compose(int offset, bool stationary) {
  header(stationary);
  content_dx = offset;
  if (page == PAGE_PAD) {
    if (repaint) pad_surface();
  } else if (page == PAGE_HOME)
    home_view();
  else if (page == PAGE_LAYERS)
    layers_view();
  else if (page == PAGE_TYPING)
    typing_view();
  else {
    signal_line();
    if (TALL)
      portrait_cards();
    else
      pages();
  }
  content_dx = 0;
  repaint = false;
}
static void refresh(int offset) { compose(offset, false); }
static void redraw_middle(int offset) {
  box(0, 39, PANEL_W, CONTENT_END - 39, BG);
  repaint = true;
  // First slide and final settled frame refresh EXIT/USB and controls.
  compose(offset, offset != 0 && abs(offset) < 16);
}
static void redraw(bool touch) {
  box(0, 0, PANEL_W, PANEL_H, BG);
  if (tray)
    controls();
  repaint = true;
  refresh(0);
  if (!touch) {
    box(PANEL_W - 86, 4, 86, 32, BG);
    text(PANEL_W - 82, 14, "NO TAP", 2, AMBER);
  }
}
static unsigned adjacent(bool next) {
  for (int i = 0; i < PAGE_COUNT; i++)
    if (sequence[i] == page) {
      for (int step=1;step<=PAGE_COUNT;step++) {
        int id = sequence[(i + (next ? step : PAGE_COUNT-step)) % PAGE_COUNT];
        if (page_available(id, feed) && !(prefs.hidden & BIT(id))) return id;
      }
    }
  return PAGE_HOME;
}
