/*
 * Copyright (c) 2020 The ZMK Contributors
 *
 * SPDX-License-Identifier: MIT
 */

#include <zephyr/types.h>
#include <zephyr/init.h>

#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/uuid.h>
#include <zephyr/bluetooth/gatt.h>
#include <zephyr/bluetooth/hci.h>
#include <zephyr/settings/settings.h>
#include <zephyr/sys/byteorder.h>

#include <zephyr/logging/log.h>

LOG_MODULE_DECLARE(zmk, CONFIG_ZMK_LOG_LEVEL);

#include <zmk/stdlib.h>
#include <zmk/matrix.h>
#include <zmk/ble.h>
#include <zmk/behavior.h>
#include <zmk/sensors.h>
#include <zmk/split/transport/central.h>
#include <zmk/split/bluetooth/uuid.h>
#include <zmk/split/bluetooth/service.h>
#include <zmk/event_manager.h>
#include <zmk/events/position_state_changed.h>
#include <zmk/events/sensor_event.h>
#include <zmk/events/battery_state_changed.h>
#include <zmk/pointing/input_split.h>
#include <zmk/hid_indicators_types.h>
#include <zmk/physical_layouts.h>

atomic_t radio_init = ATOMIC_INIT(999), scan_error, link_error, scan_stage, left_rssi, left_attempts, first_drop;
static int start_scanning(void);
static void scan_later(struct k_work *w) { start_scanning(); }
static K_WORK_DELAYABLE_DEFINE(scan_retry, scan_later);

// Volatile trial: power cycling restores the configured timing. Process
// requests in the existing low-priority signal thread, never in USB callbacks.
#include "adaptive.h"
#include "paws.h"
static K_SEM_DEFINE(signal_wake, 0, 1);
static atomic_t target_latency = ATOMIC_INIT(CONFIG_ZMK_SPLIT_BLE_PREF_LATENCY);
atomic_t link_timing[2];
static atomic_t attempt_start[2], timing_generation[2];
atomic_t connect_ms[2], ready_ms[2], timing_requests[2], timing_rc[2];
atomic_t secure_ms[2], discover_ms[2], subscribe_ms[2];
static atomic_t overlap_allowed, serial_recovery;
// Preserve failures after a successful retry. Positive = controller status,
// negative = local error; never retain an address or key data.
atomic_t connect_failures[2], last_connect_error[2];
static void record_connect_failure(unsigned side, int error) {
    atomic_set(&serial_recovery, 1);
    if (side >= 2) return;
    atomic_set(&last_connect_error[side], error);
    atomic_inc(&connect_failures[side]);
}
static int phase_elapsed(unsigned side, atomic_t *previous) {
    int start = atomic_get(previous);
    if (start < 0) return -1;
    return (int)(k_uptime_get_32() - (uint32_t)atomic_get(&attempt_start[side])) - start;
}
static atomic_t secure_stamp[2], discover_stamp[2];
void panel_set_latency(unsigned latency) {
    if ((unsigned)atomic_set(&target_latency, latency) == latency) return;
    for (int i = 0; i < 2; i++) atomic_inc(&timing_generation[i]);
}

// Policy is persisted on the display only. Each new link needs its own ATT ack.
atomic_t power_mode = ATOMIC_INIT(1), power_ack[2];
static atomic_t custom_armed;
static atomic_t adaptive_latency = ATOMIC_INIT(30), sleep_armed, profile_epoch;
unsigned panel_half_policy(unsigned mode) {
    extern atomic_t dynamic_half[2];
    bool upgraded = atomic_get(&dynamic_half[0]) && atomic_get(&dynamic_half[1]);
    return half_policy(mode, upgraded ? atomic_get(&custom_armed) : atomic_get(&sleep_armed));
}
static atomic_t fixed_skip;
bool panel_fixed_skip(void) {
    return atomic_get(&power_mode) == ADAPTIVE && atomic_get(&fixed_skip);
}
void panel_override_skip(bool enabled) {
    atomic_set(&fixed_skip, enabled);
    k_sem_give(&signal_wake);
}
unsigned panel_latency(void) {
    if (panel_fixed_skip()) return 120;
    return atomic_get(&power_mode) == ADAPTIVE ? atomic_get(&adaptive_latency) : atomic_get(&target_latency);
}
static atomic_t test_started, trial_arm, trial_capable;
static atomic_t zero_since[2], quiet_since[2], held_keys[2], fallback[2];
static atomic_t tap_ms[2], adv_ms[2], fast_attempt[2], trial_pending;
// Last successful connection, not overwritten by an unsuccessful probe.
static atomic_t wake_record[2][6], peer_req[2], peer_done[2];

// Receiver uptime in ms: touch, attempt, subscription, first press, recovery.
atomic_t trial_stamp[5];
static void trial_cancel(void) { atomic_clear(&trial_arm); }
bool panel_testing(void) {
    uint32_t started = atomic_get(&test_started);
    return test_live(k_uptime_get_32(), started);
}
void panel_test(bool enable) {
    trial_cancel();
    atomic_clear(&fixed_skip);
    atomic_set(&test_started, enable ? k_uptime_get_32() : 0);
    atomic_clear(&custom_armed);
    atomic_clear(&sleep_armed);
    atomic_inc(&profile_epoch);
    k_sem_give(&signal_wake);
}
void panel_profile_changed(void) {
    trial_cancel();
    atomic_clear(&fixed_skip);
    atomic_clear(&test_started);
    atomic_clear(&custom_armed);
    atomic_clear(&sleep_armed);
    atomic_inc(&profile_epoch);
    for (int i = 0; i < 2; i++) atomic_inc(&timing_generation[i]);
    k_sem_give(&signal_wake);
}
atomic_t adaptive_seconds = ATOMIC_INIT(7200), dynamic_half[2];
static atomic_t dynamic_ack[2];
static atomic_t dynamic_handle[ZMK_SPLIT_BLE_PERIPHERAL_COUNT];
static atomic_t power_handle[ZMK_SPLIT_BLE_PERIPHERAL_COUNT];
static unsigned slot_side[ZMK_SPLIT_BLE_PERIPHERAL_COUNT];
atomic_t key_sub[2], frames[2], presses_by_side[2];
#define POSITION_STATE_DATA_LEN 16
// Presses and releases for the cat. If the panel stalls, new events are dropped.
K_MSGQ_DEFINE(paw_events, sizeof(struct paw_event), 64, 4);
static atomic_t paw_overflow;
bool panel_paw(struct paw_event *event) {
    if (!k_msgq_get(&paw_events, event, K_NO_WAIT)) return true;
    // A lost release must clear the visual held state after older presses drain.
    if (!atomic_clear(&paw_overflow)) return false;
    *event = (struct paw_event){.key = PAW_LOST};
    return true;
}
static void paw_push(unsigned key, bool down) {
    struct paw_event event = {k_uptime_get_32(), key, down};
    if (k_msgq_put(&paw_events, &event, K_NO_WAIT)) atomic_set(&paw_overflow, 1);
}
static void hold_snapshot(unsigned side, const uint8_t *keys) {
    if (side >= 2) return;
    bool held = false;
    for (unsigned j = 0; j < POSITION_STATE_DATA_LEN; j++) held |= keys[j] != 0;
    atomic_set(&held_keys[side], held);
}

enum peripheral_slot_state {
    PERIPHERAL_SLOT_STATE_OPEN,
    PERIPHERAL_SLOT_STATE_CONNECTING,
    PERIPHERAL_SLOT_STATE_CONNECTED,
};

struct peripheral_slot {
    enum peripheral_slot_state state;
    struct bt_conn *conn;
    struct bt_gatt_discover_params discover_params;
    struct bt_gatt_subscribe_params subscribe_params;
    struct bt_gatt_subscribe_params sensor_subscribe_params;
    struct bt_gatt_discover_params sub_discover_params, key_ccc, sensor_ccc;
    struct bt_gatt_read_params initial_keys;
    atomic_t received_keys, connected_at;
    uint16_t run_behavior_handle;
#if IS_ENABLED(CONFIG_ZMK_SPLIT_BLE_CENTRAL_BATTERY_LEVEL_FETCHING)
    struct bt_gatt_subscribe_params batt_lvl_subscribe_params;
    struct bt_gatt_read_params batt_lvl_read_params;
#endif /* IS_ENABLED(CONFIG_ZMK_SPLIT_BLE_CENTRAL_BATTERY_LEVEL_FETCHING) */
#if IS_ENABLED(CONFIG_ZMK_SPLIT_PERIPHERAL_HID_INDICATORS)
    uint16_t update_hid_indicators;
#endif // IS_ENABLED(CONFIG_ZMK_SPLIT_PERIPHERAL_HID_INDICATORS)
    uint16_t selected_physical_layout_handle;
    uint8_t position_state[POSITION_STATE_DATA_LEN];
    uint8_t changed_positions[POSITION_STATE_DATA_LEN];
};

#if IS_ENABLED(CONFIG_ZMK_INPUT_SPLIT)

static const struct bt_uuid *gatt_ccc_uuid = BT_UUID_GATT_CCC;
static const struct bt_uuid *gatt_cpf_uuid = BT_UUID_GATT_CPF;

struct peripheral_input_slot {
    struct bt_conn *conn;
    struct bt_gatt_subscribe_params sub;
    uint8_t reg;
};

#define COUNT_INPUT_SPLIT(n) +1

static struct peripheral_input_slot
    peripheral_input_slots[(0 DT_FOREACH_STATUS_OKAY(zmk_input_split, COUNT_INPUT_SPLIT))];

static bool input_slot_is_open(size_t i) {
    return i < ARRAY_SIZE(peripheral_input_slots) && peripheral_input_slots[i].conn == NULL;
}

static bool input_slot_is_pending(size_t i) {
    return i < ARRAY_SIZE(peripheral_input_slots) && peripheral_input_slots[i].conn != NULL &&
           (!peripheral_input_slots[i].sub.value_handle ||
            !peripheral_input_slots[i].sub.ccc_handle || !peripheral_input_slots[i].reg);
}

static int reserve_next_open_input_slot(struct peripheral_input_slot **slot, struct bt_conn *conn) {
    for (size_t i = 0; i < ARRAY_SIZE(peripheral_input_slots); i++) {
        if (input_slot_is_open(i)) {
            peripheral_input_slots[i].conn = conn;

            // Clear out any previously set values
            peripheral_input_slots[i].sub.value_handle = 0;
            peripheral_input_slots[i].sub.ccc_handle = 0;
            peripheral_input_slots[i].reg = 0;
            *slot = &peripheral_input_slots[i];
            return i;
        }
    }

    return -ENOMEM;
}

static int find_pending_input_slot(struct peripheral_input_slot **slot, struct bt_conn *conn) {
    for (size_t i = 0; i < ARRAY_SIZE(peripheral_input_slots); i++) {
        if (peripheral_input_slots[i].conn == conn && input_slot_is_pending(i)) {
            *slot = &peripheral_input_slots[i];
            return i;
        }
    }

    return -ENODEV;
}

void release_peripheral_input_subs(struct bt_conn *conn) {
    for (size_t i = 0; i < ARRAY_SIZE(peripheral_input_slots); i++) {
        if (peripheral_input_slots[i].conn == conn) {
            peripheral_input_slots[i].conn = NULL;
            // memset(&peripheral_input_slots[i], 0, sizeof(struct peripheral_input_slot));
        }
    }
}

