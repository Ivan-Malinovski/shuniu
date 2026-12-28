// SPDX-License-Identifier: MIT
#pragma once
#include "gt_precision.h"
#include <string.h>

// Modes 0..9 retain the v1 factory / precision-filter mapping. Modes 10..15
// adjust only Noise_Reduction (0x8052) on an existing precision profile.
// 0x805D low nibble: raw 0 selects the controller default (4), not off.
// Keep the reserved high bits intact and allow only the observed baseline
// and the single-step trial on a precision table.
enum { GT_NOISE_BASE = 10, GT_NOISE_STOCK = 5, GT_MINI_BASE = 16,
       GT_FIRST_ON = 18, GT_FIRST_OFF = 19, GT_SHAPE_ON = 20, GT_SHAPE_OFF = 21,
       GT_SITO_ON = 22, GT_SITO_OFF = 23, GT_MODE_MAX = GT_SITO_OFF,
       GT_SWITCH1 = 0x804d - 0x8047, GT_SITO = 0x04,
       GT_SWITCH3 = 0x8070 - 0x8047, GT_SHAPE = 1,
       GT_MINI = 0x805d - 0x8047, GT_SWITCH2 = 0x804e - 0x8047, GT_FIRST_DIS = 0x20 };
static inline void gt_set_fields(uint8_t *cfg, unsigned mode) {
  // SITO is independent of 0x8052. Preserve axis, stretch and IRQ selection.
  if (mode == GT_SITO_ON || mode == GT_SITO_OFF) {
    if (mode == GT_SITO_OFF) cfg[GT_SWITCH1] &= ~GT_SITO;
    else cfg[GT_SWITCH1] |= GT_SITO;
  } else if (mode == GT_SHAPE_ON || mode == GT_SHAPE_OFF) {
    if (mode == GT_SHAPE_OFF) cfg[GT_SWITCH3] &= ~GT_SHAPE;
    else cfg[GT_SWITCH3] |= GT_SHAPE;
  } else if (mode == GT_FIRST_ON || mode == GT_FIRST_OFF) {
    // FirstFilter_Dis is active-low for enlarged first debounce. Preserve
    // the other Module_Switch2 bits, including the proximity settings.
    if (mode == GT_FIRST_OFF) cfg[GT_SWITCH2] |= GT_FIRST_DIS;
    else cfg[GT_SWITCH2] &= ~GT_FIRST_DIS;
  } else if (mode >= GT_MINI_BASE) {
    cfg[GT_MINI] = (cfg[GT_MINI] & 0xf0) | (mode - GT_MINI_BASE);
  } else if (mode >= GT_NOISE_BASE) {
    cfg[11] = mode - GT_NOISE_BASE;
  } else {
    unsigned scale = mode ? 4 : 1;
    cfg[1] = (uint8_t)(480 * scale); cfg[2] = (480 * scale) >> 8;
    cfg[3] = (uint8_t)(272 * scale); cfg[4] = (272 * scale) >> 8;
    cfg[9] = mode ? mode - 1 : 8;
    if (!mode) {
      cfg[11] = GT_NOISE_STOCK;
      cfg[GT_MINI] &= 0xf0;
      cfg[GT_SWITCH2] &= ~GT_FIRST_DIS;
      cfg[GT_SWITCH3] |= GT_SHAPE; // recognized factory table
      cfg[GT_SWITCH1] |= GT_SITO;
    }
    cfg[15] = mode ? 2 : 5;
  }
  cfg[184] = 0;
  for (int i = 0; i < 184; i++) cfg[184] -= cfg[i];
}
static inline bool gt_valid_fields(const uint8_t *cfg) {
  unsigned scale = gt_scale(cfg);
  unsigned mini = cfg[GT_MINI] & 15;
  return (scale == 1 && !mini && (cfg[GT_SWITCH1] & GT_SITO) &&
           (cfg[GT_SWITCH3] & GT_SHAPE) && !(cfg[GT_SWITCH2] & GT_FIRST_DIS) &&
           cfg[9] == 8 && cfg[11] == GT_NOISE_STOCK && cfg[15] == 5) ||
         (scale == 4 && mini <= 1 && cfg[9] <= 8 && cfg[11] <= GT_NOISE_STOCK && cfg[15] == 2);
}
// Hardware compatibility fingerprint, not authentication. No calibration payload.
static inline bool gt_supported(const uint8_t *cfg) {
  if (!gt_valid_fields(cfg)) return false;
  uint8_t stock[186];
  memcpy(stock, cfg, sizeof stock);
  gt_set_fields(stock, 0);
  uint32_t crc = UINT32_MAX;
  for (int i = 0; i < 186; ++i) {
    crc ^= stock[i];
    for (int j = 0; j < 8; ++j)
      crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320u : 0);
  }
  return ~crc == 0x6b9ff2e9u;
}
