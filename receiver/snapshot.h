#pragma once
#include <zephyr/kernel.h>
// HID feature report 7: report id, state, offset (LE), total (LE), 58 bytes.
// Extended request S 01 RGB6: state 4 uses 58-byte packet indices and
// packet count rather than 16-bit byte offsets. Last packet is zero padded.
#ifdef CONFIG_SHUNIU_COLOUR
#define SNAPSHOT_BYTES (480u * 272 * 2)
#define SNAPSHOT_PACKETS ((SNAPSHOT_BYTES + 57) / 58)
extern const uint8_t *snapshot_rgb;
#endif
extern atomic_t snapshot_state, snapshot_palette;
extern uint8_t snapshot_data[24576];
extern uint16_t snapshot_size;