#endif // IS_ENABLED(CONFIG_ZMK_INPUT_SPLIT)

static zmk_split_transport_central_status_changed_cb_t transport_status_cb;
static bool is_enabled;

static struct peripheral_slot peripherals[ZMK_SPLIT_BLE_PERIPHERAL_COUNT];

#include "wake.h"
static atomic_t sleep_since[2], sleep_duration_ms[2], likely_asleep[2];
bool panel_sleeping(unsigned i) { return i < 2 && atomic_get(&likely_asleep[i]); }
void wake_report(uint8_t *out) {
    out[0] = 1;
    out[25] = 1; // peer request/completion nibbles
    for (unsigned i = 0; i < 2; i++) {
        uint8_t *r = out + 1 + i * 12;
        uint32_t tap = atomic_get(&wake_record[i][0]);
        uint32_t adv = atomic_get(&wake_record[i][1]);
        uint32_t attempt = atomic_get(&wake_record[i][2]);
        r[0] = (attempt ? 1 : 0) | (atomic_get(&wake_record[i][5]) ? 2 : 0) |
               (atomic_get(&fallback[i]) ? 4 : 0) | (adv ? 8 : 0);
        r[1] = (atomic_get(&peer_req[i]) & 15) | ((atomic_get(&peer_done[i]) & 15) << 4);
        sys_put_le16(wake_delta(tap, adv), r+2);
        sys_put_le16(wake_delta(adv, attempt), r+4);
        sys_put_le16(wake_delta(tap, attempt), r+6);
        sys_put_le16(wake_delta(tap, atomic_get(&wake_record[i][3])), r+8);
        sys_put_le16(wake_delta(tap, atomic_get(&wake_record[i][4])), r+10);
    }
}
bool wake_trial_armed(void) {
    uint32_t arm = atomic_get(&trial_arm);
    if (wake_trial_live(k_uptime_get_32(), arm, panel_testing())) return true;
    if (arm) atomic_cas(&trial_arm, arm, 0);
    return false;
}
bool wake_trial_set(bool enable) {
    if (!enable) { trial_cancel(); return true; }
    if (!panel_testing() || !atomic_get(&trial_capable) || atomic_get(&zero_since[1]) || atomic_get(&fallback[1]) ||
        wake_trial_armed()) return false;
    for (unsigned j = 0; j < 5; j++) atomic_clear(&trial_stamp[j]);
    atomic_set(&trial_arm, k_uptime_get_32());
    return true;
}
void wake_trial_touch(void) {
    for (unsigned i = 0; i < 2; i++)
        if (!atomic_get(&key_sub[i])) atomic_set(&tap_ms[i], k_uptime_get_32());
    if (wake_trial_armed() && !atomic_get(&key_sub[1]))
        atomic_set(&trial_stamp[0], k_uptime_get_32());
}
static bool is_scanning;

static atomic_t wake_seen, listen_after_drop, listen_mask;
atomic_t wake_hits, wake_probes;

static const struct bt_uuid_128 split_service_uuid = BT_UUID_INIT_128(ZMK_SPLIT_BT_SERVICE_UUID);

struct peripheral_event_wrapper {
    uint8_t source;
    struct zmk_split_transport_peripheral_event event;
};

K_MSGQ_DEFINE(peripheral_event_msgq, sizeof(struct peripheral_event_wrapper),
              CONFIG_ZMK_SPLIT_BLE_CENTRAL_POSITION_QUEUE_SIZE, 4);

void peripheral_event_work_callback(struct k_work *work);

K_WORK_DEFINE(peripheral_event_work, peripheral_event_work_callback);

// A chord consumes one queue entry. Compare against what was actually
// dispatched, so overflow and disconnect converge on the final bitmap.
#include "split_queue.h"
#include "link_clock.inc"
static struct split_queue frames_in;
static struct k_spinlock frame_lock;
static void queue_frame(unsigned source, const uint8_t *keys, bool timed, uint32_t arrival) {
    k_spinlock_key_t key = k_spin_lock(&frame_lock);
    split_put_at(&frames_in, source, keys, timed, arrival);
    k_spin_unlock(&frame_lock, key);
    k_work_submit(&peripheral_event_work);
}

int peripheral_slot_index_for_conn(struct bt_conn *conn) {
    for (int i = 0; i < ZMK_SPLIT_BLE_PERIPHERAL_COUNT; i++) {
        if (peripherals[i].conn == conn) {
            return i;
        }
    }

    return -EINVAL;
}

struct peripheral_slot *peripheral_slot_for_conn(struct bt_conn *conn) {
    int idx = peripheral_slot_index_for_conn(conn);
    if (idx < 0) {
        return NULL;
    }

    return &peripherals[idx];
}

// Each slot stores its side, voltage and latest BAS reading, never key data.
// Side: 0 unknown, 1 left, 2 right. Level: 255 unavailable, 0..100 percent.
static uint16_t millivolts[2];
static uint8_t sides[2], levels[2] = {255, 255};
void lily58_snapshot(uint8_t *out) {
    unsigned int key = irq_lock();
    for (int i = 0; i < 2; i++) {
        out[4*i] = sides[i];
        out[4*i+1] = levels[i];
        out[4*i+2] = millivolts[i] & 0xff;
        out[4*i+3] = millivolts[i] >> 8;
    }
    irq_unlock(key);
}

int release_peripheral_slot(int index) {
    if (index < 0 || index >= ZMK_SPLIT_BLE_PERIPHERAL_COUNT) {
        return -EINVAL;
    }

    struct peripheral_slot *slot = &peripherals[index];

    if (slot->state == PERIPHERAL_SLOT_STATE_OPEN) {
        return -EINVAL;
    }

    LOG_DBG("Releasing peripheral slot at %d", index);

    if (slot->conn != NULL) {
        bt_conn_unref(slot->conn);
        slot->conn = NULL;
    }
    slot->state = PERIPHERAL_SLOT_STATE_OPEN;
    if (index < 2) { levels[index] = 255; millivolts[index] = 0; }

    queue_frame(index, NULL, false, 0);
    probe_reset(index);
    if (slot_side[index] == 1) paw_push(PAW_LOST, false);
    memset(slot->position_state, 0, sizeof(slot->position_state));

    // Clean up previously discovered handles;
    if (slot_side[index]) atomic_set(&key_sub[slot_side[index]-1], 0);
    slot->batt_lvl_subscribe_params.ccc_handle = 0;
    slot->batt_lvl_subscribe_params.value_handle = 0;
    slot->sensor_subscribe_params.value_handle = 0;
    slot->subscribe_params.value_handle = 0;
    slot->run_behavior_handle = 0;
    atomic_clear(&dynamic_handle[index]);
    if (slot_side[index]) {
        unsigned i = slot_side[index] - 1;
        atomic_clear(&zero_since[i]);
        atomic_clear(&held_keys[i]);
        if (i == 1) atomic_clear(&trial_pending);
    }
    if (slot_side[index]) {
        atomic_clear(&dynamic_half[slot_side[index]-1]);
        atomic_clear(&dynamic_ack[slot_side[index]-1]);
    }
    atomic_set(&power_handle[index], 0);
    if (slot_side[index]) atomic_set(&power_ack[slot_side[index]-1], 0);
    slot->selected_physical_layout_handle = 0;
#if IS_ENABLED(CONFIG_ZMK_SPLIT_PERIPHERAL_HID_INDICATORS)
    slot->update_hid_indicators = 0;
#endif // IS_ENABLED(CONFIG_ZMK_SPLIT_PERIPHERAL_HID_INDICATORS)

    return 0;
}

int reserve_peripheral_slot(const bt_addr_le_t *addr) {
    int i = zmk_ble_put_peripheral_addr(addr);
    if (i >= 0) {
        if (peripherals[i].state == PERIPHERAL_SLOT_STATE_OPEN) {
            // Be sure the slot is fully reinitialized.
            release_peripheral_slot(i);
            peripherals[i].state = PERIPHERAL_SLOT_STATE_CONNECTING;
            return i;
        }
    }

    return -ENOMEM;
}

int release_peripheral_slot_for_conn(struct bt_conn *conn) {
    int idx = peripheral_slot_index_for_conn(conn);
    if (idx < 0) {
        return idx;
    }

    return release_peripheral_slot(idx);
}

int confirm_peripheral_slot_conn(struct bt_conn *conn) {
    int idx = peripheral_slot_index_for_conn(conn);
    if (idx < 0) {
        return idx;
    }

    if (slot_side[idx]) {
        unsigned i = slot_side[idx] - 1;
        atomic_clear(&peer_req[i]);
        atomic_clear(&peer_done[i]);
        atomic_clear(&likely_asleep[i]);
        uint32_t start = atomic_get(&attempt_start[i]);
        uint32_t tap = atomic_set(&tap_ms[i], 0);
        atomic_set(&wake_record[i][0], wake_delta(tap, k_uptime_get_32()) == UINT16_MAX ? 0 : tap);
        atomic_set(&wake_record[i][1], atomic_set(&adv_ms[i], 0));
        atomic_set(&wake_record[i][2], start);
        atomic_clear(&wake_record[i][3]);
        atomic_clear(&wake_record[i][4]);
        atomic_set(&wake_record[i][5], atomic_get(&fast_attempt[i]));
        atomic_set(&zero_since[i], atomic_get(&fast_attempt[i]) ? k_uptime_get_32() : 0);
        atomic_clear(&sleep_duration_ms[i]);
        atomic_set(&connect_ms[i], k_uptime_get_32() - (uint32_t)atomic_get(&attempt_start[i]));
        atomic_inc(&timing_generation[i]);
    }
    peripherals[idx].state = PERIPHERAL_SLOT_STATE_CONNECTED;
    return 0;
}

static void notify_transport_status(void);

static void notify_status_work_cb(struct k_work *_work) { notify_transport_status(); }

static K_WORK_DEFINE(notify_status_work, notify_status_work_cb);

#if ZMK_KEYMAP_HAS_SENSORS

static uint8_t split_central_sensor_notify_func(struct bt_conn *conn,
                                                struct bt_gatt_subscribe_params *params,
                                                const void *data, uint16_t length) {
    if (!data) {
        LOG_DBG("[UNSUBSCRIBED]");
        params->value_handle = 0U;
        return BT_GATT_ITER_STOP;
    }

    LOG_DBG("[SENSOR NOTIFICATION] data %p length %u", data, length);

    if (length < offsetof(struct sensor_event, channel_data)) {
        LOG_WRN("Ignoring sensor notify with insufficient data length (%d)", length);
        return BT_GATT_ITER_STOP;
    }

    struct sensor_event sensor_event = {0};
    memcpy(&sensor_event, data, MIN(length, sizeof(sensor_event)));
    if (sensor_event.channel_data_size != 1 || sensor_event.sensor_index >= ZMK_KEYMAP_SENSORS_LEN ||
        length < offsetof(struct sensor_event, channel_data) + sizeof(sensor_event.channel_data[0])) {
        return BT_GATT_ITER_STOP;
    }

    struct peripheral_event_wrapper event_wrapper = {
        .source = peripheral_slot_index_for_conn(conn),
        .event = {.type = ZMK_SPLIT_TRANSPORT_PERIPHERAL_EVENT_TYPE_SENSOR_EVENT,
                  .data = {.sensor_event = {
                               .channel_data = sensor_event.channel_data[0],
                               .sensor_index = sensor_event.sensor_index,
                           }}}};

    k_msgq_put(&peripheral_event_msgq, &event_wrapper, K_NO_WAIT);
    k_work_submit(&peripheral_event_work);

    return BT_GATT_ITER_CONTINUE;
}
#endif /* ZMK_KEYMAP_HAS_SENSORS */

