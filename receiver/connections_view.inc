// The only pairing controls are on the receiver. Neither snapshots nor the
// simulator expose the entered digits. Deliberately require a separate OK tap.
enum { OPEN_CONNECTIONS = 64, PIN_KEY = 70, PIN_DELETE = 80, PIN_OK, CANCEL_HOST };
// Only switch to a currently usable destination. Never initiate discovery.
static bool switch_destination(void) {
  bool to_usb = host_output_slot() != 0;
  if (to_usb ? !usb_connected() : host_status().phase != HOST_READY) return false;
  host_output(!to_usb);
  return (host_output_slot() == 0) == to_usb;
}

static struct { bool pending; uint32_t released; unsigned output, ready; } badge;
// Wait for a possible second tap before routing any input. A second touch in
// progress suspends the deadline; dragging or navigating away cancels it.
static bool badge_update(int action, bool down, uint32_t now) {
  if (action == BADGE_TAP) {
    if (badge.pending) {
      badge.pending = false;
      cycle_light();
    } else {
      struct host_view v = host_status();
      badge.pending = true;
      badge.released = now;
      badge.output = host_output_slot();
      badge.ready = v.phase == HOST_READY ? v.slot : 0;
    }
  } else if (action >= 0) {
    badge.pending = false;
    return action == BADGE_HOLD;
  } else if (badge.pending && !down && now - badge.released >= DOUBLE_MS) {
    badge.pending = false;
    if (badge.output != host_output_slot()) return false;
    return !badge.ready || host_status().slot != badge.ready || !switch_destination();
  }
  return false;
}
static unsigned pin_number, pin_length;
static void pin_clear(void) { pin_number = pin_length = 0; }
static int category_action(int index) {
  // 28 is reserved for brightness release on every page.
  return index == 8 ? OPEN_CONNECTIONS : 20 + index;
}
static int pin_grid(int px, int py, unsigned seconds) {
  static const char *const keys[] = {"1","2","3","4","5","6","7","8","9","DEL","0","OK"};
  bool draw = px < 0;
  int top = TALL ? 120 : 70, height = (PANEL_H - top - 4) / 4;
  int width = (PANEL_W - 16) / 3;
  if (draw) {
    char label[22];
    snprintk(label, sizeof label, "HOST CODE   %uS", seconds);
    text(12, TALL ? 55 : 47, label, 2, INK);
    for (unsigned i = 0; i < 6; i++)
      box((TALL ? 58 : 300) + i * 27, TALL ? 91 : 50, 18, 8, i < pin_length ? MINT : DIM);
  }
  for (int k = 0; k < 12; k++) {
    int x = 10 + k % 3 * width, y = top + k / 3 * height;
    bool active = k == 9 ? pin_length > 0 : k == 11 ? pin_length == 6 : pin_length < 6;
    if (draw) {
      soft_tile(x, y, width - 5, height - 5, TILE);
      text(x + (width - 5) / 2 - 9 * (int)strlen(keys[k]), y + (height - 26) / 2,
           keys[k], 3, !active ? DIM : k == 11 ? MINT : k == 9 ? AMBER : INK);
    } else if (active && px >= x && px < x + width - 5 && py >= y && py < y + height - 5)
      return k == 11 ? PIN_OK : k == 9 ? PIN_DELETE : PIN_KEY + (k == 10 ? 0 : k + 1);
  }
  return -1;
}
// A label belongs to a local destination, never to the Bluetooth identity.
// Slot 0 is USB. Nine 6-pixel glyphs fit below the dashboard badge.
enum { NAME_LEN = 9, NAME_EDIT = 90, NAME_CHAR = 100, NAME_SPACE = NAME_CHAR + 36,
       NAME_DASH, NAME_DELETE, NAME_SAVE };
