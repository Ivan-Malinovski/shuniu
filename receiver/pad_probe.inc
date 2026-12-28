// Render underneath the feedback ring, never in the sample or USB path.
// Live readout: 4 x 20. After motion, switch to a 40 x 8 trace on lift.
static uint32_t probe_painted;
static void probe_draw(void) {
  const struct pad_probe *p = &probe;
  int x = (PANEL_W - 240) / 2, y = 60 + (CONTENT_END - 97 - 80) / 2;
  char line[32];
  box(x, y, 240, 80, TILE);
  if (!p->samples) {
    text(x, y + 13, "NATIVE MOTION TEST", 2, AMBER);
    text(x, y + 33, p->mixed ? "USE ONE FINGER" : "MOVE VERY SLOWLY", 2, INK);
    text(x, y + 53, "LIFT TO READ", 2, DIM);
  } else if (!p->held && p->changes) {
    text(x, y, "FIRST", 1, MINT);
    snprintk(line, sizeof line, "%d %d", p->first_dx, p->first_dy);
    text(x, y + 10, line, 1, INK);
    text(x, y + 30, "DELTA", 1, AMBER);
    snprintk(line, sizeof line, "%d %d", p->x - p->x0, p->y - p->y0);
    text(x, y + 40, line, 1, INK);
    snprintk(line, sizeof line, "N%u", MIN(p->samples, 99999u));
    text(x, y + 60, line, 1, DIM);
    text(x + 78, y, "SAMPLE     MS    DX    DY", 1, MINT);
    for (unsigned i = 0; i < p->changes; i++) {
      const struct probe_step *step = &p->steps[i];
      snprintk(line, sizeof line, "%6u %6u %5d %5d", MIN(step->sample, 99999u),
               MIN(step->ms, 999999u), step->dx, step->dy);
      text(x + 78, y + 10 + 10 * i, line, 1, i ? INK : AMBER);
    }
  } else {
    snprintk(line, sizeof line, "%s %d %d N%u", p->held ? "RAW" : "END", p->x, p->y,
             MIN(p->samples, 99999u));
    text(x, y + 3, line, 2, INK);
    snprintk(line, sizeof line, "DELTA %d %d", p->x - p->x0, p->y - p->y0);
    text(x, y + 23, line, 2, INK);
    if (p->first_sample) {
      snprintk(line, sizeof line, "FIRST %d %d", p->first_dx, p->first_dy);
      text(x, y + 43, line, 2, MINT);
      snprintk(line, sizeof line, "AT %uMS N%u", MIN(p->first_ms, 999999u),
               MIN(p->first_sample, 99999u));
      text(x, y + 63, line, 2, AMBER);
    } else {
      text(x, y + 43, p->held ? "WAITING FOR MOTION" : "NO RAW CHANGE", 2, AMBER);
      text(x, y + 63, "FIRST --", 2, DIM);
    }
  }
  probe.dirty = false;
  probe_painted = k_uptime_get_32();
}
static bool probe_due(void) {
  return pad_route(native_pad) == USB_NATIVE && probe.dirty && (!probe.held || k_uptime_get_32() - probe_painted >= 100);
}
