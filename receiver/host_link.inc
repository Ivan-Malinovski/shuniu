// Included by ZMK ble.c: reuse its profile store, never split addresses or keys.
#include "connections.h"

BUILD_ASSERT(ZMK_BLE_PROFILE_COUNT == HOST_SLOTS);
BUILD_ASSERT(!IS_ENABLED(CONFIG_BT_KEYS_OVERWRITE_OLDEST));
BUILD_ASSERT(!IS_ENABLED(CONFIG_BT_GATT_AUTO_SEC_REQ));
BUILD_ASSERT(IS_ENABLED(CONFIG_BT_SMP_APP_PAIRING_ACCEPT));
extern bool shuniu_hog_pad_subscribed(struct bt_conn *conn);
extern bool shuniu_hog_subscribed(struct bt_conn *conn, bool mouse);

// The panel owns discovery, selection and timeouts. BT callbacks only advance
// the current link. Hold a reference until disconnected, not just until cancel.
static struct k_spinlock peer_lock;
static struct bt_conn *host_peer;
static atomic_t host_phase, host_started, host_digitizer, host_mouse, host_enabled, show_failure;
static struct bt_conn *peer_ref(void) {
    k_spinlock_key_t key = k_spin_lock(&peer_lock);
    struct bt_conn *conn = host_peer ? bt_conn_ref(host_peer) : NULL;
    k_spin_unlock(&peer_lock, key);
    return conn;
}
static bool peer_is(struct bt_conn *conn) {
    k_spinlock_key_t key = k_spin_lock(&peer_lock);
    bool matches = host_peer == conn;
    k_spin_unlock(&peer_lock, key);
    return matches;
}
static void host_failed(struct bt_conn *conn) {
    k_spinlock_key_t key = k_spin_lock(&peer_lock);
    if (host_peer == conn && atomic_get(&host_phase) != HOST_CLOSING)
        atomic_set(&host_phase, HOST_FAILED);
    k_spin_unlock(&peer_lock, key);
}
static bool host_window(void) {
    return host_in_time(k_uptime_get_32(), atomic_get(&host_started));
}
static bool host_pair_allowed(struct bt_conn *conn) {
    return host_window() && host_can_pair(atomic_get(&host_phase),
        zmk_ble_active_profile_is_open(), peer_is(conn));
}
static enum bt_security_err host_accept(struct bt_conn *conn,
                                      const struct bt_conn_pairing_feat *const feat) {
    (void)feat;
    return host_pair_allowed(conn) ? BT_SECURITY_ERR_SUCCESS : BT_SECURITY_ERR_PAIR_NOT_ALLOWED;
}
static void host_pin_request(struct bt_conn *conn) {
    if (!host_pair_allowed(conn) || !atomic_cas(&host_phase, HOST_SECURING, HOST_PIN))
        bt_conn_auth_cancel(conn);
}
static void host_cancelled(struct bt_conn *conn) {
    host_failed(conn);
}
// Do not change IO capabilities or security requirements for the two halves.
static const struct bt_conn_auth_cb host_auth = {
    .pairing_accept = host_accept, .passkey_entry = host_pin_request, .cancel = host_cancelled,
};
static void host_connected(struct bt_conn *conn) {
    k_spinlock_key_t key = k_spin_lock(&peer_lock);
    bool claimed = !host_peer && atomic_cas(&host_phase, HOST_SEARCH, HOST_SECURING);
    if (claimed) host_peer = bt_conn_ref(conn);
    k_spin_unlock(&peer_lock, key);
    if (!claimed) {
        bt_conn_disconnect(conn, BT_HCI_ERR_REMOTE_USER_TERM_CONN);
        return;
    }
    bool vacant = zmk_ble_active_profile_is_open();
    const bt_addr_le_t *dst = bt_conn_get_dst(conn);
    if (!host_window() || (vacant ? bt_le_bond_exists(BT_ID_DEFAULT, dst)
                                  : !is_conn_active_profile(conn)) ||
        bt_conn_auth_cb_overlay(conn, &host_auth) || bt_conn_set_security(conn, BT_SECURITY_L4)) {
        atomic_cas(&host_phase, HOST_SECURING, HOST_FAILED);
    }
}
static void host_disconnected(struct bt_conn *conn) {
    k_spinlock_key_t key = k_spin_lock(&peer_lock);
    bool owned = host_peer == conn;
    if (owned) {
        host_peer = NULL;
        atomic_set(&host_digitizer, 0);
        atomic_set(&host_mouse, 0);
        if (atomic_get(&host_phase) == HOST_CLOSING && !atomic_get(&show_failure)) {
            atomic_set(&host_slot, 0);
            atomic_set(&host_phase, HOST_IDLE);
        } else atomic_set(&host_phase, HOST_FAILED);
    }
    k_spin_unlock(&peer_lock, key);
    if (owned) bt_conn_unref(conn);
}
void host_submit(unsigned digits) {
    struct bt_conn *conn = peer_ref();
    if (!conn) return;
    if (digits < 1000000 && host_window() && atomic_cas(&host_phase, HOST_PIN, HOST_VERIFY) &&
        bt_conn_auth_passkey_entry(conn, digits))
        atomic_cas(&host_phase, HOST_VERIFY, HOST_FAILED);
    bt_conn_unref(conn);
}
static void host_paired(struct bt_conn *conn, bool bonded) {
    if (!peer_is(conn)) return;
    if (!bonded || !host_window() || atomic_get(&host_phase) != HOST_VERIFY ||
        !zmk_ble_active_profile_is_open() || bt_conn_get_security(conn) < BT_SECURITY_L4 ||
        set_profile_address(active_profile, bt_conn_get_dst(conn))) {
        atomic_cas(&host_phase, HOST_VERIFY, HOST_FAILED);
        return;
    }
    extern void verify_receiver_bonds(void);
    verify_receiver_bonds();
    atomic_cas(&host_phase, HOST_VERIFY, HOST_SECURING);
}
bool shuniu_host_ready(void) { return atomic_get(&host_phase) == HOST_READY; }
struct bt_conn *shuniu_hog_peer(void) {
    struct bt_conn *conn = peer_ref();
    if (conn && (!shuniu_host_ready() || !is_conn_active_profile(conn))) {
        bt_conn_unref(conn);
        return NULL;
    }
    return conn;
}
unsigned host_output_slot(void) {
    return zmk_endpoints_selected().transport == ZMK_TRANSPORT_BLE ? atomic_get(&host_slot) : 0;
}
bool host_pad_ready(void) { return shuniu_host_ready() && atomic_get(&host_digitizer); }
bool host_mouse_ready(void) { return shuniu_host_ready() && atomic_get(&host_mouse); }
void host_output(bool wireless) {
    zmk_endpoints_select_transport(wireless ? ZMK_TRANSPORT_BLE : ZMK_TRANSPORT_USB);
}
struct host_view host_status(void) {
    struct host_view v = {.phase = atomic_get(&host_phase), .slot = atomic_get(&host_slot),
                          .mouse = host_mouse_ready(), .digitizer = host_pad_ready()};
    for (unsigned i = 0; i < HOST_SLOTS; i++)
        if (!zmk_ble_profile_is_open(i)) v.saved |= BIT(i);
    uint32_t age = k_uptime_get_32() - (uint32_t)atomic_get(&host_started);
    if (host_pending(v.phase) && age < HOST_WINDOW_MS)
        v.seconds = (HOST_WINDOW_MS - age + 999) / 1000;
    return v;
}
void host_start(unsigned slot) {
    if (!slot || slot > HOST_SLOTS || atomic_get(&host_phase) != HOST_IDLE) return;
    if (!atomic_get(&host_enabled) || zmk_ble_prof_select(slot - 1)) {
        atomic_set(&host_phase, HOST_FAILED);
        return;
    }
    atomic_set(&host_slot, slot);
    atomic_set(&host_started, k_uptime_get_32());
    atomic_set(&host_phase, HOST_SEARCH);
    if (bt_le_adv_start(ZMK_ADV_CONN_NAME, zmk_ble_ad, ARRAY_SIZE(zmk_ble_ad), NULL, 0))
        atomic_cas(&host_phase, HOST_SEARCH, HOST_FAILED);
}
static void host_close(bool failed) {
    host_output(false);
    atomic_set(&show_failure, failed);
    atomic_set(&host_phase, HOST_CLOSING);
    atomic_set(&host_mouse, 0);
    atomic_set(&host_digitizer, 0);
    int rc = bt_le_adv_stop();
    struct bt_conn *conn = peer_ref();
    if (conn) {
        if (bt_conn_disconnect(conn, BT_HCI_ERR_REMOTE_USER_TERM_CONN))
            atomic_cas(&host_phase, HOST_CLOSING, HOST_FAILED);
        bt_conn_unref(conn);
    } else if (!failed && (!rc || rc == -EALREADY)) {
        atomic_set(&host_slot, 0);
        atomic_set(&host_phase, HOST_IDLE);
    } else atomic_set(&host_phase, HOST_FAILED);
}
void host_stop(void) { host_close(false); }
void host_tick(bool visible) {
    enum host_phase phase = atomic_get(&host_phase);
    if (phase == HOST_IDLE || phase == HOST_CLOSING) return;
    if (phase == HOST_FAILED) {
        // Never hold the third radio slot while waiting for Dismiss.
        if (!visible) host_stop();
        else if (!peer_is(NULL)) host_close(true);
        else host_output(false);
        return;
    }
    if (host_pending(phase) && (!visible || !host_window())) {
        host_stop();
        return;
    }
    if (phase != HOST_SECURING && phase != HOST_READY) return;
    struct bt_conn *conn = peer_ref();
    if (!conn) return;
    bool ready = host_can_route(bt_conn_get_security(conn) >= BT_SECURITY_L4,
        bt_le_bond_exists(BT_ID_DEFAULT, bt_conn_get_dst(conn)), is_conn_active_profile(conn),
        shuniu_hog_subscribed(conn, false));
    atomic_set(&host_digitizer, ready && shuniu_hog_pad_subscribed(conn));
    atomic_set(&host_mouse, ready && shuniu_hog_subscribed(conn, true));
    bt_conn_unref(conn);
    if (ready) atomic_cas(&host_phase, HOST_SECURING, HOST_READY);
    else if (phase == HOST_READY) host_stop();
}
