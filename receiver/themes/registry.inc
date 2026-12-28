// SPDX-License-Identifier: MIT
// The array index is persistent. Append entries; never reorder or reuse IDs.
// A NULL face uses the built-in Winter / Lakeside scene. Motion periods in ms.
struct face_frame;
typedef void face_painter(const struct face_frame *);
enum tile_finish { STEPPED, GLASS, FLAT };
struct visual_theme {
  const char *name;
  uint16_t colors[8]; // BG, INK, MINT, AMBER, TILE, DIM, SKY, DUSK
  enum tile_finish finish;
  face_painter *paint;
  unsigned period;
  bool prefer_aa;
};
enum { LEGACY_THEMES = 3 };
#ifdef SHUNIU_FACES
static face_painter lagoon_face, noir_face;
#endif
static const struct visual_theme themes[] = {
    {"HEARTH", {THEME_PALETTE}, STEPPED, NULL, 0, false},
    {"FJORD", {0x08e4,0xe7bf,0x672f,0x6e9f,0x11a7,0xa658,0x5413,0xfb51}, STEPPED, NULL, 0, false},
    {"PLUM", {0x1905,0xff3f,0xb6df,0xfcf6,0x31aa,0xe5dc,0x9356,0xf34f}, STEPPED, NULL, 0, false},
#ifdef SHUNIU_FACES
    {"BLUE LAGOON+", {0x0129,0xffff,0xbfeb,0xff68,0x0250,0xbfff,0x1c98,0xfaca}, GLASS, lagoon_face, 140, true},
    {"NOIR DARK", {0,0xffff,0xe71c,0xffff,0x1082,0xbdf7,0x52aa,0x9cf3}, FLAT, noir_face, 0, true},
    {"NOIR LIGHT", {0xffff,0,0x18e3,0,0xef7d,0x4208,0xad55,0x630c}, FLAT, noir_face, 0, true},
#endif
};
_Static_assert(ARRAY_SIZE(themes) <= 256, "theme IDs are bytes");
static unsigned theme_count(void) {
  return colour_enabled ? ARRAY_SIZE(themes) : LEGACY_THEMES;
}
static const struct visual_theme *current_theme(void) {
  return &themes[prefs.theme];
}
static bool custom_face(void) { return current_theme()->paint != NULL; }

// Keep the two original panel/aa1 values stable for upgrades.
enum { AA_OFF, AA_ON, AA_AUTO };
static uint8_t aa_mode = AA_AUTO;
static bool use_aa(void) {
  return aa_mode == AA_AUTO ? current_theme()->prefer_aa : aa_mode == AA_ON;
}
