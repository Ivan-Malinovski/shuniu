// SPDX-License-Identifier: MIT
// Key events from the Bluetooth receive context to the panel thread.
#pragma once
#include <stdbool.h>
#include <stdint.h>
struct paw_event {
  uint32_t stamp;
  uint8_t key;   // Lily58 position, or PAW_LOST on left disconnect or overflow
  bool down;
};
#define PAW_LOST 255
bool panel_paw(struct paw_event *event);  // false when the queue is empty