#if IS_ENABLED(CONFIG_ZMK_INPUT_SPLIT)

static uint8_t peripheral_input_event_notify_cb(struct bt_conn *conn,
                                                struct bt_gatt_subscribe_params *params,
                                                const void *data, uint16_t length) {
    if (!data) {
        LOG_DBG("[UNSUBSCRIBED]");
        params->value_handle = 0U;
        return BT_GATT_ITER_STOP;
    }

    LOG_DBG("[INPUT EVENT] data %p length %u", data, length);

    if (length != sizeof(struct zmk_split_input_event_payload)) {
        LOG_WRN("Ignoring input event notify with incorrect data length (%d)", length);
        return BT_GATT_ITER_STOP;
    }

    struct zmk_split_input_event_payload payload;
    memcpy(&payload, data, MIN(length, sizeof(struct zmk_split_input_event_payload)));

    for (size_t i = 0; i < ARRAY_SIZE(peripheral_input_slots); i++) {
        if (&peripheral_input_slots[i].sub == params) {
            struct peripheral_event_wrapper event_wrapper = {
                .source = peripheral_slot_index_for_conn(conn),
                .event = {.type = ZMK_SPLIT_TRANSPORT_PERIPHERAL_EVENT_TYPE_INPUT_EVENT,
                          .data = {.input_event = {
                                       .reg = peripheral_input_slots[i].reg,
                                       .sync = payload.sync,
                                       .code = payload.code,
                                       .type = payload.type,
                                       .value = payload.value,
                                   }}}};

            k_msgq_put(&peripheral_event_msgq, &event_wrapper, K_NO_WAIT);
            k_work_submit(&peripheral_event_work);
            break;
        }
    }

    return BT_GATT_ITER_CONTINUE;
}

#endif

static uint8_t split_central_notify_func(struct bt_conn *conn,
                                         struct bt_gatt_subscribe_params *params, const void *data,
                                         uint16_t length) {
    uint32_t arrival = k_cycle_get_32();
    uint32_t wireless_arrival = length == POSITION_STATE_DATA_LEN + 4 ? lat_ticks() : 0;
    bool any_press = false;
    struct peripheral_slot *slot = peripheral_slot_for_conn(conn);

    if (slot == NULL) {
        LOG_ERR("No peripheral state found for connection");
        return BT_GATT_ITER_CONTINUE;
    }

    if (!data) {
        LOG_DBG("[UNSUBSCRIBED]");
        if (slot_side[slot - peripherals])
            atomic_set(&key_sub[slot_side[slot - peripherals] - 1], 0);
        params->value_handle = 0U;
        return BT_GATT_ITER_STOP;
    }

    int index = slot - peripherals;
    int side = slot_side[index] - 1;
    if (length < POSITION_STATE_DATA_LEN) return BT_GATT_ITER_CONTINUE;
    atomic_set(&slot->received_keys, 1);
    if (side >= 0 && side < 2) atomic_inc(&frames[side]);
    if (length == POSITION_STATE_DATA_LEN + 4) {
        const uint8_t *ext = (const uint8_t *)data + POSITION_STATE_DATA_LEN;
        int id = peripheral_slot_index_for_conn(conn);
        if (id >= 0 && id < 2 && ext[0] == 0x58 && (ext[1] == 1 || ext[1] == 2)) {
            sides[id] = ext[1];
            millivolts[id] = ext[2] | ((uint16_t)ext[3] << 8);
        }
    }
    LOG_DBG("[NOTIFICATION] data %p length %u", data, length);

    for (int i = 0; i < POSITION_STATE_DATA_LEN; i++) {
        slot->changed_positions[i] = ((uint8_t *)data)[i] ^ slot->position_state[i];
        slot->position_state[i] = ((uint8_t *)data)[i];
        if (slot->changed_positions[i] && side >= 0 && side < 2) {
            atomic_set(&sleep_since[side], k_uptime_get_32());
            atomic_set(&quiet_since[side], k_uptime_get_32());
        }
    }
    atomic_set(&scan_stage, 8);

    for (int i = 0; i < POSITION_STATE_DATA_LEN; i++) {
        for (int j = 0; j < 8; j++) {
            if (slot->changed_positions[i] & BIT(j)) {
                uint32_t position = (i * 8) + j;
                bool pressed = slot->position_state[i] & BIT(j);
                int idx = peripheral_slot_index_for_conn(conn);
                if (position < ZMK_KEYMAP_LEN) paw_push(position, pressed);
                if (pressed && idx >= 0 && idx < 2 && position < ZMK_KEYMAP_LEN) {
                    if (side >= 0 && side < 2) {
                        atomic_inc(&presses_by_side[side]);
                        atomic_cas(&wake_record[side][4], 0, k_uptime_get_32());
                        if (side == 1 && atomic_get(&trial_pending))
                            atomic_cas(&trial_stamp[3], 0, k_uptime_get_32());
                        if (atomic_get(&power_mode) == ADAPTIVE && atomic_get(&adaptive_latency) != 30)
                            k_sem_give(&signal_wake);
                    }
                    any_press = true;
                    sides[idx] = slot_side[index];
                }
            }
        }
    }

    hold_snapshot(side, slot->position_state);
    if (any_press && length == POSITION_STATE_DATA_LEN + 4 && ((const uint8_t *)data)[16] == 0x59)
        probe_press(index, side, wireless_arrival, (const uint8_t *)data + 17);
    queue_frame(index, slot->position_state, any_press, arrival);
    return BT_GATT_ITER_CONTINUE;
}

#if IS_ENABLED(CONFIG_ZMK_SPLIT_BLE_CENTRAL_BATTERY_LEVEL_FETCHING)

static uint8_t split_central_battery_level_notify_func(struct bt_conn *conn,
                                                       struct bt_gatt_subscribe_params *params,
                                                       const void *data, uint16_t length) {
    struct peripheral_slot *slot = peripheral_slot_for_conn(conn);

    if (!slot) {
        LOG_ERR("No peripheral state found for connection");
        return BT_GATT_ITER_CONTINUE;
    }

    if (!data) {
        LOG_DBG("[UNSUBSCRIBED]");
        params->value_handle = 0U;
        return BT_GATT_ITER_STOP;
    }

    if (length == 0) {
        LOG_ERR("Zero length battery notification received");
        return BT_GATT_ITER_CONTINUE;
    }

    LOG_DBG("[BATTERY LEVEL NOTIFICATION] data %p length %u", data, length);
    uint8_t battery_level = ((uint8_t *)data)[0];
    int idx = peripheral_slot_index_for_conn(conn);
    if (idx >= 0 && idx < 2 && battery_level <= 100) { levels[idx] = battery_level; }
    LOG_DBG("Battery level: %u", battery_level);

    struct peripheral_event_wrapper ev = {
        .source = peripheral_slot_index_for_conn(conn),
        .event = {.type = ZMK_SPLIT_TRANSPORT_PERIPHERAL_EVENT_TYPE_BATTERY_EVENT,
                  .data = {.battery_event = {
                               .level = battery_level,
                           }}}};

    k_msgq_put(&peripheral_event_msgq, &ev, K_NO_WAIT);
    k_work_submit(&peripheral_event_work);

    return BT_GATT_ITER_CONTINUE;
}

static uint8_t split_central_battery_level_read_func(struct bt_conn *conn, uint8_t err,
                                                     struct bt_gatt_read_params *params,
                                                     const void *data, uint16_t length) {
    if (err > 0) {
        LOG_ERR("Error during reading peripheral battery level: %u", err);
        return BT_GATT_ITER_STOP;
    }

    struct peripheral_slot *slot = peripheral_slot_for_conn(conn);

    if (!slot) {
        LOG_ERR("No peripheral state found for connection");
        return BT_GATT_ITER_CONTINUE;
    }

    if (!data) {
        LOG_DBG("[READ COMPLETED]");
        return BT_GATT_ITER_STOP;
    }

    LOG_DBG("[BATTERY LEVEL READ] data %p length %u", data, length);

    if (length == 0) {
        LOG_ERR("Zero length battery notification received");
        return BT_GATT_ITER_CONTINUE;
    }

    uint8_t battery_level = ((uint8_t *)data)[0];
    int idx = peripheral_slot_index_for_conn(conn);
    if (idx >= 0 && idx < 2 && battery_level <= 100) { levels[idx] = battery_level; }

    LOG_DBG("Battery level: %u", battery_level);

    struct peripheral_event_wrapper ev = {
        .source = peripheral_slot_index_for_conn(conn),
        .event = {.type = ZMK_SPLIT_TRANSPORT_PERIPHERAL_EVENT_TYPE_BATTERY_EVENT,
                  .data = {.battery_event = {
                               .level = battery_level,
                           }}}};

    k_msgq_put(&peripheral_event_msgq, &ev, K_NO_WAIT);
    k_work_submit(&peripheral_event_work);

    return BT_GATT_ITER_CONTINUE;
}

#endif /* IS_ENABLED(CONFIG_ZMK_SPLIT_BLE_CENTRAL_BATTERY_LEVEL_FETCHING) */

static int split_central_subscribe(struct bt_conn *conn, struct bt_gatt_subscribe_params *params) {
    atomic_set(params->flags, BIT(BT_GATT_SUBSCRIBE_FLAG_VOLATILE) | BIT(BT_GATT_SUBSCRIBE_FLAG_NO_RESUB));
    int err = bt_gatt_subscribe(conn, params);
    switch (err) {
    case -EALREADY:
        LOG_DBG("[ALREADY SUBSCRIBED]");
        break;
    case 0:
        LOG_DBG("[SUBSCRIBED]");
        break;
    default:
        LOG_ERR("Subscribe failed (err %d)", err);
        break;
    }

    return err;
}

static int update_peripheral_selected_layout(struct peripheral_slot *slot, uint8_t layout_idx) {
    if (slot->state != PERIPHERAL_SLOT_STATE_CONNECTED) {
        return -ENOTCONN;
    }

    if (slot->selected_physical_layout_handle == 0) {
        // It appears that sometimes the peripheral is considered connected
        // before the GATT characteristics have been discovered. If this is
        // the case, the selected_physical_layout_handle will not yet be set.
        return -EAGAIN;
    }

    if (bt_conn_get_security(slot->conn) < BT_SECURITY_L2) {
        return -EAGAIN;
    }

    int err = bt_gatt_write_without_response(slot->conn, slot->selected_physical_layout_handle,
                                             &layout_idx, sizeof(layout_idx), true);

    if (err < 0) {
        LOG_ERR("Failed to write physical layout index to peripheral (err %d)", err);
    }

    return err;
}

static void update_peripherals_selected_physical_layout(struct k_work *_work) {
    uint8_t layout_idx = zmk_physical_layouts_get_selected();
    for (int i = 0; i < ZMK_SPLIT_BLE_PERIPHERAL_COUNT; i++) {
        if (peripherals[i].state != PERIPHERAL_SLOT_STATE_CONNECTED) {
            continue;
        }

        update_peripheral_selected_layout(&peripherals[i], layout_idx);
    }
}

