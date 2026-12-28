#pragma once
#include "multitouch.h"

// HID over GATT sends the body only; the Report Reference carries the ID.
// Five parallel contacts (Tip:1, ID:3, X:12, Y:12) + Contact Count:4 = 144 bits.
// Fits even the minimum ATT MTU (23 - 3), with no rounding or fragmentation.
#define BLE_PAD_INPUT 4
#define BLE_PAD_MAXIMUM 5
struct ble_pad_body { uint8_t bytes[18]; };
_Static_assert(MT_SLOTS == 5 && MT_MAX < 4096, "Bluetooth touchpad bit widths");
static inline struct ble_pad_body ble_pad_pack(const struct mt_report *r) {
    struct ble_pad_body out = {0};
    for (unsigned i = 0; i < MT_SLOTS; ++i) {
        const struct mt_contact *c = &r->finger[i];
        uint32_t bits = (c->flags & 1u) | (c->id << 1) | ((uint32_t)c->x << 4) |
                        ((uint32_t)c->y << 16);
        bits <<= (i & 1u) * 4;
        unsigned start = i * 28 / 8;
        for (unsigned j = 0; j < 4; ++j) out.bytes[start+j] |= bits >> (j * 8);
    }
    out.bytes[17] |= r->count << 4;
    return out;
}

// Push/pop keeps the axes' centimetre units and ranges local to each finger.
// Contact count includes the slots reporting lifts, as on USB.
#define BLE_PAD_FINGER \
    0x09,0x22, 0xa1,2, 0xa4, \
    0x09,0x42, 0x25,1, 0x75,1, 0x81,2, \
    0x09,0x51, 0x25,4, 0x75,3, 0x81,2, \
    0x05,1, 0x09,0x30, 0x09,0x31, 0x55,0x0e, 0x65,0x11, \
    0x26,(MT_MAX & 255),MT_MAX >> 8, 0x46,(MT_MM10 & 255),MT_MM10 >> 8, \
    0x75,12, 0x95,2, 0x81,2, 0xb4, 0xc0
#define BLE_PAD_DESCRIPTOR \
    0x05,0x0d, 0x09,5, 0xa1,1, 0x85,BLE_PAD_INPUT, 0x15,0, 0x95,1, \
    BLE_PAD_FINGER, BLE_PAD_FINGER, BLE_PAD_FINGER, BLE_PAD_FINGER, BLE_PAD_FINGER, \
    0x09,0x54, 0x25,MT_SLOTS, 0x75,4, 0x81,2, \
    0x85,BLE_PAD_MAXIMUM, 0x09,0x55, 0x75,8, 0xb1,2, 0xc0

int shuniu_hog_pad_submit(const struct mt_report *report);
bool shuniu_hog_pad_resync(void);
void shuniu_hog_pad_release(void);
