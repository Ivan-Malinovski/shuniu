// SPDX-License-Identifier: MIT
#include "latency.h"
extern void lat_record(unsigned, uint32_t, uint16_t);
extern void lat_clear(unsigned);
extern void lat_dispatch(bool, uint32_t);
static int64_t clock_until;
K_SEM_DEFINE(probe_wake, 0, 1);
static struct k_spinlock clock_lock;
struct link_probe {
    struct bt_gatt_read_params read;
    struct lat_clock clock;
    atomic_t handle, busy, epoch;
    uint32_t sent, generation, last_ms, last_epoch;
};
static struct link_probe probes[ZMK_SPLIT_BLE_PERIPHERAL_COUNT];
static uint32_t lat_ticks(void) { return k_ticks_to_us_floor64(k_uptime_ticks()) / 100; }
unsigned lat_remaining(void) {
    k_spinlock_key_t k = k_spin_lock(&clock_lock);
    int64_t end = clock_until;
    k_spin_unlock(&clock_lock,k);
    return lat_seconds(k_uptime_get(), end);
}
void lat_run(bool enable) {
    int64_t end = enable ? k_uptime_get() + 60000 : 0;
    k_spinlock_key_t k = k_spin_lock(&clock_lock);
    clock_until = end;
    for (unsigned i=0; i<ARRAY_SIZE(probes); i++) {
        probes[i].clock.valid = false;
        atomic_inc(&probes[i].epoch);
    }
    k_spin_unlock(&clock_lock,k);
    if (enable) {
        lat_clear(LAT_LEFT); lat_clear(LAT_RIGHT);
        k_sem_give(&probe_wake);
    }
}
static void probe_reset(unsigned slot) {
    struct link_probe *p = &probes[slot];
    atomic_clear(&p->handle);
    atomic_inc(&p->epoch);
    k_spinlock_key_t k = k_spin_lock(&clock_lock);
    p->clock.valid = false;
    k_spin_unlock(&clock_lock,k);
    if (slot_side[slot]) lat_clear(LAT_LEFT + slot_side[slot]-1);
}
static uint8_t probe_reply(struct bt_conn *conn, uint8_t err, struct bt_gatt_read_params *params,
                           const void *data, uint16_t len) {
    struct link_probe *p = CONTAINER_OF(params, struct link_probe, read);
    uint32_t now = lat_ticks();
    k_spinlock_key_t k = k_spin_lock(&clock_lock);
    if (!err && data && len == 4 && p->generation == (uint32_t)atomic_get(&p->epoch))
        lat_sync(&p->clock, p->sent, now, sys_get_le32(data));
    k_spin_unlock(&clock_lock,k);
    atomic_clear(&p->busy);
    return BT_GATT_ITER_STOP;
}
static void probe_clock(struct bt_conn *conn, unsigned slot) {
    struct link_probe *p = &probes[slot];
    uint32_t now = k_uptime_get_32();
    if (!lat_remaining()) return;
    unsigned handle = atomic_get(&p->handle);
    if (!handle) return;
    uint32_t epoch = atomic_get(&p->epoch);
    k_spinlock_key_t k = k_spin_lock(&clock_lock);
    struct lat_clock c = p->clock;
    k_spin_unlock(&clock_lock,k);
    // Probe aggressively only while acquiring. A good clock needs fewer reads.
    unsigned interval = !c.valid || c.radius > 100 || lat_ticks()-c.local > 30000 ? 180 : 1400;
    if ((epoch == p->last_epoch && now - p->last_ms < interval) ||
        !atomic_cas(&p->busy,0,1)) return;
    p->last_ms = now;
    p->last_epoch = epoch;
    p->read = (struct bt_gatt_read_params){.func=probe_reply, .handle_count=1,
                                         .single={.handle=handle,.offset=0}};
    p->generation = epoch;
    p->sent = lat_ticks();
    if (bt_gatt_read(conn,&p->read)) atomic_clear(&p->busy);
}
static void probe_press(unsigned slot, unsigned side, uint32_t arrival, const uint8_t *stamp) {
    struct link_probe *p = &probes[slot];
    if (side > 1 || !atomic_get(&p->handle) || !lat_remaining()) return;
    k_spinlock_key_t k = k_spin_lock(&clock_lock);
    struct lat_clock c = p->clock;
    k_spin_unlock(&clock_lock,k);
    uint32_t delay, error;
    if (lat_estimate(&c,arrival,sys_get_le24(stamp),&delay,&error) && error <= 110)
        lat_record(LAT_LEFT+side,delay,error);
}

unsigned lat_quality(unsigned side) {
    if (!lat_remaining()) return 0;
    for (unsigned slot=0; slot<ARRAY_SIZE(probes); slot++) {
        if (slot_side[slot] != side+1) continue;
        k_spinlock_key_t k = k_spin_lock(&clock_lock);
        struct lat_clock c = probes[slot].clock;
        k_spin_unlock(&clock_lock,k);
        uint32_t age = lat_ticks() - c.local;
        if (c.valid && age <= 150000) return MIN(255u,c.radius+(age+1999)/2000);
    }
    return 0;
}
int peripheral_slot_index_for_conn(struct bt_conn *conn);
static void clock_visit(struct bt_conn *conn, void *unused) {
    int slot = peripheral_slot_index_for_conn(conn);
    if (slot < 0 || !slot_side[slot] || bt_conn_get_security(conn) < BT_SECURITY_L2) return;
    if (atomic_get(&key_sub[slot_side[slot]-1]) == 1) probe_clock(conn,slot);
}
// Do not accelerate RSSI reads, policy writes or power management for diagnostics.
static void clock_worker(void *a, void *b, void *c) {
    for (;;) {
        k_sem_take(&probe_wake, K_FOREVER);
        while (lat_remaining()) {
            bt_conn_foreach(BT_CONN_TYPE_LE, clock_visit, NULL);
            k_sem_take(&probe_wake,K_MSEC(197));
        }
    }
}
K_THREAD_DEFINE(clock_thread, 2304, clock_worker, NULL,NULL,NULL,12,0,0);