K_WORK_DEFINE(update_peripherals_selected_layouts_work,
              update_peripherals_selected_physical_layout);

static uint8_t initial_keys_read(struct bt_conn *conn, uint8_t err,
                                 struct bt_gatt_read_params *params,
                                 const void *data, uint16_t length) {
    struct peripheral_slot *slot = peripheral_slot_for_conn(conn);
    // Notifications and read responses run on the Bluetooth RX context.
    // A notification received during the read supersedes the older snapshot.
    if (!err && data && slot && params == &slot->initial_keys &&
        !atomic_get(&slot->received_keys) && length >= POSITION_STATE_DATA_LEN) {
        memcpy(slot->position_state, data, POSITION_STATE_DATA_LEN);
        hold_snapshot(slot_side[slot - peripherals] - 1, slot->position_state);
        queue_frame(slot - peripherals, slot->position_state, false, 0);
    }
    return BT_GATT_ITER_STOP;
}

static void key_subscription_done(struct bt_conn *conn, uint8_t err,
                                  struct bt_gatt_subscribe_params *params) {
    int idx = peripheral_slot_index_for_conn(conn);
    if (idx < 0 || !slot_side[idx]) return;
    atomic_set(&key_sub[slot_side[idx]-1], err ? -err : 1);
    if (!err) {
        unsigned i = slot_side[idx] - 1;
        if (atomic_get(&key_sub[i ^ 1]) == 1) atomic_clear(&serial_recovery);
        atomic_set(&subscribe_ms[i], phase_elapsed(i, &discover_stamp[i]));
        atomic_set(&ready_ms[i], k_uptime_get_32() - (uint32_t)atomic_get(&attempt_start[i]));
        atomic_set(&wake_record[i][3], k_uptime_get_32());
        if (i == 1 && atomic_get(&trial_pending)) atomic_set(&trial_stamp[2], k_uptime_get_32());
        k_sem_give(&signal_wake);
        // Start the other half on the workqueue, not from the ATT callback.
        k_work_reschedule(&scan_retry, K_NO_WAIT);
    }
    if (err) return;
    struct peripheral_slot *slot = &peripherals[idx];
    slot->initial_keys = (struct bt_gatt_read_params){.func = initial_keys_read,
        .handle_count = 1, .single.handle = params->value_handle};
    if (bt_gatt_read(conn, &slot->initial_keys)) LOG_WRN("Initial key read unavailable");
}

static uint8_t split_central_chrc_discovery_func(struct bt_conn *conn,
                                                 const struct bt_gatt_attr *attr,
                                                 struct bt_gatt_discover_params *params) {
    if (!attr) {
        LOG_DBG("Discover complete");
        return BT_GATT_ITER_STOP;
    }

    if (!attr->user_data) {
        LOG_ERR("Required user data not passed to discovery");
        return BT_GATT_ITER_STOP;
    }

    struct peripheral_slot *slot = peripheral_slot_for_conn(conn);
    if (slot == NULL) {
        LOG_ERR("No peripheral state found for connection");
        return BT_GATT_ITER_STOP;
    }

    LOG_DBG("[ATTRIBUTE] handle %u", attr->handle);
    switch (params->type) {
    case BT_GATT_DISCOVER_CHARACTERISTIC: {
        const struct bt_uuid *chrc_uuid = ((struct bt_gatt_chrc *)attr->user_data)->uuid;

        if (bt_uuid_cmp(chrc_uuid, BT_UUID_DECLARE_128(ZMK_SPLIT_BT_CHAR_POSITION_STATE_UUID)) ==
            0) {
            atomic_set(&scan_stage, 7);
            slot->subscribe_params.ccc_handle = BT_GATT_AUTO_DISCOVER_CCC_HANDLE;
            slot->subscribe_params.disc_params = &slot->key_ccc;
            slot->subscribe_params.subscribe = key_subscription_done;
            slot->subscribe_params.end_handle = slot->discover_params.end_handle;
            slot->subscribe_params.value_handle = bt_gatt_attr_value_handle(attr);
            slot->subscribe_params.notify = split_central_notify_func;
            slot->subscribe_params.value = BT_GATT_CCC_NOTIFY;
            int side = slot_side[slot - peripherals] - 1;
            atomic_set(&discover_stamp[side], k_uptime_get_32() - (uint32_t)atomic_get(&attempt_start[side]));
            atomic_set(&discover_ms[side], phase_elapsed(side, &secure_stamp[side]));
            atomic_set(&key_sub[side], 0);
            int rc = split_central_subscribe(conn, &slot->subscribe_params);
            if (rc) atomic_set(&key_sub[side], rc);
#if ZMK_KEYMAP_HAS_SENSORS
        } else if (bt_uuid_cmp(chrc_uuid,
                               BT_UUID_DECLARE_128(ZMK_SPLIT_BT_CHAR_SENSOR_STATE_UUID)) == 0) {
            slot->discover_params.uuid = NULL;
            slot->discover_params.start_handle = attr->handle + 2;
            slot->discover_params.type = BT_GATT_DISCOVER_CHARACTERISTIC;

            slot->sensor_subscribe_params.ccc_handle = BT_GATT_AUTO_DISCOVER_CCC_HANDLE;
            slot->sensor_subscribe_params.disc_params = &slot->sensor_ccc;
            slot->sensor_subscribe_params.end_handle = slot->discover_params.end_handle;
            slot->sensor_subscribe_params.value_handle = bt_gatt_attr_value_handle(attr);
            slot->sensor_subscribe_params.notify = split_central_sensor_notify_func;
            slot->sensor_subscribe_params.value = BT_GATT_CCC_NOTIFY;
            split_central_subscribe(conn, &slot->sensor_subscribe_params);
#endif /* ZMK_KEYMAP_HAS_SENSORS */
#if IS_ENABLED(CONFIG_ZMK_INPUT_SPLIT)
        } else if (bt_uuid_cmp(chrc_uuid, BT_UUID_DECLARE_128(ZMK_SPLIT_BT_INPUT_EVENT_UUID)) ==
                   0) {
            LOG_DBG("Found an input characteristic");
            struct peripheral_input_slot *input_slot;
            int ret = reserve_next_open_input_slot(&input_slot, conn);
            if (ret < 0) {
                LOG_WRN("No available slot for peripheral input subscriptions (%d)", ret);

                slot->discover_params.uuid = NULL;
                slot->discover_params.start_handle = attr->handle + 1;
                slot->discover_params.type = BT_GATT_DISCOVER_CHARACTERISTIC;
            } else {
                LOG_DBG("Reserved a slot for the input subscription");
                input_slot->sub.value_handle = bt_gatt_attr_value_handle(attr);

                slot->discover_params.uuid = gatt_ccc_uuid;
                slot->discover_params.start_handle = attr->handle;
                slot->discover_params.type = BT_GATT_DISCOVER_STD_CHAR_DESC;
            }
#endif // IS_ENABLED(CONFIG_ZMK_INPUT_SPLIT)
        } else if (bt_uuid_cmp(chrc_uuid,
                               BT_UUID_DECLARE_128(ZMK_SPLIT_BT_CHAR_RUN_BEHAVIOR_UUID)) == 0) {
            LOG_DBG("Found run behavior handle");
            slot->discover_params.uuid = NULL;
            slot->discover_params.start_handle = attr->handle + 2;
            slot->run_behavior_handle = bt_gatt_attr_value_handle(attr);
        } else if (!bt_uuid_cmp(chrc_uuid, BT_UUID_DECLARE_128(BT_UUID_128_ENCODE(
                       0x7d8238b6, 0x49cb, 0x46c9, 0xa051, 0x98b164503003)))) {
            atomic_set(&probes[slot - peripherals].handle, bt_gatt_attr_value_handle(attr));
        } else if (!bt_uuid_cmp(chrc_uuid, BT_UUID_DECLARE_128(BT_UUID_128_ENCODE(
                       0x7d8238b6, 0x49cb, 0x46c9, 0xa051, 0x98b164503002)))) {
            atomic_set(&dynamic_handle[slot - peripherals], bt_gatt_attr_value_handle(attr));
        } else if (!bt_uuid_cmp(chrc_uuid, BT_UUID_DECLARE_128(BT_UUID_128_ENCODE(
                       0x7d8238b6, 0x49cb, 0x46c9, 0xa051, 0x98b164503001)))) {
            atomic_set(&power_handle[slot - peripherals], bt_gatt_attr_value_handle(attr));
            k_sem_give(&signal_wake);
        } else if (!bt_uuid_cmp(((struct bt_gatt_chrc *)attr->user_data)->uuid,
                                BT_UUID_DECLARE_128(ZMK_SPLIT_BT_SELECT_PHYS_LAYOUT_UUID))) {
            LOG_DBG("Found select physical layout handle");
            slot->selected_physical_layout_handle = bt_gatt_attr_value_handle(attr);
            k_work_submit(&update_peripherals_selected_layouts_work);
#if IS_ENABLED(CONFIG_ZMK_SPLIT_PERIPHERAL_HID_INDICATORS)
        } else if (!bt_uuid_cmp(((struct bt_gatt_chrc *)attr->user_data)->uuid,
                                BT_UUID_DECLARE_128(ZMK_SPLIT_BT_UPDATE_HID_INDICATORS_UUID))) {
            LOG_DBG("Found update HID indicators handle");
            slot->update_hid_indicators = bt_gatt_attr_value_handle(attr);
#endif // IS_ENABLED(CONFIG_ZMK_SPLIT_PERIPHERAL_HID_INDICATORS)
#if IS_ENABLED(CONFIG_ZMK_SPLIT_BLE_CENTRAL_BATTERY_LEVEL_FETCHING)
        } else if (!bt_uuid_cmp(((struct bt_gatt_chrc *)attr->user_data)->uuid,
                                BT_UUID_BAS_BATTERY_LEVEL)) {
            LOG_DBG("Found battery level characteristics");
            slot->batt_lvl_subscribe_params.disc_params = &slot->sub_discover_params;
            slot->batt_lvl_subscribe_params.end_handle = slot->discover_params.end_handle;
            slot->batt_lvl_subscribe_params.value_handle = bt_gatt_attr_value_handle(attr);
            slot->batt_lvl_subscribe_params.notify = split_central_battery_level_notify_func;
            slot->batt_lvl_subscribe_params.value = BT_GATT_CCC_NOTIFY;
            split_central_subscribe(conn, &slot->batt_lvl_subscribe_params);

            slot->batt_lvl_read_params.func = split_central_battery_level_read_func;
            slot->batt_lvl_read_params.handle_count = 1;
            slot->batt_lvl_read_params.single.handle = bt_gatt_attr_value_handle(attr);
            slot->batt_lvl_read_params.single.offset = 0;
            bt_gatt_read(conn, &slot->batt_lvl_read_params);
#endif /* IS_ENABLED(CONFIG_ZMK_SPLIT_BLE_CENTRAL_BATTERY_LEVEL_FETCHING) */
        }
        break;
    }
    case BT_GATT_DISCOVER_STD_CHAR_DESC:
#if IS_ENABLED(CONFIG_ZMK_INPUT_SPLIT)
        if (bt_uuid_cmp(slot->discover_params.uuid, BT_UUID_GATT_CCC) == 0) {
            LOG_DBG("Found input CCC descriptor");
            struct peripheral_input_slot *input_slot;
            int ret = find_pending_input_slot(&input_slot, conn);
            if (ret < 0) {
                LOG_DBG("No pending input slot (%d)", ret);
                slot->discover_params.uuid = NULL;
                slot->discover_params.start_handle = attr->handle + 1;
                slot->discover_params.type = BT_GATT_DISCOVER_CHARACTERISTIC;
            } else {
                LOG_DBG("Found pending input slot");
                input_slot->sub.ccc_handle = attr->handle;

                slot->discover_params.uuid = gatt_cpf_uuid;
                slot->discover_params.start_handle = attr->handle + 1;
                slot->discover_params.type = BT_GATT_DISCOVER_STD_CHAR_DESC;
            }
        } else if (bt_uuid_cmp(slot->discover_params.uuid, BT_UUID_GATT_CPF) == 0) {
            LOG_DBG("Found input CPF descriptor");
            struct bt_gatt_cpf *cpf = attr->user_data;
            struct peripheral_input_slot *input_slot;
            int ret = find_pending_input_slot(&input_slot, conn);
            if (ret < 0) {
                LOG_DBG("No pending input slot (%d)", ret);
            } else {
                LOG_DBG("Found pending input slot");
                input_slot->reg = cpf->description;
                input_slot->sub.notify = peripheral_input_event_notify_cb;
                input_slot->sub.value = BT_GATT_CCC_NOTIFY;
                int err = split_central_subscribe(conn, &input_slot->sub);
                if (err < 0) {
                    LOG_WRN("Failed to subscribe to input notifications %d", err);
                }
            }

            slot->discover_params.uuid = NULL;
            slot->discover_params.start_handle = attr->handle + 1;
            slot->discover_params.type = BT_GATT_DISCOVER_CHARACTERISTIC;
        }
#endif // IS_ENABLED(CONFIG_ZMK_INPUT_SPLIT)
        break;
    }

    bool subscribed = slot->run_behavior_handle && slot->subscribe_params.value_handle &&
                      slot->selected_physical_layout_handle;

#if ZMK_KEYMAP_HAS_SENSORS
    subscribed = subscribed && slot->sensor_subscribe_params.value_handle;
#endif /* ZMK_KEYMAP_HAS_SENSORS */

#if IS_ENABLED(CONFIG_ZMK_SPLIT_PERIPHERAL_HID_INDICATORS)
    subscribed = subscribed && slot->update_hid_indicators;
#endif // IS_ENABLED(CONFIG_ZMK_SPLIT_PERIPHERAL_HID_INDICATORS)
#if IS_ENABLED(CONFIG_ZMK_SPLIT_BLE_CENTRAL_BATTERY_LEVEL_FETCHING)
    subscribed = subscribed && slot->batt_lvl_subscribe_params.value_handle;
#endif /* IS_ENABLED(CONFIG_ZMK_SPLIT_BLE_CENTRAL_BATTERY_LEVEL_FETCHING) */
#if IS_ENABLED(CONFIG_ZMK_INPUT_SPLIT)
    for (size_t i = 0; i < ARRAY_SIZE(peripheral_input_slots); i++) {
        if (input_slot_is_open(i) || input_slot_is_pending(i)) {
            subscribed = false;
            break;
        }
    }
#endif // IS_ENABLED(CONFIG_ZMK_INPUT_SPLIT)

    return subscribed ? BT_GATT_ITER_STOP : BT_GATT_ITER_CONTINUE;
}

