// SPDX-License-Identifier: MIT
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

// 100 us units. No positions, report bytes, wall times or flash storage.
enum { LAT_RX, LAT_USB, LAT_LEFT, LAT_RIGHT, LAT_STREAMS, LAT_WINDOW = 128 };
struct lat_window { uint16_t data[LAT_WINDOW], count, next; };
struct lat_summary { uint16_t count, last, median, p95, p99, worst; };
static inline void lat_push(struct lat_window *w, uint32_t t) {
    if (t > UINT16_MAX) return;
    w->data[w->next] = t;
    w->next = (w->next + 1) % LAT_WINDOW;
    if (w->count < LAT_WINDOW) w->count++;
}
// Caller owns a private snapshot. Do not sort while holding the sample lock.
static inline struct lat_summary lat_summarize(struct lat_window *w) {
    unsigned n = w->count;
    if (!n) return (struct lat_summary){0};
    uint16_t last = w->data[(w->next + LAT_WINDOW - 1) % LAT_WINDOW];
    for (unsigned i = 1; i < n; i++) {
        uint16_t x = w->data[i];
        unsigned j = i;
        while (j && w->data[j-1] > x) { w->data[j] = w->data[j-1]; j--; }
        w->data[j] = x;
    }
    return (struct lat_summary){n,last,w->data[(n-1)/2],w->data[(95*n-1)/100],
                                w->data[(99*n-1)/100],w->data[n-1]};
}
struct lat_clock { uint32_t local, remote, radius; bool valid; };
static inline bool lat_sync(struct lat_clock *c, uint32_t start, uint32_t end, uint32_t stamp) {
    uint32_t rtt = end - start;
    if (!rtt || rtt > 500) return false;
    // The remote read happened between request and response. Intersect that
    // interval with the previous anchor projected to this remote timestamp.
    // All differences are relative to start, including across 32-bit wrap.
    int32_t lo = -2, hi = (int32_t)rtt + 2;
    uint32_t dt = stamp - c->remote;
    if (c->valid && dt <= 150000 && end - c->local <= 150000) {
        int32_t prediction = (int32_t)(c->local + dt - start);
        int32_t margin = c->radius + (dt + 1999)/2000 + 1;
        if (prediction - margin > lo) lo = prediction - margin;
        if (prediction + margin < hi) hi = prediction + margin;
        if (lo > hi) { c->valid = false; return false; }
    }
    *c = (struct lat_clock){start + lo + (hi-lo)/2, stamp, (hi-lo+1)/2, true};
    return true;
}
static inline bool lat_estimate(const struct lat_clock *c, uint32_t arrival, uint32_t remote,
                                uint32_t *delay, uint32_t *error) {
    uint32_t age = arrival - c->local;
    if (!c->valid || age > 150000) return false;
    // Subtract on the wire's 24-bit clock; reject samples predating this sync.
    uint32_t elapsed = (remote - c->remote) & 0xffffffu;
    *error = c->radius + (age + 1999)/2000; // allow 500 ppm relative drift
    if (elapsed > age + *error) return false;
    *delay = elapsed > age ? 0 : age - elapsed;
    return *delay <= UINT16_MAX;
}
void lat_read(unsigned stream, struct lat_summary *out, uint16_t *error);
void lat_run(bool enable);
unsigned lat_quality(unsigned side);
unsigned lat_remaining(void);
static inline unsigned lat_seconds(int64_t now, int64_t end) {
    return end > now ? (unsigned)((end-now+999)/1000) : 0;
}
