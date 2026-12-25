#pragma once
#include <zephyr/kernel.h>
// HID feature report 7: report id, state, offset (LE), total (LE), 58 bytes.
extern atomic_t snapshot_state;
extern uint8_t snapshot_data[24576];
extern uint16_t snapshot_size;