static uint8_t split_central_service_discovery_func(struct bt_conn *conn,
                                                    const struct bt_gatt_attr *attr,
                                                    struct bt_gatt_discover_params *params) {
    if (!attr) {
        LOG_DBG("Discover complete");
        (void)memset(params, 0, sizeof(*params));
        return BT_GATT_ITER_STOP;
    }

    LOG_DBG("[ATTRIBUTE] handle %u", attr->handle);

    struct peripheral_slot *slot = peripheral_slot_for_conn(conn);
    if (slot == NULL) {
        LOG_ERR("No peripheral state found for connection");
        return BT_GATT_ITER_STOP;
    }

    if (bt_uuid_cmp(slot->discover_params.uuid, BT_UUID_DECLARE_128(ZMK_SPLIT_BT_SERVICE_UUID)) !=
        0) {
        LOG_DBG("Found other service");
        return BT_GATT_ITER_CONTINUE;
    }

    LOG_DBG("Found split service");
    slot->discover_params.uuid = NULL;
    slot->discover_params.func = split_central_chrc_discovery_func;
    slot->discover_params.type = BT_GATT_DISCOVER_CHARACTERISTIC;

    int err = bt_gatt_discover(conn, &slot->discover_params);
    if (err) {
        LOG_ERR("Failed to start discovering split service characteristics (err %d)", err);
    }
    return BT_GATT_ITER_STOP;
}

static void split_central_process_connection(struct bt_conn *conn) {
    int err;

    LOG_DBG("Current security for connection: %d", bt_conn_get_security(conn));

    struct peripheral_slot *slot = peripheral_slot_for_conn(conn);
    if (slot == NULL) {
        LOG_ERR("No peripheral state found for connection");
        return;
    }

    if (!slot->subscribe_params.value_handle) {
        unsigned side = slot_side[slot - peripherals] - 1;
        atomic_set(&secure_stamp[side], k_uptime_get_32() - (uint32_t)atomic_get(&attempt_start[side]));
        atomic_set(&secure_ms[side], phase_elapsed(side, &connect_ms[side]));
        slot->discover_params.uuid = &split_service_uuid.uuid;
        slot->discover_params.func = split_central_service_discovery_func;
        slot->discover_params.start_handle = 0x0001;
        slot->discover_params.end_handle = 0xffff;
        slot->discover_params.type = BT_GATT_DISCOVER_PRIMARY;

        err = bt_gatt_discover(slot->conn, &slot->discover_params);
        if (err) {
            LOG_ERR("Discover failed(err %d)", err);
            return;
        }
    }

    struct bt_conn_info info;

    bt_conn_get_info(conn, &info);

    LOG_DBG("New connection params: Interval: %d, Latency: %d, PHY: %d", info.le.interval,
            info.le.latency, info.le.phy->rx_phy);

}

static int stop_scanning(void) {
    LOG_DBG("Stopping peripheral scanning");
    atomic_clear(&listen_mask);
    if (!is_scanning) return 0;
    is_scanning = false;
    int err = bt_le_scan_stop();
    if (err < 0) {
        LOG_ERR("Stop LE scan failed (err %d)", err);
        return err;
    }

    return 0;
}

#include "receiver_profile.h"
atomic_t remembered[2];
static bool split_central_eir_found(const bt_addr_le_t *addr, bool advertised, bool probe) {
    unsigned peer_index = bt_addr_le_cmp(addr, &receiver_left) != 0;
    atomic_set(&remembered[peer_index], bt_le_bond_exists(BT_ID_DEFAULT, addr));
    atomic_set(&scan_stage, is_scanning ? 5 : 9);
    atomic_inc(&left_attempts);

    // Reserve peripheral slot. Once the central has bonded to its peripherals,
    // the peripheral MAC addresses will be validated internally and the slot
    // reservation will fail if there is a mismatch.
    int slot_idx = reserve_peripheral_slot(addr);
    if (slot_idx < 0) {
        record_connect_failure(peer_index, slot_idx);
        k_work_reschedule(&scan_retry, K_MSEC(750));
        atomic_set(&link_error, 300 - slot_idx);
        LOG_INF("Unable to reserve peripheral slot (err %d)", slot_idx);
        return false;
    }
    struct peripheral_slot *slot = &peripherals[slot_idx];

    slot_side[slot_idx] = bt_addr_le_cmp(addr, &receiver_left) == 0 ? 1 : 2;
    int err = is_scanning ? stop_scanning() : 0;
    if (err < 0) {
        record_connect_failure(peer_index, err);
        atomic_set(&link_error, 400 - err);
        release_peripheral_slot(slot_idx);
        k_work_reschedule(&scan_retry, K_MSEC(750));
        return false;
    }

    LOG_DBG("Initiating new connection");
    uint32_t arm = atomic_get(&trial_arm);
    bool fast = wake_fast(atomic_get(&remembered[peer_index]), probe, atomic_get(&fallback[peer_index]));
    bool trial = fast && wake_trial_pick(peer_index, advertised, wake_trial_armed()) && arm &&
                 atomic_cas(&trial_arm, arm, 0);
    const struct bt_le_conn_param *param = BT_LE_CONN_PARAM(
        CONFIG_ZMK_SPLIT_BLE_PREF_INT, CONFIG_ZMK_SPLIT_BLE_PREF_INT,
        // Avoid slow setup after a long idle. The worker applies 120 only
        // after subscription; a key press wakes it immediately.
        setup_skip(fast, panel_fixed_skip(), atomic_get(&fallback[peer_index]), panel_latency()),
        CONFIG_ZMK_SPLIT_BLE_PREF_TIMEOUT);
    unsigned side_index = slot_side[slot_idx] - 1;
    atomic_clear(&link_timing[side_index]);
    atomic_set(&connect_ms[side_index], -1);
    atomic_set(&ready_ms[side_index], -1);
    atomic_set(&secure_stamp[side_index], -1);
    atomic_set(&discover_stamp[side_index], -1);
    atomic_set(&secure_ms[side_index], -1);
    atomic_set(&discover_ms[side_index], -1);
    atomic_set(&subscribe_ms[side_index], -1);
    atomic_clear(&timing_requests[side_index]);
    atomic_clear(&timing_rc[side_index]);
    atomic_set(&attempt_start[side_index], k_uptime_get_32());
    atomic_set(&fast_attempt[side_index], fast);
    if (!advertised) atomic_clear(&adv_ms[side_index]);
    if (side_index == 1) {
        uint32_t start = atomic_get(&attempt_start[1]);
        atomic_set(&trial_pending, trial);
        if (trial) atomic_set(&trial_stamp[1], start);
    }
    struct bt_conn_le_create_param create = *BT_CONN_LE_CREATE_CONN;
    if (probe) create.timeout = 50; // 10 ms units; resume passive scanning promptly
    err = bt_conn_le_create(addr, &create, param, &slot->conn);
    if (err < 0) {
        record_connect_failure(peer_index, err);
        atomic_set(&link_error, 200 - err);
        LOG_ERR("Create conn failed (err %d) (create conn? 0x%04x)", err, BT_HCI_OP_LE_CREATE_CONN);
        release_peripheral_slot(slot_idx);
        k_work_reschedule(&scan_retry, K_MSEC(750));
    }

    return false;
}

// Host RX callback: only queue a hint. Never stop scanning, initiate a
// connection or retain a pointer into an advertisement in this context.
static void split_central_device_found(const bt_addr_le_t *addr, int8_t rssi, uint8_t type,
                                       struct net_buf_simple *ad) {
    if (type != BT_GAP_ADV_TYPE_ADV_IND && type != BT_GAP_ADV_TYPE_ADV_DIRECT_IND) return;
    unsigned mask = !bt_addr_le_cmp(addr, &receiver_left) ? 1u :
                    !bt_addr_le_cmp(addr, &receiver_right) ? 2u : 0u;
    if (!(mask & atomic_get(&listen_mask))) return;
    atomic_set(&left_rssi, rssi < 0 ? -rssi : 1);
    if (!(atomic_get(&wake_seen) & mask)) atomic_set(&adv_ms[mask == 2], k_uptime_get_32());
    if (!(atomic_or(&wake_seen, mask) & mask)) k_work_reschedule(&scan_retry, K_NO_WAIT);
}

