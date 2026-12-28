// Run the firmware manager with synthetic link, profile and endpoint callbacks.
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include "receiver/connections.h"
#define CONFIG_BT_KEYS_OVERWRITE_OLDEST 0
#define CONFIG_BT_GATT_AUTO_SEC_REQ 0
#define CONFIG_BT_SMP_APP_PAIRING_ACCEPT 1
#define ZMK_BLE_PROFILE_COUNT 4
#define BUILD_ASSERT(e) _Static_assert((e), #e)
#define IS_ENABLED(e) (e)
#define BIT(i) (1u << (i))
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#define BT_ID_DEFAULT 0
#define BT_SECURITY_L4 4
#define BT_HCI_ERR_REMOTE_USER_TERM_CONN 19
#define ZMK_ADV_CONN_NAME 1
static const int zmk_ble_ad[] = {0};
typedef int atomic_t, k_spinlock_key_t, bt_addr_le_t;
struct k_spinlock { bool held; };
static int k_spin_lock(struct k_spinlock *l) { assert(!l->held); l->held = true; return 0; }
static void k_spin_unlock(struct k_spinlock *l, int k) { assert(!k && l->held); l->held = false; }
#define atomic_get(p) (*(p))
#define atomic_set(p,v) (*(p) = (v))
static bool atomic_cas(int *p, int old, int next) {
    if (*p != old) return false;
    *p = next;
    return true;
}
static uint32_t now;
#define k_uptime_get_32() now
struct bt_conn { int id, refs, security, drops; bool keys, mouse, digitizer; };
struct bt_conn_pairing_feat;
enum bt_security_err { BT_SECURITY_ERR_SUCCESS, BT_SECURITY_ERR_PAIR_NOT_ALLOWED };
struct bt_conn_auth_cb {
    enum bt_security_err (*pairing_accept)(struct bt_conn *, const struct bt_conn_pairing_feat *);
    void (*passkey_entry)(struct bt_conn *);
    void (*cancel)(struct bt_conn *);
};
static const struct bt_conn_auth_cb *auth;
static int host_slot, active_profile, profiles[HOST_SLOTS], bonded, checks;
static bool advertising;
static struct bt_conn *bt_conn_ref(struct bt_conn *c) { c->refs++; return c; }
static void bt_conn_unref(struct bt_conn *c) { assert(c->refs > 0); c->refs--; }
static int bt_conn_disconnect(struct bt_conn *c, int why) {
    assert(why == BT_HCI_ERR_REMOTE_USER_TERM_CONN); c->drops++; return 0;
}
static int bt_le_adv_start(int mode, const int *ad, unsigned n, void *sd, unsigned count) {
    assert(!advertising && mode && ad && n && !sd && !count); advertising = true; return 0;
}
static int bt_le_adv_stop(void) { advertising = false; return 0; }
static int bt_conn_auth_cb_overlay(struct bt_conn *c, const struct bt_conn_auth_cb *cb) {
    assert(c->refs); auth = cb; return 0;
}
static int bt_conn_set_security(struct bt_conn *c, int level) { assert(c->refs && auth && level == 4); return 0; }
static int bt_conn_get_security(struct bt_conn *c) { return c->security; }
static const int *bt_conn_get_dst(struct bt_conn *c) { return &c->id; }
static bool bt_le_bond_exists(int id, const int *addr) { return id == 0 && *addr == bonded; }
static void bt_conn_auth_cancel(struct bt_conn *c) { auth->cancel(c); }
static int bt_conn_auth_passkey_entry(struct bt_conn *c, unsigned value) {
    assert(c->refs && value < 1000000); return 0;
}
static bool zmk_ble_profile_is_open(unsigned i) { return profiles[i] == 0; }
static bool zmk_ble_active_profile_is_open(void) { return zmk_ble_profile_is_open(active_profile); }
static bool is_conn_active_profile(struct bt_conn *c) { return profiles[active_profile] == c->id; }
static int zmk_ble_prof_select(unsigned i) { active_profile = i; return 0; }
static int set_profile_address(int i, const int *id) { assert(!profiles[i]); profiles[i] = *id; return 0; }
void verify_receiver_bonds(void) { checks++; }
uint8_t bt_mouse_slots;
bool shuniu_hog_pad_subscribed(struct bt_conn *c) { return c->digitizer; }
bool shuniu_hog_subscribed(struct bt_conn *c, bool mouse) { return mouse ? c->mouse : c->keys; }
enum { ZMK_TRANSPORT_USB, ZMK_TRANSPORT_BLE };
static struct { int transport; } selected;
#define zmk_endpoints_selected() selected
bool shuniu_host_ready(void);
static void zmk_endpoints_select_transport(int transport) {
    if (!transport || shuniu_host_ready()) selected.transport = transport;
}
#include "receiver/host_link.inc"

