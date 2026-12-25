// SPDX-License-Identifier: MIT
#pragma once
#include "state_queue.h"
#include <string.h>

// A disconnect is a release boundary, not just another coalescible bitmap.
// While overflowing, remember it until the pending snapshot is consumed.
struct split_frame { uint32_t arrival; bool timed; uint8_t source, keys[POSITION_STATE_DATA_LEN]; };
STATE_QUEUE(split_frames, struct split_frame, 32, ZMK_SPLIT_BLE_PERIPHERAL_COUNT)
struct split_queue {
    struct split_frames frames;
    unsigned releases;
};
static inline void split_put_at(struct split_queue *q, unsigned source, const uint8_t *keys, bool timed, uint32_t arrival) {
    if (source >= ZMK_SPLIT_BLE_PERIPHERAL_COUNT) return;
    struct split_frame frame = {.source = source, .arrival = arrival,
        .timed = timed && !q->frames.pending && q->frames.count < 32};
    if (keys) memcpy(frame.keys, keys, sizeof(frame.keys));
    split_frames_put(&q->frames, source, frame);
    if (!keys && (q->frames.pending & (1u << source))) q->releases |= 1u << source;
}
static inline void split_put(struct split_queue *q, unsigned source, const uint8_t *keys) {
    split_put_at(q,source,keys,false,0);
}
static inline bool split_get(struct split_queue *q, struct split_frame *frame) {
    if (!q->frames.count && q->releases) {
        unsigned source = 0;
        while (!(q->releases & (1u << source))) ++source;
        q->releases &= ~(1u << source);
        *frame = (struct split_frame){.source = source};
        return true;
    }
    return split_frames_get(&q->frames, frame);
}