static int start_scanning(void) {
    if (!is_enabled) {
        LOG_DBG("Not scanning, we're disabled");
        return 0;
    }

    // Split input must start and recover even on power-only USB. Host
    // selection is independent; ble.c already bounds the enumeration wait.
    // Use the two configured identities. Alternate attempts if one side is offline.
    static unsigned next = 1;
    unsigned connected = 0;
    for (size_t i = 0; i < ARRAY_SIZE(peripherals); i++) {
        if (peripherals[i].state == PERIPHERAL_SLOT_STATE_CONNECTING) return 0;
        if (peripherals[i].state == PERIPHERAL_SLOT_STATE_CONNECTED) connected |= slot_side[i];
    }
    if (connected == 3) {
        atomic_clear(&listen_after_drop);
        atomic_clear(&wake_seen);
        return stop_scanning();
    }
    bool listen = atomic_get(&listen_after_drop) ||
                  (bt_le_bond_exists(BT_ID_DEFAULT, &receiver_left) &&
                   bt_le_bond_exists(BT_ID_DEFAULT, &receiver_right));
    unsigned seen = atomic_set(&wake_seen, 0) & ~connected;
    unsigned side = wake_pick(connected, seen, next, listen, false);
    if (side == WAKE_LISTEN) {
        atomic_set(&listen_mask, 3u & ~connected);
        if (!is_scanning) {
            int rc = bt_le_scan_start(BT_LE_SCAN_PASSIVE_CONTINUOUS, split_central_device_found);
            atomic_set(&scan_error, rc);
            is_scanning = rc == 0;
            if (!is_scanning) atomic_clear(&listen_mask);
        }
        if (is_scanning) {
            atomic_set(&scan_stage, 3);
            // RX callback schedules initiation only for a matching advertisement.
            return 0;
        }
        side = wake_pick(connected, 0, next, false, true);
    }
    if (seen) atomic_inc(&wake_hits);
    else if (listen) atomic_inc(&wake_probes);
    // Rediscover the remaining peer on the next scan, not from stale hints.
    atomic_clear(&listen_mask);
    atomic_clear(&wake_seen);
    // Never initiate two pairing procedures. Only the first link of a
    // remembered pair can trigger overlap; the CONNECTING guard above
    // serializes initiations even if the subscription callback races us.
    atomic_set(&overlap_allowed, !connected && !atomic_get(&serial_recovery) &&
               bt_le_bond_exists(BT_ID_DEFAULT, &receiver_left) &&
               bt_le_bond_exists(BT_ID_DEFAULT, &receiver_right));
    next = side ^ 1U;
    split_central_eir_found(side ? &receiver_right : &receiver_left, listen && (seen & BIT(side)), listen && !seen);
    return 0;
}

static void split_central_connected(struct bt_conn *conn, uint8_t conn_err) {
    char addr[BT_ADDR_LE_STR_LEN];
    struct bt_conn_info info;

    bt_addr_le_to_str(bt_conn_get_dst(conn), addr, sizeof(addr));

    bt_conn_get_info(conn, &info);

    if (info.role != BT_CONN_ROLE_CENTRAL) {
        LOG_DBG("SKIPPING FOR ROLE %d", info.role);
        return;
    }

    atomic_set(&link_error, conn_err);
    if (conn_err) {
        LOG_ERR("Failed to connect to %s (%u)", addr, conn_err);

        int failed = peripheral_slot_index_for_conn(conn);
        record_connect_failure(failed < 0 ? 2u : slot_side[failed] - 1u, conn_err);
        release_peripheral_slot_for_conn(conn);
        // Retry on a workqueue after the controller releases the failed link.
        k_work_reschedule(&scan_retry, K_MSEC(150));
        return;
    }

    LOG_DBG("Connected: %s", addr);

    atomic_set(&scan_stage, 6);
    struct peripheral_slot *slot = peripheral_slot_for_conn(conn);
    if (!slot) return;
    atomic_clear(&slot->received_keys);
    atomic_set(&slot->connected_at, k_uptime_get_32());
    confirm_peripheral_slot_conn(conn);
    // Give the controller four 7.5 ms events before the next initiation.
    // For new pairs use the subscription callback and two-second fallback.
    k_work_reschedule(&scan_retry, atomic_get(&overlap_allowed) ? K_MSEC(30) : K_SECONDS(2));
    // Position notifications require encryption, unlike the battery service.
    if (bt_conn_get_security(conn) >= BT_SECURITY_L2) {
        split_central_process_connection(conn);
    } else {
        int rc = bt_conn_set_security(conn, BT_SECURITY_L2);
        if (rc) atomic_set(&key_sub[slot_side[peripheral_slot_index_for_conn(conn)]-1], rc);
    }

    k_work_submit(&notify_status_work);
}

static void split_central_disconnected(struct bt_conn *conn, uint8_t reason) {
    // Host disconnection is not a half drop or a split battery event.
    if (peripheral_slot_index_for_conn(conn) < 0) return;
    char addr[BT_ADDR_LE_STR_LEN];
    int err;

    bt_addr_le_to_str(bt_conn_get_dst(conn), addr, sizeof(addr));

    atomic_set(&listen_after_drop, 1);
    int drop_slot = peripheral_slot_index_for_conn(conn);
    if (drop_slot >= 0 && slot_side[drop_slot]) {
        unsigned i = slot_side[drop_slot] - 1;
        bool expected = (reason == BT_HCI_ERR_CONN_TIMEOUT || reason == BT_HCI_ERR_REMOTE_USER_TERM_CONN) &&
            sleep_expected(k_uptime_get_32(), atomic_get(&sleep_since[i]), atomic_get(&sleep_duration_ms[i]));
        atomic_set(&likely_asleep[i], expected);
    }
    atomic_cas(&first_drop, 0, 100 + reason);
    atomic_set(&link_error, 100 + reason);

#if IS_ENABLED(CONFIG_ZMK_SPLIT_BLE_CENTRAL_BATTERY_LEVEL_FETCHING)
    struct peripheral_event_wrapper ev = {
        .source = peripheral_slot_index_for_conn(conn),
        .event = {.type = ZMK_SPLIT_TRANSPORT_PERIPHERAL_EVENT_TYPE_BATTERY_EVENT,
                  .data = {.battery_event = {
                               .level = 0,
                           }}}};

    k_msgq_put(&peripheral_event_msgq, &ev, K_NO_WAIT);
    k_work_submit(&peripheral_event_work);
    // struct zmk_peripheral_battery_state_changed ev = {
    //     .source = peripheral_slot_index_for_conn(conn), .state_of_charge = 0};
    // k_msgq_put(&peripheral_batt_lvl_msgq, &ev, K_NO_WAIT);
    // k_work_submit(&peripheral_batt_lvl_work);
#endif // IS_ENABLED(CONFIG_ZMK_SPLIT_BLE_CENTRAL_BATTERY_LEVEL_FETCHING)

#if IS_ENABLED(CONFIG_ZMK_INPUT_SPLIT)
    release_peripheral_input_subs(conn);
#endif

    err = release_peripheral_slot_for_conn(conn);

    if (err < 0) {
        LOG_WRN("Failed to release peripheral slot (%d)", err);
    }

    k_work_submit(&notify_status_work);

    k_work_reschedule(&scan_retry, K_MSEC(100));
}

static void split_central_security_changed(struct bt_conn *conn, bt_security_t level,
                                           enum bt_security_err err) {
    struct peripheral_slot *slot = peripheral_slot_for_conn(conn);
    if (!slot) return;
    if (err || level < BT_SECURITY_L2) {
        atomic_set(&key_sub[slot_side[slot-peripherals]-1], -100-(int)err);
        return;
    }
    if (!slot->subscribe_params.value_handle) split_central_process_connection(conn);
    if (!slot->selected_physical_layout_handle) return;
    k_work_submit(&update_peripherals_selected_layouts_work);
}

static bool observe_request(struct bt_conn *conn, struct bt_le_conn_param *param) {
    int slot = peripheral_slot_index_for_conn(conn);
    if (slot >= 0 && slot_side[slot]) atomic_inc(&peer_req[slot_side[slot]-1]);
    return true; // observe only, Zephyr still validates the request
}
static void observe_update(struct bt_conn *conn, uint16_t interval, uint16_t latency, uint16_t timeout) {
    int slot = peripheral_slot_index_for_conn(conn);
    if (slot >= 0 && slot_side[slot]) {
        atomic_inc(&peer_done[slot_side[slot]-1]);
        k_sem_give(&signal_wake);
    }
}
static struct bt_conn_cb conn_callbacks = {
    .le_param_req = observe_request,
    .le_param_updated = observe_update,
    .connected = split_central_connected,
    .disconnected = split_central_disconnected,
    .security_changed = split_central_security_changed,
};

K_THREAD_STACK_DEFINE(split_central_split_run_q_stack,
                      CONFIG_ZMK_SPLIT_BLE_CENTRAL_SPLIT_RUN_STACK_SIZE);

struct k_work_q split_central_split_run_q;

struct central_cmd_wrapper {
    uint8_t source;
    struct zmk_split_transport_central_command cmd;
};

K_MSGQ_DEFINE(zmk_split_central_split_run_msgq, sizeof(struct central_cmd_wrapper),
              CONFIG_ZMK_SPLIT_BLE_CENTRAL_SPLIT_RUN_QUEUE_SIZE, 4);

