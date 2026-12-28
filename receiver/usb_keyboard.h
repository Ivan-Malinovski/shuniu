#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

// Keep numbered packets in the queue, even across a protocol switch. The
// default ZMK 6KRO body already has the boot modifier and reserved bytes.
enum { KB_ID = 1, KB_BYTES = 9 };
static inline unsigned usb_packet(uint8_t *dst, const uint8_t *src, unsigned len, bool boot) {
    if (boot && (len != KB_BYTES || src[0] != KB_ID)) return 0;
    memcpy(dst, src + boot, len - boot);
    return len - boot;
}
// Compare sets, not occupied slots. Releases, repeats and route cleanup must
// not wake a sleeping PC, even when a modifier is still down.
static inline bool usb_new_key(const uint8_t *old, const uint8_t *now) {
    if (now[1] & ~old[1]) return true;
    for (unsigned i = 3; i < KB_BYTES; ++i)
        if (now[i] && !memchr(old + 3, now[i], KB_BYTES - 3)) return true;
    return false;
}
