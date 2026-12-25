// Undo two-pixel strokes in reverse order so coincident fingers restore exactly.
static struct stroke { uint16_t x, y; uint8_t colors; } strokes[MT_SLOTS * 33 * 2];
static unsigned stroke_count;
static unsigned pad_color(int x, int y) {
  int w = 1, h = 1;
  native_rect(turn, &x, &y, &w, &h);
  return (pixels[y * 240 + x / 2] >> ((x & 1) * 4)) & 15;
}
static void pad_stroke(int x, int y) {
  if (!content_dx) {
    strokes[stroke_count++] = (struct stroke){x, y, pad_color(x,y) | (pad_color(x+1,y) << 4)};
  }
  box(x, y, 2, 1, MINT);
}
static void restore_marks(void) {
  while (stroke_count) {
    struct stroke st = strokes[--stroke_count];
    box(st.x, st.y, 1, 1, palette[st.colors & 15]);
    box(st.x+1, st.y, 1, 1, palette[st.colors >> 4]);
  }
}