void split_central_split_run_callback(struct k_work *work) {
    struct central_cmd_wrapper payload_wrapper;

    LOG_DBG("");

    while (k_msgq_get(&zmk_split_central_split_run_msgq, &payload_wrapper, K_NO_WAIT) == 0) {
        if (peripherals[payload_wrapper.source].state != PERIPHERAL_SLOT_STATE_CONNECTED) {
            LOG_ERR("Source not connected");
            continue;
        }

        switch (payload_wrapper.cmd.type) {
        case ZMK_SPLIT_TRANSPORT_CENTRAL_CMD_TYPE_INVOKE_BEHAVIOR: {
            if (!peripherals[payload_wrapper.source].run_behavior_handle) {
                LOG_ERR("Run behavior handle not found");
                continue;
            }

            struct zmk_split_run_behavior_payload payload = {
                .data = {
                    .param1 = payload_wrapper.cmd.data.invoke_behavior.param1,
                    .param2 = payload_wrapper.cmd.data.invoke_behavior.param2,
                    .position = payload_wrapper.cmd.data.invoke_behavior.position,
                    .source = payload_wrapper.cmd.data.invoke_behavior.event_source,
                    .state = payload_wrapper.cmd.data.invoke_behavior.state ? 1 : 0,
                }};
            const size_t payload_dev_size = sizeof(payload.behavior_dev);
            if (strlcpy(payload.behavior_dev, payload_wrapper.cmd.data.invoke_behavior.behavior_dev,
                        payload_dev_size) >= payload_dev_size) {
                LOG_ERR("Truncated behavior label %s to %s before invoking peripheral behavior",
                        payload_wrapper.cmd.data.invoke_behavior.behavior_dev,
                        payload.behavior_dev);
            }

            int err = bt_gatt_write_without_response(
                peripherals[payload_wrapper.source].conn,
                peripherals[payload_wrapper.source].run_behavior_handle, &payload,
                sizeof(struct zmk_split_run_behavior_payload), true);

            if (err) {
                LOG_ERR("Failed to write the behavior characteristic (err %d)", err);
            }
            break;
        }
        case ZMK_SPLIT_TRANSPORT_CENTRAL_CMD_TYPE_SET_PHYSICAL_LAYOUT:
            update_peripheral_selected_layout(
                &peripherals[payload_wrapper.source],
                payload_wrapper.cmd.data.set_physical_layout.layout_idx);
            break;
#if IS_ENABLED(CONFIG_ZMK_SPLIT_PERIPHERAL_HID_INDICATORS)
        case ZMK_SPLIT_TRANSPORT_CENTRAL_CMD_TYPE_SET_HID_INDICATORS:
            LOG_WRN("do the indicators dance");
            if (peripherals[payload_wrapper.source].update_hid_indicators == 0) {
                // It appears that sometimes the peripheral is considered connected
                // before the GATT characteristics have been discovered. If this is
                // the case, the update_hid_indicators handle will not yet be set.
                LOG_WRN("NO HANDLE TO SET ON PERIPHERAL");
                break;
            }

            int err = bt_gatt_write_without_response(
                peripherals[payload_wrapper.source].conn,
                peripherals[payload_wrapper.source].update_hid_indicators,
                &payload_wrapper.cmd.data.set_hid_indicators.indicators,
                sizeof(payload_wrapper.cmd.data.set_hid_indicators.indicators), true);

            if (err) {
                LOG_ERR("Failed to write HID indicator characteristic (err %d)", err);
            }
            break;
#endif // IS_ENABLED(CONFIG_ZMK_SPLIT_PERIPHERAL_HID_INDICATORS)
        default:
            LOG_WRN("Unsupported wrapped central command type %d", payload_wrapper.cmd.type);
            return;
        }
    }
}

K_WORK_DEFINE(split_central_split_run_work, split_central_split_run_callback);

static int split_bt_invoke_behavior_payload(struct central_cmd_wrapper payload_wrapper) {
    LOG_DBG("");

    int err = k_msgq_put(&zmk_split_central_split_run_msgq, &payload_wrapper, K_MSEC(100));
    if (err) {
        switch (err) {
        case -EAGAIN: {
            LOG_WRN("Run command message queue full, popping first message and queueing again");
            struct central_cmd_wrapper discarded_report;
            k_msgq_get(&zmk_split_central_split_run_msgq, &discarded_report, K_NO_WAIT);
            return split_bt_invoke_behavior_payload(payload_wrapper);
        }
        default:
            LOG_WRN("Failed to queue behavior to send (%d)", err);
            return err;
        }
    }

    k_work_submit_to_queue(&split_central_split_run_q, &split_central_split_run_work);

    return 0;
};

static int finish_init();

static bool settings_loaded = false;

#if IS_ENABLED(CONFIG_SETTINGS)

static int central_ble_handle_set(const char *name, size_t len, settings_read_cb read_cb,
                                  void *cb_arg) {
    return 0;
}

static struct settings_handler ble_central_settings_handler = {
    .name = "ble_central", .h_set = central_ble_handle_set, .h_commit = finish_init};

#endif // IS_ENABLED(CONFIG_SETTINGS)

static int zmk_split_bt_central_init(void) {
    k_work_queue_start(&split_central_split_run_q, split_central_split_run_q_stack,
                       K_THREAD_STACK_SIZEOF(split_central_split_run_q_stack),
                       CONFIG_ZMK_BLE_THREAD_PRIORITY, NULL);
    bt_conn_cb_register(&conn_callbacks);

#if IS_ENABLED(CONFIG_SETTINGS)
    settings_register(&ble_central_settings_handler);
    return 0;
#else
    return finish_init();
#endif // IS_ENABLED(CONFIG_SETTINGS)
}

SYS_INIT(zmk_split_bt_central_init, APPLICATION, CONFIG_ZMK_BLE_INIT_PRIORITY);

static int zmk_split_bt_central_listener_cb(const zmk_event_t *eh) {
    if (as_zmk_physical_layout_selection_changed(eh)) {
        k_work_submit(&update_peripherals_selected_layouts_work);
    }
    return ZMK_EV_EVENT_BUBBLE;
}

ZMK_LISTENER(zmk_split_bt_central, zmk_split_bt_central_listener_cb);
ZMK_SUBSCRIPTION(zmk_split_bt_central, zmk_physical_layout_selection_changed);

static int split_central_bt_send_command(uint8_t source,
                                         struct zmk_split_transport_central_command cmd) {
    if (source >= ARRAY_SIZE(peripherals)) {
        return -EINVAL;
    }

    switch (cmd.type) {
    case ZMK_SPLIT_TRANSPORT_CENTRAL_CMD_TYPE_SET_HID_INDICATORS:
    case ZMK_SPLIT_TRANSPORT_CENTRAL_CMD_TYPE_SET_PHYSICAL_LAYOUT:
    case ZMK_SPLIT_TRANSPORT_CENTRAL_CMD_TYPE_INVOKE_BEHAVIOR: {
        struct central_cmd_wrapper wrapper = {.source = source, .cmd = cmd};
        return split_bt_invoke_behavior_payload(wrapper);
    }
    case ZMK_SPLIT_TRANSPORT_CENTRAL_CMD_TYPE_POLL_EVENTS:
        return -ENOTSUP;
    default:
        return -ENOTSUP;
    }

    return 0;
}

static int split_central_bt_get_available_source_ids(uint8_t *sources) {
    int count = 0;
    for (int i = 0; i < ZMK_SPLIT_BLE_PERIPHERAL_COUNT; i++) {
        if (peripherals[i].state != PERIPHERAL_SLOT_STATE_CONNECTED) {
            continue;
        }

        sources[count++] = i;
    }

    return count;
}

static int split_central_bt_set_enabled(bool enabled) {
    is_enabled = enabled;
    if (!enabled) { atomic_clear(&listen_after_drop); atomic_clear(&wake_seen); }
    if (enabled) {
        atomic_set(&scan_stage, 1);
        k_work_reschedule(&scan_retry, K_MSEC(900));
        return 0;
    } else {
        int err = stop_scanning();
        if (err < 0) {
            LOG_WRN("Failed to stop scanning for peripherals (%d)", err);
        }

        for (int i = 0; i < ZMK_SPLIT_BLE_PERIPHERAL_COUNT; i++) {
            if (peripherals[i].state != PERIPHERAL_SLOT_STATE_CONNECTED) {
                continue;
            }

            err = bt_conn_disconnect(peripherals[i].conn, BT_HCI_ERR_REMOTE_USER_TERM_CONN);
            if (err < 0) {
                LOG_WRN("Failed to disconnect a peripheral (%d)", err);
            }
        }

        return 0;
    }
}

static int
split_central_bt_set_status_callback(zmk_split_transport_central_status_changed_cb_t cb) {
    transport_status_cb = cb;
    return 0;
}

static struct zmk_split_transport_status split_central_bt_get_status() {
    uint8_t _source_ids[ZMK_SPLIT_BLE_PERIPHERAL_COUNT];

    int count = split_central_bt_get_available_source_ids(_source_ids);

    enum zmk_split_transport_connections_status conn_status;

    if (count == 0) {
        conn_status = ZMK_SPLIT_TRANSPORT_CONNECTIONS_STATUS_DISCONNECTED;
    } else if (count == ZMK_SPLIT_BLE_PERIPHERAL_COUNT) {
        conn_status = ZMK_SPLIT_TRANSPORT_CONNECTIONS_STATUS_ALL_CONNECTED;
    } else {
        conn_status = ZMK_SPLIT_TRANSPORT_CONNECTIONS_STATUS_SOME_CONNECTED;
    }

    return (struct zmk_split_transport_status){
        .available = !IS_ENABLED(CONFIG_ZMK_BLE_CLEAR_BONDS_ON_START) && settings_loaded,
        .enabled = is_enabled,
        .connections = conn_status,
    };
}

static const struct zmk_split_transport_central_api central_api = {
    .send_command = split_central_bt_send_command,
    .get_available_source_ids = split_central_bt_get_available_source_ids,
    .set_enabled = split_central_bt_set_enabled,
    .set_status_callback = split_central_bt_set_status_callback,
    .get_status = split_central_bt_get_status,
};

ZMK_SPLIT_TRANSPORT_CENTRAL_REGISTER(bt_central, &central_api, CONFIG_ZMK_SPLIT_BLE_PRIORITY);

static void notify_transport_status(void) {
    if (transport_status_cb) {
        transport_status_cb(&bt_central, split_central_bt_get_status());
    }
}

static int finish_init() {
    settings_loaded = true;

    if (!transport_status_cb) {
        return 0;
    }

    return transport_status_cb(&bt_central, split_central_bt_get_status());
}

void peripheral_event_work_callback(struct k_work *work) {
    static uint8_t delivered[ZMK_SPLIT_BLE_PERIPHERAL_COUNT][POSITION_STATE_DATA_LEN];
    struct split_frame frame;
    for (;;) {
        k_spinlock_key_t key = k_spin_lock(&frame_lock);
        bool more = split_get(&frames_in, &frame);
        k_spin_unlock(&frame_lock, key);
        if (!more) break;
        uint8_t *prior = delivered[frame.source];
        for (unsigned pos = 0; pos < MIN(ZMK_KEYMAP_LEN, POSITION_STATE_DATA_LEN * 8); pos++) {
            unsigned mask = BIT(pos % 8);
            if (!((prior[pos / 8] ^ frame.keys[pos / 8]) & mask)) continue;
            struct zmk_split_transport_peripheral_event event = {
                .type = ZMK_SPLIT_TRANSPORT_PERIPHERAL_EVENT_TYPE_KEY_POSITION_EVENT,
                .data.key_position_event = {.position = pos, .pressed = !!(frame.keys[pos / 8] & mask)}};
            bool timed = frame.timed && event.data.key_position_event.pressed;
            if (timed) lat_dispatch(true, frame.arrival);
            zmk_split_transport_central_peripheral_event_handler(&bt_central, frame.source, event);
            if (timed) lat_dispatch(false, 0);
        }
        memcpy(prior, frame.keys, sizeof(frame.keys));
    }
    struct peripheral_event_wrapper ev;
    while (k_msgq_get(&peripheral_event_msgq, &ev, K_NO_WAIT) == 0) {
        LOG_DBG("Trigger key position state change for %d",
                ev.event.data.key_position_event.position);
        zmk_split_transport_central_peripheral_event_handler(&bt_central, ev.source, ev.event);
    }
}

unsigned panel_links(void) {
    unsigned n = 0;
    for (size_t i = 0; i < ARRAY_SIZE(peripherals); i++) {
        if (peripherals[i].state == PERIPHERAL_SLOT_STATE_CONNECTED) n |= slot_side[i];
    }
    return n;
}

