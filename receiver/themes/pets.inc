// SPDX-License-Identifier: MIT
// Shunya, the slapping cat. 190 x 142 px on a 2 px grid (95 x 71 units).
// Original artwork. Drawn from x - 105 to x + 85 and y - 10 to y + 132.
// A loaf with stubby mitts leans over a split keyboard and flattens it.
// Everything derives from time since the press, so dropped frames never stall it.
#define SLAP_W 85
#define SLAP_H 66
#define SLAP_LEFT 10 // the board sticks out past the cat, and the lines past that
#define SLAP_HEAD 5  // room above for a jump
#define SLAP_NAP 20000u
struct smack { uint32_t stamp; int key; };  // stamp 0: never. key: ZMK position
#define EDGE 0x0000
static int slap_x, slap_y, slap_lean;

static void sb(int u, int v, int w, int h, int c) {
  u += slap_lean;
  if (u < -SLAP_LEFT) { w += u + SLAP_LEFT; u = -SLAP_LEFT; }
  if (v < -SLAP_HEAD) { h += v + SLAP_HEAD; v = -SLAP_HEAD; }
  if (u + w > SLAP_W) w = SLAP_W - u;
  if (v + h > SLAP_H) h = SLAP_H - v;
  if (w > 0 && h > 0) box(slap_x + 2 * u, slap_y + 2 * v, 2 * w, 2 * h, c);
}
static void blob(int u, int v, int rx, int ry, int c) {
  for (int j = -ry; j <= ry; j++) {
    int w = rx;
    while (w > 0 && (4*w*w - 4*w + 1) * ry * ry + 4*j*j * rx * rx > 4*rx*rx*ry*ry + 2*rx*rx*ry) w--;
    sb(u - w, v + j, 2 * w + 1, 1, c);
  }
}
#ifdef SHUNIU_CUSTOM_LAYOUT
#include "layout_generated.h"
static void slap_cell(int key, int side, int *col, int *row) {
  (void)side;
  *col = layout_cells[key][1]; *row = layout_cells[key][2];
}
#else
#define LAYOUT_COUNT 58
// Lily58 position to column (0 outside .. 5 inside) and row (4 thumbs).
static void slap_cell(int key, int side, int *col, int *row) {
  if (key < 36) { *row = key / 12; *col = key % 12; }
  else if (key < 50) { *row = 3; *col = key - 36; if (*col > 6) (*col)--; if (*col > 5 && !side) *col = 5; }
  else { *row = 4; *col = key - 50 + 2; if (key >= 54) *col = 6 + key - 54; }
  if (side) *col = 11 - *col;
  *col = MAX(0, MIN(5, *col));
}
static const uint8_t slap_keys[6] = {14, 25, 26, 27, 24, 53};
#endif
// Game mode: only WASD, shift and space for a while. The cat gears up.
enum { GW, GA, GS, GD, GSHIFT, GSPACE };
static struct {
  struct smack hit[2];
  uint32_t since[6], last, stray_at, flip, aim_at;
  uint8_t held, run, moves, stray, recent, paired;
  bool game;
  int8_t from[2], to[2];          // mouse offset, easing between flicks
} play;
#define HELD(k) (play.held >> (k) & 1)
static void slap_flick(uint32_t now) {
  uint32_t h = (now + play.run * 977u) * 2654435761u;
  for (int i = 0; i < 2; i++) play.from[i] = play.to[i];
  play.to[0] = (int)(h >> 20) % 7 - 3;
  play.to[1] = (int)(h >> 10 & 1023) % 3 - 1;
  play.aim_at = now;
}
static void slap_mode(bool game, uint32_t now) {
  if (play.game == game) return;
  play.game = game; play.flip = now; play.stray = 0;
}
// Every matrix event, press and release, goes through here.
static void slap_key(int key, bool down, uint32_t now) {
  int g = -1;
  for (int i = 0; i < 6; i++) if (slap_keys[i] == key) g = i;
  if (!down) { if (g >= 0) play.held &= ~BIT(g); play.last = now; return; }
#ifdef SHUNIU_CUSTOM_LAYOUT
  bool left = !layout_cells[key][0];
#else
  bool left = key < 36 ? key % 12 < 6 : key < 50 ? key < 43 : key < 54;
#endif
  if (now - play.last > 3000 && !play.held) play.run = play.moves = 0;
  if (now - play.stray_at > 4000) play.stray = 0;
  play.hit[!left] = (struct smack){now, key};
  play.last = now;
  if (g < 0) {                    // reload or open a door, fine. Three is typing
    play.recent = play.paired = 0;
    play.run = play.moves = 0; play.stray++; play.stray_at = now;
    if (play.stray >= 3) slap_mode(false, now);
    return;
  }
  if (g < GSHIFT) {
    // Pair distinct direction presses, not Shift, Space or repeated letters.
    // Either member can be the long hold, even if the other was just tapped.
    play.paired &= ~BIT(g);
    for (int i = 0; i < GSHIFT; i++) {
      if (now - play.since[i] > 3000) play.recent &= ~BIT(i);
      if (i != g && (play.recent & BIT(i))) play.paired |= BIT(g) | BIT(i);
    }
    play.recent |= BIT(g);
  }
  play.held |= BIT(g); play.since[g] = now;
  play.run = MIN(play.run + 1, 200);
  if (g < GSHIFT) play.moves = MIN(play.moves + 1, 200);
  if (play.stray && play.run % 2 == 0) play.stray--;
  if (play.run >= 8 && play.moves >= 4) slap_mode(true, now);
  slap_flick(now);
}
static void slap_watch(uint32_t now) {
  for (int i = 0; i < GSHIFT; i++)
    if (HELD(i) && (play.paired & BIT(i)) && now - play.since[i] >= 700) slap_mode(true, now);
  if (play.game && !play.held && now - play.last > 12000) slap_mode(false, now);
  if (play.game && play.held && now - play.aim_at > 900) slap_flick(now);
}
static int slap_gear(uint32_t now) {  // 0 typing .. 100 fully geared up
  int t = play.flip ? MIN(1000u, now - play.flip) : 1000;
  return play.game ? MIN(100, t * 10 / 26) : MAX(0, 100 - t * 10 / 16);
}
static int slap_rgb(int i, uint32_t now) {
  static const uint16_t wheel[] = {0xf249, AMBER, 0xfe29, MINT, DIM, 0xfdfd};
  return wheel[(i + now / 280) % 6];
}
// The desk, chin and face all follow one diagonal, 2 down for 9 across.
#define LEAN(u) (((u) * 2 + 90) / 9 - 10)  // rounds down left of zero too
struct limb {
  int u, v, rx, ry;   // palm centre and radii
  int jolt, face;     // board offset; 0 pads forward, 1 edge on, 2 flat
  int hit;            // contact in progress
};
static struct limb slap_limb(int side, const struct smack *s, uint32_t now, bool nap) {
  static const int8_t dip[] = {3, 2, -1, 0};
  uint32_t age = s->stamp ? now - s->stamp : 100000u;
  int col = 2, row = 1;
  if (s->stamp) slap_cell(s->key, side, &col, &row);
  // Lean towards the key without stretching: a mitt has almost no reach.
  int ru = side ? 61 : 13, rv = side ? 27 : 17;
  int hu = side ? 61 - col * 2 : 8 + col * 2, hv = 31 + LEAN(hu) + row;
  struct limb l = {ru, rv, 6, 6, 0, 0, 0};
  if (nap) {
    l = (struct limb){hu, 31 + LEAN(hu), 7, 3, 0, 2, 0};
  } else if (age < 58) {          // no wind-up: the first frame is the slap
    int n = age >= 42;
    l = (struct limb){hu, hv + 1 - n, age < 16 ? 10 : 9 - n, 3 + n, dip[age / 16], 2, 1};
  } else if (age < 130) {         // and it is gone again
    static const int8_t rise[] = {48, 88, 112, 118, 110, 104};
    int p = rise[(age - 58) / 12];
    l.u = hu + (ru - hu) * MIN(p, 100) / 100;
    l.v = hv + (rv - hv) * p / 100;
    if (p < 60) { l.rx = 6; l.ry = 5; l.face = 1; }
  }
  return l;
}
// Left mitt camps over WASD and stays down for as long as a key is held.
static struct limb slap_camp(const struct smack *s, uint32_t now) {
  uint32_t age = s->stamp ? now - s->stamp : 100000u;
  int col = 2, row = 1, n = 0, cu = 0, cv = 0;
  if (age < 110) slap_cell(s->key, 0, &col, &row);
  if (age >= 50) {                // settle between everything still held
    for (int i = 0; i < 6; i++) if (HELD(i) && (i < GSHIFT || !(play.held & 15))) {
      int c, w; slap_cell(slap_keys[i], 0, &c, &w); cu += c * 4; cv += w * 2; n++;
    }
  }
  int hu = MIN(21, 5 + (n ? cu / n : col * 4)), hv = 29 + LEAN(hu) + (n ? cv / n : row * 2);
  if (age < 50) return (struct limb){hu, hv + 1, age < 16 ? 9 : 8, 3, age < 16 ? 2 : age < 32, 2, 1};
  if (n) return (struct limb){hu, hv, 7, 4, 0, 2, 0};
  int up = age < 80 ? 4 : 7;
  return (struct limb){age < 80 ? hu : 15, hv - up, 6, 5, 0, 1, 0};
}
static void slap_aim(uint32_t now, int *u, int *v) {
  int p = MIN(100u, (now - play.aim_at) * 100 / 160);
  *u = 57 + play.from[0] + (play.to[0] - play.from[0]) * p / 100;
  *v = 44 + play.from[1] + (play.to[1] - play.from[1]) * p / 100;
}
static void slap_mouse(int drop, uint32_t now) {
  for (int e = 1; e >= 0; e--)
    for (int u = 37 - e; u <= 76 + e; u++) {
      int v = 41 + LEAN(u - 37) + drop;
      sb(u, v - e, 1, 15 + 2 * e, e ? slap_rgb(u / 7, now) : TILE);
    }
  int u, v; slap_aim(now, &u, &v); v += drop;
  sb(u, v + 11, 1, 30, DUSK);     // cable
  blob(u, v + 5, 7, 7, EDGE);
  blob(u, v + 5, 6, 6, DIM);
  sb(u, v + 5, 1, 7, EDGE);       // buttons face the screen, so face us
  sb(u - 1, v + 7, 3, 3, EDGE);
  sb(u, v + 7, 1, 3, slap_rgb(2, now));
}
static void slap_board(int side, const struct limb *l, const struct smack *s, uint32_t now, int drop, bool game) {
  static const int8_t stagger[] = {2, 2, 1, 0, 0, 1};
  int col = -1, row = -1;
  if (s->stamp && now - s->stamp < 150) slap_cell(s->key, side, &col, &row);
  for (int layer = 0; layer < 4; layer++)
    for (int c = 0; c < 6; c++) {
      int u = side ? 71 - 6 * c : 6 * c - 3;
      int v = 30 + LEAN(u) + stagger[c] + l->jolt + drop, deep = c > 1 ? 15 : 12;
      if (layer == 0) sb(u - 2, v - 2, 9, deep + 5, EDGE);
      else if (layer == 1) sb(u - 1, v - 1, 7, deep + 3, game ? slap_rgb(c, now) : SKY);
      else if (layer == 2) sb(u - 1, v - 1, 7, deep + 1, TILE);
      else if (game) for (int r = 0; r < (c > 1 ? 5 : 4); r++) {
        int k = SKY;              // only the keys that matter are lit
        for (int i = 0; i < 6; i++) {
          if (slap_keys[i] >= LAYOUT_COUNT) continue;
          int gc, gr; slap_cell(slap_keys[i], 0, &gc, &gr);
          if (gc == c && gr == r) k = HELD(i) ? 0xffff : slap_rgb(c + r, now);
        }
        sb(u, v + 3 * r, 5, 2, k);
      } else for (int r = 0; r < (c > 1 ? 5 : 4); r++)
        sb(u, v + 3 * r, 5, 2, c == col && r == row ? MINT : r == 4 ? (c == 5 ? MINT : DIM)
                               : c == 0 ? AMBER : INK);
    }
}
static void slap_mitt(int side, const struct limb *l, int lift, int lean, int fur) {
  int su = (side ? 63 : 17) + lean, sv = (side ? 33 : 23) + lift;
  int n = MAX(1, MAX(abs(l->u - su), abs(l->v - sv)));
  for (int e = 1; e >= 0; e--) {
    int c = e ? EDGE : fur;
    // Taper from shoulder to palm. The outline starts below the shoulder,
    // so the mitt grows out of the body instead of sitting on top of it.
    for (int i = !e ? 0 : l->face < 2 && n < 14 ? n : n / 3; i <= n; i++) {
      int a = su + (l->u - su) * i / n, b = sv + (l->v - sv) * i / n;
      int r = 5 + (l->rx - 5) * i / n + e;
      sb(a - r, b - 1, 2 * r + 1, 3, c);
      sb(a - r + 1, b - 2 - e, 2 * r - 1, 5 + 2 * e, c);
    }
    blob(l->u, l->v, l->rx + e, l->ry + e, c);
  }
  int u = l->u, v = l->v;
  if (l->face == 0) {
    sb(u - 2, v + 1, 4, 3, DUSK);
    sb(u - 4, v - 1, 2, 2, DUSK);
    sb(u - 1, v - 3, 2, 2, DUSK);
    sb(u + 2, v - 1, 2, 2, DUSK);
  } else {
    int d = l->rx > 7 ? 3 : 2;
    sb(u - d, v + l->ry - 1, 1, 2, EDGE);
    sb(u + d, v + l->ry - 1, 1, 2, EDGE);
  }
}
// Impact lines, only while the mitt is down: they burst out, then break off.
static void slap_lines(const struct limb *l, const struct smack *s, uint32_t now) {
  static const int8_t ray[][2] = {{-88,-58},{-100,18},{-62,82},{62,82},{100,18},{88,-58}};
  int t = now - s->stamp;
  if (!s->stamp || t >= 58) return;
  int from = t < 20 ? 2 : t < 40 ? 4 : 6, len = t < 20 ? 6 : t < 40 ? 6 : 3;
  for (int e = 1; e >= 0; e--)
    for (int i = 0; i < 6; i++)
      for (int k = from; k < from + len; k++) {
        int w = k < from + len - 2 ? 2 : 1;   // fat at the paw, pointed at the tip
        sb(l->u + ray[i][0] * (l->rx + k) / 100 - e - (i < 3 && w > 1),
           l->v + ray[i][1] * (l->ry + k) / 100 - e, w + 2 * e, w + 2 * e,
           e ? EDGE : t < 20 ? 0xffff : 0xfe29);
      }
}
static int slap_edge(const int8_t (*p)[2], int u) {
  while (p[1][0] < u) p++;
  return p[0][1] + (p[1][1] - p[0][1]) * (u - p[0][0]) / (p[1][0] - p[0][0]);
}
static void slap_loaf(int lift, int ears, int flick, bool nap, int fur, int spot) {
  // Left cheek, near ear, long flat back, far ear, rump.
  static const int8_t top[][2] = {{9,22},{10,18},{13,14},{18,10},{23,7},{26,4},{29,0},{30,0},
    {33,4},{37,6},{47,9},{58,11},{61,11},{67,5},{68,5},{71,12},{75,19},{77,26},{78,32}};
  static const int8_t low[][2] = {{9,25},{12,27},{74,41},{76,40},{78,36}};
  int shade = fur == INK ? DIM : SKY;
  // Tail first. It whips up when a mitt lands, and asleep it slumps off the
  // rump and curls around the corner of the keyboard.
  static const int8_t curl[][2] = {{76,33},{77,34},{78,35},{79,36},{80,38},{80,40},{81,42},
    {81,44},{81,46},{80,48},{79,50},{77,51},{75,51},{73,50},{72,48}};
  for (int e = 1; e >= 0; e--)
    for (int i = 0; i < (nap ? 15 : 12); i++) {
      int u = nap ? curl[i][0] : 75 + (i < 5 ? i : 5) - (flick && i > 7 ? i - 7 : 0), v = nap ? curl[i][1] + lift : 33 + lift - i * (flick ? 2 : 1);
      sb(u - 1 - e, v - 1 - e, 4 + 2 * e, 3 + 2 * e, e ? EDGE : i > (nap ? 11 : 8) ? spot : fur);
    }
  for (int e = 1; e >= 0; e--)
    for (int u = 9; u <= 78; u++) {
      int t = slap_edge(top, u) + lift, b = slap_edge(low, u) + lift;
      // A blow presses the ears flat.
      if (ears && ((u > 23 && u < 36) || (u > 61 && u < 71)))
        t = MAX(t, (u < 36 ? 3 : 8) + lift);
      if (e) { sb(u - 1, t - 1, 3, b - t + 3, EDGE); continue; }
      sb(u, t, 1, b - t + 1, fur);
      if (u > 25 && u < 34) sb(u, t, 1, MAX(0, 5 + lift - t), spot);
      if (u > 63 && u < 71) sb(u, t + 2, 1, MAX(0, 12 + lift - t - 2), spot);
      int from = MAX(t, 18 + (78 - u) * 2 + lift);
      if (u > 68 && from <= b) sb(u, from, 1, b - from + 1, shade);
    }
}
static void slap_headset(int lift) {
  for (int e = 1; e >= 0; e--)    // band, a curve over the crown
    for (int i = 0; i <= 40; i++) {
      int j = 40 - i;
      int u = (16*j*j + 2*36*i*j + 59*i*i) / 1600, v = (13*j*j - 2*8*i*j + 18*i*i) / 1600 + lift;
      sb(u - 1 - e, v - e, 3 + 2 * e, 2 + 2 * e, e ? EDGE : i < 6 || i > 34 ? TILE : SKY);
    }
  for (int i = 0; i < 2; i++) {   // cups
    int u = i ? 59 : 16, v = (i ? 21 : 15) + lift;
    blob(u, v, 5, 6, EDGE);
    blob(u, v, 4, 5, SKY);
    blob(u, v, 2, 3, TILE);
  }
}
static void slap_mouth(int lift) {
  static const int8_t w[][2] = {{0,0},{1,1},{2,1},{3,1},{4,0},{4,1},{5,2},{6,2},{7,2},{8,1}};
  for (int i = 0; i < 10; i++) sb(34 + w[i][0], 20 + w[i][1] + lift, 1, 1, EDGE);
}
static void slap_focus(int lift, int look) {
  // Unbothered: heavy lids, eyes following the strafe, a bit of tongue.
  for (int i = 0; i < 2; i++) {
    int u = i ? 46 : 28, v = 17 + 4 * i + lift;
    sb(u - 1, v, 5, 1, EDGE);
    sb(u + look, v + 1, 3, 2, EDGE);
    sb(i ? u + 2 : u - 3, v + 4, 4, 1, DUSK);
  }
  slap_mouth(lift);
  sb(39, 22 + lift, 2, 2, DUSK);
}
static void slap_face(int lift, int mood) {
  // Deadpan. The keyboard has it coming.
  for (int i = 0; i < 2; i++) {
    int u = i ? 46 : 28, v = 17 + 4 * i + lift;
    if (mood) sb(u - 1, v + 1, 5, 1, EDGE);
    else sb(u, v, 3, 3, EDGE);
    sb(i ? u + 2 : u - 3, v + 4, 4, 1, DUSK);
  }
  slap_mouth(lift);
}
// Draw one frame. Returns false when nothing moved, so idle costs no pixels.
static bool slap_cat(int x, int y, uint32_t now, bool force) {
  static uint32_t prior;
  const struct smack *s = play.hit;
  slap_watch(now);
  int gear = slap_gear(now);
  bool game = gear > 50;
  uint32_t quiet = UINT32_MAX;
  for (int i = 0; i < 2; i++) quiet = MIN(quiet, s[i].stamp ? now - s[i].stamp : now);
  bool nap = quiet > SLAP_NAP && !gear, blink = quiet > 1200 && now % 3700 < 110;
  bool sway = quiet > 340 && !nap && now % 2600 < 240;
  uint32_t zz = nap ? now / 700 % 4 : 0;
  uint32_t still = 1 | nap << 1 | blink << 2 | zz << 3 | sway << 5;
  if (quiet > 320 && !gear && !force && prior == still) return false;
  prior = quiet > 320 && !gear ? still : 0;
  slap_x = x - SLAP_W; slap_y = y;
  int fur = silver ? DIM : INK, spot = silver ? SKY : AMBER;
  sb(-SLAP_LEFT, -SLAP_HEAD, SLAP_W + SLAP_LEFT, SLAP_H + SLAP_HEAD, BG);
  struct limb l[2] = {slap_limb(0, &s[0], now, nap), slap_limb(1, &s[1], now, nap)};
  if (game) {
    l[0] = slap_camp(&s[0], now);
    int u, v; slap_aim(now, &u, &v);
    bool click = s[1].stamp && now - s[1].stamp < 50;
    l[1] = (struct limb){u, v + click, 7, 4, 0, 2, 0};
  }
  bool bang = l[0].hit || l[1].hit;
  // The body drops into the blow and hops on the rebound.
  int lift = 2 + (nap ? 1 : bang ? (quiet < 32 ? 3 : 1) : quiet >= 58 && quiet < 110 ? -1 : 0), lean = 0;
  if (game) {                     // the cat plays along: strafe, crouch, jump
    lean = 2 * (HELD(GD) - HELD(GA));
    lift = 2 + HELD(GW) - HELD(GS) + 2 * HELD(GSHIFT);
    int t = play.since[GSPACE] ? MIN(1000u, now - play.since[GSPACE]) : 1000;
    if (t < 280) lift -= 5 * 4 * t * (280 - t) / (280 * 280);
    else if (t < 320) { lift += 2; l[0].jolt = 1; }
  }
  // The right half drops off the desk and a mouse comes up in its place.
  slap_board(0, &l[0], &s[0], now, 0, game);
  if (game) slap_mouse((100 - gear) * 26 / 50, now);
  else slap_board(1, &l[1], &s[1], now, gear * 26 / 50, false);
  slap_lean = lean;
  slap_loaf(lift, bang || gear, bang || sway || (game && play.held && now / 450 % 2), nap, fur, spot);
  if (game) slap_focus(lift, lean / 2);
  else slap_face(lift, nap || blink);
  if (gear) slap_headset(lift - (100 - gear) * 34 / 100);
  slap_lean = 0;
  for (int i = 0; i < 2; i++) slap_mitt(i, &l[i], lift, lean, fur);
  for (int i = 0; i < 2; i++) if (!i || !game) slap_lines(&l[i], &s[i], now);
  for (unsigned i = 0; i < zz; i++) {
    int u = 42 + 5 * i, v = 7 - 3 * i;
    sb(u, v, 3, 1, DIM); sb(u + 1, v + 1, 1, 1, DIM); sb(u, v + 2, 3, 1, DIM);
  }
  return true;
}
// Take every queued key event, even while another page is showing, so nothing
// stale plays back later and a held key is never left stuck.
static void slap_events(void) {
  struct paw_event e;
  while (panel_paw(&e)) {
    if (e.key < LAYOUT_COUNT) slap_key(e.key, e.down, e.stamp);
    else if (e.key == PAW_LOST) {  // lost link or dropped release
      play.held = play.recent = play.paired = play.run = play.moves = 0;
    }
  }
}
