#include "canvas.inc"
#include "snapshot.h"
atomic_t snapshot_state;
uint8_t snapshot_data[24576];
uint16_t snapshot_size;
atomic_t snapshot_palette;
#ifdef CONFIG_SHUNIU_COLOUR
const uint8_t *snapshot_rgb;
#endif
// Keep the legacy 3-bit screenshot wire format; approximate sprite-only shades.
static const uint8_t preview_index[16] = {0, 1, 2, 3, 4, 5, 6, 7,
                                          0, 1, 5, 6, 5, 7, 7, 3};
// Encode between frames, never from USB callbacks. High 3 bits palette, low 5
// run - 1.
static void capture(void) {
  if (atomic_get(&snapshot_state) != 1)
    return;
#ifdef CONFIG_SHUNIU_COLOUR
  if (colour_buf && atomic_get(&snapshot_palette) == 2) {
    BUILD_ASSERT(sizeof colour_buf->snapshot == SNAPSHOT_BYTES);
    memcpy(colour_buf->snapshot, colour_buf->wire, SNAPSHOT_BYTES);
    snapshot_rgb = (const uint8_t *)colour_buf->snapshot;
    atomic_set(&snapshot_state, 4);
    return;
  }
#endif
  unsigned size = 0;
  if (atomic_get(&snapshot_palette)) {
    memcpy(snapshot_data, "RGB5", 4);
    size = 4;
    for (int i=0;i<8;i++) {
      uint16_t rgb=display_color(i);
      snapshot_data[size++]=rgb;
      snapshot_data[size++]=rgb>>8;
    }
  }
  unsigned start = size;
  for (int i = 0; i < 480 * 272; i++) {
    uint8_t c = preview_index[(pixels[i / 2] >> ((i & 1) * 4)) & 15] << 5;
    if (size > start && (snapshot_data[size - 1] & 224) == c &&
        (snapshot_data[size - 1] & 31) != 31)
      snapshot_data[size - 1]++;
    else if (size < sizeof snapshot_data)
      snapshot_data[size++] = c;
    else {
      atomic_set(&snapshot_state, 3);
      return;
    }
  }
  snapshot_size = size;
  atomic_set(&snapshot_state, 2);
}