// Connection slots may swap after reconnecting. Index the panel by physical side.
unsigned panel_mv(unsigned side) {
    for (int i = 0; i < ARRAY_SIZE(peripherals); i++)
        if (slot_side[i] == side && peripherals[i].state == PERIPHERAL_SLOT_STATE_CONNECTED)
            return millivolts[i];
    return 0;
}
int panel_battery(unsigned side) {
    for (int i=0; i<ARRAY_SIZE(peripherals); i++) {
        if (slot_side[i] == side && peripherals[i].state == PERIPHERAL_SLOT_STATE_CONNECTED)
            return levels[i];
    }
    return 255;
}
#include <zephyr/bluetooth/hci.h>
static atomic_t signal_dbm[2] = {127,127};
int panel_signal(int i) { return atomic_get(&signal_dbm[i]); }
#include "policy_retry.h"
struct policy_tx {
    struct policy_retry retry;
    struct bt_gatt_write_params params;
    atomic_t busy;
    uint32_t word;
    uint8_t value, side, payload[4];
};
static struct policy_tx policy_tx[2];
static void policy_done(struct bt_conn *conn, uint8_t err, struct bt_gatt_write_params *params) {
    struct policy_tx *tx = CONTAINER_OF(params, struct policy_tx, params);
    int slot = peripheral_slot_index_for_conn(conn);
    if (slot >= 0 && slot_side[slot] == tx->side + 1 && atomic_get(&power_handle[slot])) {
        unsigned timeout = err ? 0 : sleep_duration(tx->word);
        if ((unsigned)atomic_set(&sleep_duration_ms[tx->side], timeout) != timeout)
            atomic_set(&sleep_since[tx->side], k_uptime_get_32());
        atomic_set(&dynamic_ack[tx->side], err ? -1 : (int)tx->word);
        atomic_set(&power_ack[tx->side], err ? -1 : tx->value);
    }
    atomic_clear(&tx->busy);
}
// Single writer: signal_loop. Never block Bluetooth callbacks or key events.
static uint32_t v2_sent, v2_wait;
static unsigned v2_side;
static void sync_policy(struct bt_conn *conn, int slot, unsigned i) {
    unsigned handle = atomic_get(&power_handle[slot]);
    int mode = panel_half_policy(atomic_get(&power_mode));
    if (atomic_get(&key_sub[i]) != 1 || bt_conn_get_security(conn) < BT_SECURITY_L2) return;
    if (!handle) {
        if (peripherals[slot].selected_physical_layout_handle) atomic_set(&power_ack[i], -2);
        else if (k_uptime_get_32() - (uint32_t)atomic_get(&peripherals[slot].connected_at) >= 15000)
            atomic_set(&power_ack[i], -3); // incomplete discovery; keep typing connected
        return;
    }
    unsigned dynamic = atomic_get(&dynamic_handle[slot]);
    atomic_set(&dynamic_half[i], dynamic != 0);
    if (i == 1) atomic_set(&trial_capable, dynamic != 0);
    unsigned word = mode;
    if (dynamic) {
        bool automatic = atomic_get(&power_mode) == ADAPTIVE;
        bool fast = automatic && panel_testing();
        unsigned seconds = automatic ? atomic_get(&adaptive_seconds) :
                           mode == 1 ? 0 : mode == 2 ? 3600 : 900;
        word = policy_word(mode, panel_latency(), fast, seconds);
        if (automatic) word |= atomic_get(&custom_armed) ? BIT(29) : BIT(28);
        handle = dynamic;
    }
    struct policy_tx *tx = &policy_tx[i];
    if (!atomic_cas(&tx->busy, 0, 1)) return;
    unsigned measured = atomic_get(&link_timing[i]);
    int ack = atomic_get(&dynamic_ack[i]);
    if (dynamic && measured && !timing_matches(measured & 0xffffu, measured >> 16,
            CONFIG_ZMK_SPLIT_BLE_PREF_INT, panel_latency(), false)) ack = -1;
    struct policy_retry next = tx->retry;
    if (!policy_due(&next, k_uptime_get_32(), atomic_get(&peripherals[slot].connected_at),
                    word, ack)) {
        tx->retry = next;
        atomic_clear(&tx->busy);
        return;
    }
    uint32_t gap = policy_gap(k_uptime_get_32(), v2_sent, v2_side != i);
    if (dynamic && gap) {
        v2_wait = gap;
        atomic_clear(&tx->busy);
        return;
    }
    bool rescue = dynamic && rescue_timing(&tx->retry, word, atomic_get(&dynamic_ack[i]),
                                            measured >> 16, panel_latency());
    tx->retry = next;
    if (dynamic) {
        v2_sent = k_uptime_get_32();
        v2_side = i;
    }
    if (rescue) {
        // Never send a competing ATT write in this pass. Keep the 7.5 ms interval.
        unsigned base = CONFIG_ZMK_SPLIT_BLE_PREF_INT;
        int rc = bt_conn_le_param_update(conn, BT_LE_CONN_PARAM(
            base, base, (word >> 2) & 255u, CONFIG_ZMK_SPLIT_BLE_PREF_TIMEOUT));
        atomic_inc(&timing_requests[i]);
        atomic_set(&timing_rc[i], rc);
        atomic_clear(&tx->busy);
        return;
    }
    tx->word = word;
    sys_put_le32(word, tx->payload);
    tx->value = mode;
    tx->side = i;
    tx->params = (struct bt_gatt_write_params){.handle = handle, .data = tx->payload,
                                               .length = dynamic ? 4 : 1, .func = policy_done};
    atomic_set(&dynamic_ack[i], -1);
    atomic_clear(&power_ack[i]);
    if (bt_gatt_write(conn, &tx->params)) {
        atomic_set(&power_ack[i], -1);
        atomic_clear(&tx->busy);
    }
}
// Single writer: the low-priority signal thread, never the input callback.
static uint32_t last_update;
static void sample_signal(struct bt_conn *conn, void *data) {
    int slot = peripheral_slot_index_for_conn(conn);
    uint16_t handle;
    if (slot < 0 || peripherals[slot].state != PERIPHERAL_SLOT_STATE_CONNECTED ||
        bt_hci_get_conn_handle(conn, &handle)) return;
    unsigned side = slot_side[slot];
    if (side != 1 && side != 2) return;

    // Retry only the half that failed setup. Leave time for pairing, service
    // discovery and encrypted CCC writes; the disconnect handler resumes scans.
    if (atomic_get(&key_sub[side - 1]) != 1 &&
        k_uptime_get_32() - (uint32_t)atomic_get(&peripherals[slot].connected_at) >= 15000) {
        bt_conn_disconnect(conn, BT_HCI_ERR_REMOTE_USER_TERM_CONN);
        return;
    }
    struct bt_conn_info info;
    if (!bt_conn_get_info(conn, &info)) {
        atomic_set(&link_timing[side-1], info.le.interval | ((uint32_t)info.le.latency << 16));
        // Only signal_loop owns the backoff. An accepted request is not a
        // negotiated value; keep checking the actual link, even after success.
        static struct policy_retry retries[2];
        unsigned i = side - 1;
        unsigned latency = panel_latency();
        static bool alternate[2];
        uint32_t generation = atomic_get(&timing_generation[i]);
        if (retries[i].mode != latency || retries[i].connection != generation)
            alternate[i] = false;
        unsigned base = CONFIG_ZMK_SPLIT_BLE_PREF_INT;
        bool match = timing_matches(info.le.interval, info.le.latency, base, latency, alternate[i]);
        uint32_t now = k_uptime_get_32();
        sync_policy(conn, slot, i);
        uint32_t since = atomic_get(&zero_since[i]);
        if (since && info.le.latency) atomic_clear(&zero_since[i]);
        else if (since && wake_trial_recover(now, since, atomic_get(&quiet_since[i]),
                    atomic_get(&held_keys[0]) || atomic_get(&held_keys[1])) &&
                 now - (uint32_t)atomic_get(&quiet_since[i ^ 1]) >= 5000u) {
            // Publish the fallback before disconnect: reconnect may run on another thread.
            atomic_set(&fallback[i], 1);
            if (!bt_conn_disconnect(conn, BT_HCI_ERR_REMOTE_USER_TERM_CONN)) {
                if (i == 1 && atomic_get(&trial_pending)) atomic_set(&trial_stamp[4], now);
                atomic_clear(&zero_since[i]);
                return;
            }
        }
        if (atomic_get(&power_handle[slot]) && !atomic_get(&dynamic_handle[slot]) &&
            !atomic_get(&dynamic_half[i]) && atomic_get(&key_sub[i]) == 1 && (match || now - last_update >= 500) &&
            policy_due(&retries[i], now, generation, latency, match ? (int)latency : -1)) {
            unsigned max_interval = timing_max(base, latency, alternate[i]);
            unsigned timeout = CONFIG_ZMK_SPLIT_BLE_PREF_TIMEOUT + (alternate[i] ? 1 : 0);
            last_update = now;
            int rc = bt_conn_le_param_update(conn, BT_LE_CONN_PARAM(
                base, max_interval, latency, timeout));
            if (rc == -EINVAL) alternate[i] = !alternate[i];
            atomic_inc(&timing_requests[i]);
            atomic_set(&timing_rc[i], rc);
        }
    }
    struct net_buf *buf = bt_hci_cmd_alloc(K_NO_WAIT), *rsp = NULL;
    if (!buf) return;
    net_buf_add_le16(buf, handle);
    if (bt_hci_cmd_send_sync(BT_HCI_OP_READ_RSSI, buf, &rsp)) return;
    if (rsp->len >= sizeof(struct bt_hci_rp_read_rssi)) {
        struct bt_hci_rp_read_rssi *result = (void *)rsp->data;
        if (!result->status) ((int *)data)[side-1] = result->rssi;
    }
    net_buf_unref(rsp);
}
// Do not block touch or keyboard events on synchronous controller queries.
static void signal_loop(void *a, void *b, void *c) {
    struct adaptive_state state = {.active = true};
    uint32_t epoch = 0;
    for (;;) {
        uint32_t current_epoch = atomic_get(&profile_epoch);
        uint32_t started = atomic_get(&test_started);
        bool fast = test_live(k_uptime_get_32(), started) && atomic_get(&power_mode) == ADAPTIVE;
        if (started && !fast) atomic_cas(&test_started, started, 0);
        if (epoch != current_epoch || state.fast != fast) {
            state.fast = fast;
            state.active = true;
            epoch = current_epoch;
            state.last = k_uptime_get_32();
            state.idle = state.armed = false;
        }
        unsigned target = adaptive_target(&state, k_uptime_get_32(),
            atomic_get(&presses_by_side[0]), atomic_get(&presses_by_side[1]));
        atomic_set(&custom_armed, arm_custom(k_uptime_get_32() - state.last,
                                             fast ? 60 : atomic_get(&adaptive_seconds)));
        atomic_set(&adaptive_latency, target);
        if (epoch == (uint32_t)atomic_get(&profile_epoch)) atomic_set(&sleep_armed, state.armed);
        v2_wait = 0;
        int readings[2] = {127,127};
        if (panel_links()) bt_conn_foreach(BT_CONN_TYPE_LE, sample_signal, readings);
        for (int i=0;i<2;i++) atomic_set(&signal_dbm[i], readings[i]);
        k_sem_take(&signal_wake, v2_wait ? K_MSEC(v2_wait) : K_SECONDS(fast ? 1 : 5));
    }
}
K_THREAD_DEFINE(signal_thread, 2304, signal_loop, NULL,NULL,NULL,12,0,5000);
