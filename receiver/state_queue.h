#pragma once
#include <stdbool.h>
#include <stdint.h>

// Caller serializes access. Normal traffic is FIFO. Once full, keep one final
// snapshot per source until the backlog drains. Never append behind a newer
// snapshot of the same source. Only for full state, not relative deltas.
#define STATE_QUEUE(name, type, depth, sources)                                  \
    struct name {                                                                \
        type fifo[depth], latest[sources];                                       \
        unsigned head, count, pending, cursor;                                           \
    };                                                                           \
    static inline void name##_sync(struct name *q) {                             \
        q->count = q->head = 0;                                                 \
        q->pending = (1u << (sources)) - 1;                                     \
    }                                                                            \
    static inline void name##_put(struct name *q, unsigned id, type value) {     \
        if (id >= (sources)) return;                                             \
        q->latest[id] = value;                                                   \
        if (q->pending || q->count == (depth)) q->pending |= 1u << id;           \
        else q->fifo[(q->head + q->count++) % (depth)] = value;                 \
    }                                                                            \
    static inline bool name##_get(struct name *q, type *out) {                   \
        if (q->count) {                                                          \
            *out = q->fifo[q->head];                                             \
            q->head = (q->head + 1) % (depth);                                  \
            q->count--;                                                          \
            return true;                                                         \
        }                                                                        \
        if (!q->pending) return false;                                           \
        unsigned id = q->cursor;                                                 \
        while (!(q->pending & (1u << id))) id = (id + 1) % (sources);           \
        q->cursor = (id + 1) % (sources);                                       \
        q->pending &= ~(1u << id);                                              \
        *out = q->latest[id];                                                    \
        return true;                                                             \
    }