int main(void) {
    struct bt_conn a = {.id=1}, other = {.id=2}, half = {.id=3};
    host_enabled = 1;
    host_start(0); host_start(5);
    assert(!advertising && host_phase == HOST_IDLE);
    now = UINT32_MAX - 1000;
    host_start(4); host_start(2);
    assert(advertising && host_status().slot == 4 && host_status().seconds == 60);
    now += 59999; host_tick(true); assert(host_status().seconds == 1);
    now++; host_tick(true); assert(!advertising && host_phase == HOST_IDLE);
    host_start(4); host_tick(false); assert(!advertising && !host_slot);

    host_start(4); host_connected(&a);
    assert(!auth->pairing_accept(&a, NULL) && auth->pairing_accept(&other, NULL));
    host_disconnected(&half); host_failed(&half);
    assert(host_phase == HOST_SECURING && !half.drops);
    auth->passkey_entry(&a); assert(host_phase == HOST_PIN);
    host_submit(1000000); assert(host_phase == HOST_PIN);
    host_submit(0); assert(host_phase == HOST_VERIFY);
    a.security = 4; bonded = a.id; host_paired(&a, true);
    assert(checks == 1 && host_status().saved == BIT(3));
    host_tick(true); host_output(true);
    assert(!host_output_slot() && !shuniu_hog_peer()); // no keyboard subscription
    a.keys = true; host_tick(true); assert(shuniu_host_ready() && !host_output_slot());
    host_output(true); assert(host_output_slot() == 4 && pad_route(true) == BT_KEYS_ONLY);
    a.mouse = true; host_tick(false); assert(pad_route(true) == BT_MOUSE);
    a.digitizer = true; host_tick(false); assert(host_status().digitizer);
    assert(pad_route(false) == BT_NATIVE); // independent of USB preference
    bt_mouse_slots = BIT(3); assert(pad_route(true) == BT_MOUSE);
    a.mouse = false; host_tick(false); assert(pad_route(true) == BT_KEYS_ONLY);
    bt_mouse_slots = BIT(1); assert(pad_route(false) == BT_NATIVE);
    a.digitizer = false; host_tick(false); assert(pad_route(true) == BT_KEYS_ONLY);
    a.digitizer = true; host_tick(false);
    struct bt_conn *pinned = shuniu_hog_peer(); assert(pinned == &a);
    host_output(false); assert(pad_route(true) == USB_NATIVE && shuniu_host_ready());
    host_output(true); host_disconnected(&a); host_tick(false);
    assert(!host_output_slot() && !host_slot && !shuniu_hog_peer());
    assert(!host_pad_ready());
    bt_conn_unref(pinned); assert(!a.refs);

    host_start(4); host_connected(&other); host_tick(true);
    assert(other.drops == 1 && host_phase == HOST_CLOSING);
    host_disconnected(&other); assert(!other.refs && host_phase == HOST_FAILED);
    host_stop(); assert(!host_slot && !advertising);
    host_start(4); host_connected(&a);
    assert(auth->pairing_accept(&a, NULL)); // saved means reconnect, never overwrite
    host_tick(true); assert(shuniu_host_ready() && !host_output_slot());
    host_output(true); a.keys = false; host_tick(false);
    assert(a.drops == 1 && !host_output_slot());
    host_failed(&a); host_disconnected(&a); assert(!a.refs && !host_slot);

    host_start(1); host_connected(&other); auth->passkey_entry(&other);
    auth->cancel(&other); host_tick(true); assert(other.drops == 2);
    host_disconnected(&other); host_tick(false);
    host_start(1); host_connected(&other); auth->passkey_entry(&other);
    now += HOST_WINDOW_MS; host_submit(0); host_tick(true);
    assert(host_phase == HOST_CLOSING && other.drops == 3);
    host_disconnected(&other);
    assert(!other.refs && !host_slot && !advertising && host_status().saved == BIT(3));
    // Reconnect the saved peer without selecting it. Race late half events
    // against repeated handoffs; no routing on subscription alone.
    a.keys = true;
    host_start(4); host_connected(&a); host_tick(true);
    assert(shuniu_host_ready() && !host_output_slot());
    now = UINT32_MAX - 900;
    for (unsigned i = 0; i < 10000; i++) {
        now += 43;
        a.digitizer = i & 2;
        a.mouse = i & 4;
        host_tick(false);
        host_output(!(i & 1));
        host_disconnected(&half);
        host_failed(&other);
        assert(host_output_slot() == ((i & 1) ? 0u : 4u));
        assert(pad_route(true) == ((i & 1) ? USB_NATIVE : a.digitizer ? BT_NATIVE :
                                   a.mouse ? BT_MOUSE : BT_KEYS_ONLY));
        assert(a.refs == 1 && !other.refs && !half.refs);
        assert(host_status().saved == BIT(3));
    }
    host_stop(); host_disconnected(&a);
    assert(!a.refs && !advertising && !host_slot);
    puts("Host pairing, subscription, timeout and reconnect tests passed");
}
