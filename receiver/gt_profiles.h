// SPDX-License-Identifier: MIT
#pragma once
#include "gt_precision.h"
#include <string.h>

// Mode 0 restores stock. Modes 1..9 select precision with filter 0..8.
static inline void gt_set_fields(uint8_t *cfg, unsigned mode) {
  unsigned scale = mode ? 4 : 1;
  cfg[1] = (uint8_t)(480 * scale); cfg[2] = (480 * scale) >> 8;
  cfg[3] = (uint8_t)(272 * scale); cfg[4] = (272 * scale) >> 8;
  cfg[9] = mode ? mode - 1 : 8;
  cfg[15] = mode ? 2 : 5;
  cfg[184] = 0;
  for (int i = 0; i < 184; i++) cfg[184] -= cfg[i];
}
// Hardware compatibility fingerprint, not authentication. No calibration payload.
static inline bool gt_supported(const uint8_t *cfg) {
  unsigned scale = gt_scale(cfg);
  if (!((scale == 1 && cfg[9] == 8 && cfg[15] == 5) ||
        (scale == 4 && cfg[9] <= 8 && cfg[15] == 2))) return false;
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