static const char name_keys[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 -";
struct host_labels { char name[HOST_SLOTS + 1][NAME_LEN + 1]; };
static struct host_labels connection_names;
static int editing_slot = -1;
static char draft[NAME_LEN + 1];
static bool name_error;
static int load_labels(const char *key, size_t len, settings_read_cb read, void *arg, void *unused) {
  struct host_labels data;
  if ((key && *key) || len != sizeof data || read(arg, &data, len) != sizeof data) return 0;
  for (unsigned i = 0; i <= HOST_SLOTS; i++) {
    if (data.name[i][NAME_LEN]) return 0;
    for (unsigned j = 0; j < NAME_LEN; j++)
      if (!strchr(name_keys, data.name[i][j])) return 0;
  }
  connection_names = data;
  return 0;
}
static void name_key(int i) {
  size_t n = strlen(draft);
  name_error = false;
  if (i == NAME_DELETE && n) draft[n - 1] = 0;
  else if (i >= NAME_CHAR && i <= NAME_DASH && n < NAME_LEN) {
    if (i == NAME_SPACE && (!n || draft[n-1] == ' ')) return;
    draft[n] = name_keys[i - NAME_CHAR];
    draft[n + 1] = 0;
  } else if (i == NAME_SAVE) {
    while (n && draft[n-1] == ' ') draft[--n] = 0;
    struct host_labels next = connection_names;
    memcpy(next.name[editing_slot], draft, sizeof draft);
    if (memcmp(&next, &connection_names, sizeof next) && settings_save_one("panel/names1", &next, sizeof next)) {
      name_error = true;
      return;
    }
    connection_names = next;
    editing_slot = -1;
  }
}
static int name_grid(int px, int py) {
  bool draw = px < 0;
  int cols = TALL ? 6 : 9, rows = 36 / cols;
  int top = TALL ? 96 : 76, pitch = (PANEL_H - top - 4) / (rows + 1);
  if (draw) {
    char id[] = "BT1";
    id[2] = '0' + editing_slot;
    text(12, TALL ? 60 : 50, editing_slot ? id : "USB", 2, MINT);
    text(72, TALL ? 60 : 50, name_error ? "SAVE ERROR" : *draft ? draft : "DEFAULT",
         2, name_error ? AMBER : *draft ? INK : DIM);
    box(72, TALL ? 80 : 68, 108, 2, DIM);
  }
  static const char *const actions[] = {"SP", "-", "DEL", "SAVE"};
  for (int k = 0; k < 40; k++) {
    int w = (PANEL_W - 12) / (k < 36 ? cols : 4);
    int x = 8 + w * (k < 36 ? k % cols : k - 36);
    int y = top + pitch * (k < 36 ? k / cols : rows);
    bool active = k == 39 || (k == 38 ? *draft != 0 : strlen(draft) < NAME_LEN);
    if (draw) {
      char letter[] = {k < 36 ? name_keys[k] : 0, 0};
      const char *label = k < 36 ? letter : actions[k - 36];
      soft_tile(x, y, w - 4, pitch - 4, TILE);
      text(x + (w - 4) / 2 - 6 * (int)strlen(label), y + (pitch - 18) / 2,
           label, 2, !active ? DIM : k == 39 ? MINT : k == 38 ? AMBER : INK);
    } else if (active && px >= x && px < x + w - 4 && py >= y && py < y + pitch - 4)
      return NAME_CHAR + k;
  }
  return -1;
}
// Give the last 46px of a connection card to the editor, not the route action.
static int pencil_x(int card) { return TALL ? 239 : (card & 1) ? 447 : 213; }
static void connection_card(unsigned slot, const char *value, int colour, enum card_kind kind,
                            bool editable) {
  int card = slot ? slot + 1 : 0;
  char label[18];
  if (slot) snprintk(label, sizeof label, *connection_names.name[slot] ? "BT%u %s" : "BLUETOOTH %u",
                     slot, connection_names.name[slot]);
  else snprintk(label, sizeof label, "USB %s", connection_names.name[0]);
  menu_card(card, label, value, colour, kind);
  if (!editable) return;
  int pitch = menu_pitch(TALL, false), x = pencil_x(card);
  int y = (TALL ? 56 : 48) + (TALL ? card : card / 2) * pitch + (pitch - 6) / 2;
  box(x - 15, y - 15, 30, 30, kind == READOUT ? BG : TILE);
  box(x - 23, y - 18, 1, 36, DIM);
  for (int j = -6; j <= 6; j++) box(x + j - 2, y - j - 2, 5, 5, INK);
  box(x - 9, y + 7, 3, 3, INK);
  box(x + 6, y - 10, 4, 4, MINT);
}
static int connections_hit(int x, int y) {
  struct host_view v = host_status();
  if (v.phase == HOST_PIN) return pin_grid(x,y,v.seconds);
  if (editing_slot >= 0) return name_grid(x, y);
  int hit = menu_hit(TALL, x, y, false);
  if ((v.phase == HOST_IDLE || v.phase == HOST_READY) && (hit == 21 || hit >= 23) &&
      x >= pencil_x(hit - 21) - 23) return NAME_EDIT + (hit == 21 ? 0 : hit - 22);
  if (hit == 21) return hit;
  if (hit == 22 && v.phase != HOST_IDLE && v.phase != HOST_CLOSING) return CANCEL_HOST;
  if (hit >= 23 && hit <= 26 && (v.phase == HOST_IDLE ||
      (v.phase == HOST_READY && v.slot == (unsigned)(hit - 22)))) return hit;
  return -1;
}
static void connections_action(int i) {
  struct host_view v = host_status();
  if (v.phase == HOST_PIN) {
    if (i >= PIN_KEY && i < PIN_DELETE && pin_length < 6) {
      pin_number = pin_number * 10 + i - PIN_KEY;
      pin_length++;
    } else if (i == PIN_DELETE && pin_length) {
      pin_number /= 10;
      pin_length--;
    } else if (i == PIN_OK && pin_length == 6) {
      host_submit(pin_number);
      pin_clear();
    }
  } else if (editing_slot >= 0) name_key(i);
  else if (i >= NAME_EDIT && i <= NAME_EDIT + HOST_SLOTS &&
           (v.phase == HOST_IDLE || v.phase == HOST_READY)) {
    editing_slot = i - NAME_EDIT;
    memcpy(draft, connection_names.name[editing_slot], sizeof draft);
    name_error = false;
  } else if (i == 21) host_output(false);
  else if (i == CANCEL_HOST && v.phase != HOST_IDLE && v.phase != HOST_CLOSING) host_stop();
  else if (i >= 23 && i <= 26) {
    unsigned slot = i - 22;
    if (v.phase == HOST_IDLE) host_start(slot);
    else if (v.phase == HOST_READY && slot == v.slot) host_output(true);
  }
}
static void connections_draw(void) {
  struct host_view v = host_status();
  if (v.phase == HOST_PIN) { pin_grid(-1, -1, v.seconds); return; }
  if (editing_slot >= 0) { name_grid(-1, -1); return; }
  bool editable = v.phase == HOST_IDLE || v.phase == HOST_READY;
  unsigned output = host_output_slot();
  connection_card(0, usb_ready() ? "ACTIVE" : usb_connected() ? "USE USB" : "OFFLINE",
            usb_ready() ? MINT : INK, output ? CHOICE : SELECTED, editable);
  char label[20];
  if (v.phase == HOST_IDLE) menu_card(1, "BLUETOOTH", "CHOOSE SLOT", DIM, READOUT);
  else if (v.phase == HOST_READY)
    menu_card(1, v.digitizer ? "KEYS AND PAD" : v.mouse ? "KEYS AND MOUSE" : "KEYBOARD", "DISCONNECT", AMBER, OPEN_PAGE);
  else if (v.phase == HOST_FAILED) menu_card(1, "LINK FAILED", "DISMISS", AMBER, OPEN_PAGE);
  else if (v.phase == HOST_CLOSING) menu_card(1, "BLUETOOTH", "CLOSING", DIM, READOUT);
  else {
    snprintk(label, sizeof label, "%s  %uS", v.phase == HOST_SEARCH ? "SHUNIU" : "CONNECTING", v.seconds);
    menu_card(1, label, "CANCEL", AMBER, OPEN_PAGE);
  }
  for (unsigned slot = 1; slot <= HOST_SLOTS; slot++) {
    bool active = output == slot, linked = slot == v.slot && v.phase == HOST_READY;
    bool enabled = v.phase == HOST_IDLE || linked;
    const char *action = active ? "ACTIVE" : linked ? "USE KEYBOARD" :
        slot == v.slot && host_pending(v.phase) ? "WAITING" :
        v.saved & BIT(slot-1) ? (enabled ? "RECONNECT" : "SAVED") : (enabled ? "PAIR NEW" : "EMPTY");
    connection_card(slot, action, linked ? MINT : enabled ? INK : DIM,
              active ? SELECTED : linked ? CHOICE : enabled ? OPEN_PAGE : READOUT, editable);
  }
}
