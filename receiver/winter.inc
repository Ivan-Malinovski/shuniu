// A single asymmetric snow peak balances the original cabin. Keep movement
// confined to the native chimney plume; the light changes with the hour.
static void winter(uint16_t *out, const uint8_t *src, int hour) {
  const int w = PANEL_W, ground = CONTENT_END - 56;
  const int cx = TALL ? 146 : 368;
  const bool compact = !TALL && tray;
  const bool night = light_at(hour) == NIGHT;
  const struct sky_stop sky = weather(hour);
  const uint16_t tile = display_color(4);
  const uint16_t zenith = mix565(tile, sky.top, 162);
  const uint16_t rim = mix565(sky.rim, sky.sun, night ? 12 : 64);
  const int horizon = ground - (TALL ? 43 : compact ? 7 : 19);
  const int clear = TALL ? 144 : 116;
  // Carry the same soft gradient across the whole sky, without a clock mask.
  for (int y = 0; y < ground; y++) {
    int t = MAX(0, y - clear) * 256 / (horizon - clear);
    t = MIN(t, 256);
    int smooth = t * t * (768 - 2 * t) / 65536;
    int tint = MIN(y, clear) * 35 / clear;
    uint16_t c = mix565(zenith, rim, tint + smooth * 221 / 256);
    art_box(out, 0, y, w, 1, c);
  }
  // The disc stays to the right of the clock or below it in portrait.
  int step = night ? (hour + 4) % 10 : hour - 6;
  int sx = TALL ? 181 + 3 * step : 246 + step;
  int sy = (TALL      ? (tray ? 185 : 233)
            : compact ? 68
                      : 100) +
           abs(step - 6) * (compact || (TALL && tray) ? 2 : 7);
  int r = compact ? 9 : 13;
  int halo = TALL ? 3 * r : MIN(3 * r, sx - 220);
  sky_light(out, sx, sy, halo, sky.sun, night ? 49 : 88);
  sky_light(out, sx, sy, 2 * r, sky.sun, 64);
  for (int j = -r; j <= r; j++)
    for (int i = -r; i <= r; i++)
      if (i * i + j * j <= r * r &&
          (!night || (i - 5) * (i - 5) + (j + 4) * (j + 4) >= r * r))
        out[(sy + j) * w + sx + i] = sky.sun;

  // Draw the two faces in long, quiet planes. The snow line is independent
  // of the silhouette so the cap reads as snow rather than a white outline.
  static const struct {
    int x, rise, snow;
  } ridge[] = {{0, 23, 0},   {54, 29, 0},  {80, 42, 0},   {90, 44, 0},
               {103, 55, 6}, {111, 58, 3}, {128, 73, 21}, {139, 64, 15},
               {146, 55, 4}, {156, 52, 7}, {176, 36, 0},  {193, 31, 0},
               {225, 17, 0}, {324, 25, 0}, {405, 15, 0},  {480, 28, 0}};
  uint16_t stone = mix565(zenith, sky.rim, 92);
  uint16_t mist = mix565(stone, rim, night ? 47 : 98);
  uint16_t frost = mix565(rgb565(0xdce9ff), sky.sun, 80);
  int height = MIN(TALL ? 98 : 57, ground - clear - 3);
  // A distant skyline in the saddle only. Blend with the sky already
  // behind it, then let the near slope and cabin occlude its lower edge.
  static const struct {
    int x, rise;
  } far[] = {{160, 25}, {180, 34}, {194, 43}, {204, 37}, {210, 38}, {224, 29},
             {236, 33}, {250, 42}, {264, 31}, {272, 35}, {284, 28}, {308, 19}};
  int far_seg = 1;
  int seg = 1;
  for (int x = 0; x < w; x += 2) {
    int u = x * 480 / w;
    while (u >= ridge[seg].x)
      seg++;
    int t = (u - ridge[seg - 1].x) * 256 / (ridge[seg].x - ridge[seg - 1].x);
    int rise = ridge[seg - 1].rise * (256 - t) + ridge[seg].rise * t;
    int snow = ridge[seg - 1].snow * (256 - t) + ridge[seg].snow * t;
    int peak = ground - rise * height / (73 * 256);
    int cap = snow * height / (73 * 256);
    if (u >= far[0].x && u < far[ARRAY_SIZE(far) - 1].x) {
      while (u >= far[far_seg].x)
        far_seg++;
      int lo = far[far_seg - 1].x, hi = far[far_seg].x;
      int h = (hi - u) * far[far_seg - 1].rise + (u - lo) * far[far_seg].rise;
      int crest = ground - h * height / ((hi - lo) * 73);
      for (int y = crest; y < peak; y++) {
        int haze = (night ? 78 : 56) - (y - crest) * 24 / (peak - crest);
        art_box(out, x, y, 2, 1, mix565(out[y * w + x], zenith, haze));
      }
    }
    for (int y = peak; y < ground; y++) {
      int d = y - peak;
      bool lit = u >= 128 - d / 2;
      uint16_t c = mix565(stone, lit ? mist : zenith, lit ? 115 : 56);
      if (d < cap)
        c = mix565(stone, frost, (lit ? 193 : 109) / (night ? 2 : 1));
      int fade = d * 210 / (ground - peak);
      art_box(out, x, y, 2, 1, mix565(c, mist, fade));
    }
  }
  // Split the native foreground at the cabin wall. In landscape the left
  // stand of firs frames the peak; the cabin and right stand move inboard.
  const int shift = TALL ? 0 : 38;
  for (int y = 39; y < ground; y++) {
    for (int x = 0; x < w; x++) {
      int at = y * w + x;
      unsigned slot = src[at];
      if (y < clear && (TALL || x < 220)) {
        if (slot != 4)
          out[at] = display_color(slot);
        continue;
      }
      bool hut = abs(x - cx) <= 34 && y >= ground - 36;
      bool roof = abs(x - cx) <= 42 && y >= ground - 63 && slot == 1;
      bool plume = x >= cx + 13 && x < cx + 35 && y >= ground - 95 && slot == 5;
      if (slot == 0 || hut || roof || plume) {
        // The bottom of the roof extends eight pixels beyond the wall.
        // Keep its dark eaves with the cabin, not the nearby branches.
        bool eaves = x >= cx - 42 && y >= ground - 39 && y < ground - 28;
        int dest = at - shift;
        if (!TALL && x >= cx - 109 && x < cx - 34 && !eaves) {
          int dx = x - (cx - 109), dy = ground - 1 - y;
          int left = 13 + (compact ? dx / 3 : dx * 4 / 5);
          int row = ground - 1 - (compact ? dy / 3 : dy * 4 / 5);
          dest = row * w + left;
        }
        out[dest] = plume ? mix565(out[dest], display_color(5), 170)
                          : display_color(slot);
      } else if (night && slot == 5 && y < horizon) {
        out[at] = mix565(out[at], display_color(5), 105);
      }
    }
  }
}
