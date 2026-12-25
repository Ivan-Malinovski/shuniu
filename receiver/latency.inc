// SPDX-License-Identifier: MIT
#include "latency.h"
static struct lat_window lat_windows[LAT_STREAMS];
static uint16_t lat_errors[2][LAT_WINDOW];
static struct k_spinlock lat_lock;
void lat_record(unsigned stream, uint32_t ticks, uint16_t error) {
    k_spinlock_key_t k = k_spin_lock(&lat_lock);
    if (stream >= LAT_LEFT && ticks <= UINT16_MAX)
        lat_errors[stream-LAT_LEFT][lat_windows[stream].next] = error;
    lat_push(&lat_windows[stream], ticks);
    k_spin_unlock(&lat_lock,k);
}
void lat_clear(unsigned stream) {
    k_spinlock_key_t k = k_spin_lock(&lat_lock);
    lat_windows[stream].count = lat_windows[stream].next = 0;
    k_spin_unlock(&lat_lock,k);
}
void lat_read(unsigned stream, struct lat_summary *out, uint16_t *error) {
    struct lat_window copy;
    k_spinlock_key_t k = k_spin_lock(&lat_lock);
    copy = lat_windows[stream];
    *error = 0;
    if (stream >= LAT_LEFT)
        for (unsigned i=0; i<copy.count; i++)
            *error = MAX(*error, lat_errors[stream-LAT_LEFT][i]);
    k_spin_unlock(&lat_lock,k);
    *out = lat_summarize(&copy);
}
// ZMK raises position events synchronously on the split worker. Only attribute
// keyboard reports on that thread inside the press callback, never later timers.
static atomic_ptr_t lat_owner;
static uint32_t lat_start;
void lat_dispatch(bool active, uint32_t stamp) {
    if (active) lat_start = stamp;
    atomic_ptr_set(&lat_owner, active ? k_current_get() : NULL);
}
static void lat_report(uint8_t *buf) {
    buf[9] = lat_remaining();
    buf[62] = lat_quality(0);
    buf[63] = lat_quality(1);
    memcpy(buf+1, "L58S3:Z",7);
    buf[8] = 1;
    for (unsigned i=0; i<LAT_STREAMS; i++) {
        struct lat_summary s; uint16_t error;
        lat_read(i,&s,&error);
        uint16_t fields[] = {s.count,s.last,s.median,s.p95,s.p99,s.worst};
        for (unsigned j=0; j<6; j++) sys_put_le16(fields[j],buf+10+12*i+2*j);
        if (i>=LAT_LEFT) sys_put_le16(error,buf+58+2*(i-LAT_LEFT));
    }
}
