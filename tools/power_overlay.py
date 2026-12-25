"""Generate private build inputs from a compatible ZMK checkout. Never edit upstream."""
from pathlib import Path
import sys


def replace(src, old, new):
    if src.count(old) != 1:
        raise ValueError(f'Unsupported ZMK revision at {old[:48]}')
    return src.replace(old, new)


def generate(app, out, timed=False):
    src = app/'src'
    service = (src/'split/bluetooth/service.c').read_text()
    activity = (src/'activity.c').read_text()
    service = replace(service, 'BT_GATT_SERVICE_DEFINE(\n    split_svc,', '''// Keep the original encrypted one-byte command for v1 receivers.
extern void shuniu_set_sleep(uint32_t seconds, bool temporary);
static atomic_t radio_target;
static void request_timing(struct bt_conn *conn, void *unused) {
    struct bt_conn_info info;
    unsigned target = atomic_get(&radio_target);
    if (!target || bt_conn_get_security(conn) < BT_SECURITY_L2 ||
        bt_conn_get_info(conn, &info) || info.state != BT_CONN_STATE_CONNECTED) return;
    // Never block the ATT handler on the controller. A write acknowledges the
    // desired policy, not successful negotiation; the central samples reality.
    (void)bt_conn_le_param_update(conn, BT_LE_CONN_PARAM(6, 6, target, 400));
}
static void timing_work_fn(struct k_work *work) {
    bt_conn_foreach(BT_CONN_TYPE_LE, request_timing, NULL);
}
static K_WORK_DELAYABLE_DEFINE(timing_work, timing_work_fn);
static atomic_t fallback_sec = ATOMIC_INIT(-1);
static void policy_disconnected(struct bt_conn *conn, uint8_t reason) {
    atomic_clear(&radio_target);
    int fallback = atomic_set(&fallback_sec, -1);
    if (fallback >= 0) shuniu_set_sleep(fallback, false);
}
BT_CONN_CB_DEFINE(shuniu_policy_cb) = {.disconnected = policy_disconnected};
static ssize_t profile_write(struct bt_conn *conn, const struct bt_gatt_attr *attr,
                             const void *buf, uint16_t len, uint16_t offset, uint8_t flags) {
    if (offset || flags || len != 1) return BT_GATT_ERR(BT_ATT_ERR_INVALID_ATTRIBUTE_LEN);
    uint8_t profile = *(const uint8_t *)buf;
    if (profile < 1 || profile > 3) return BT_GATT_ERR(BT_ATT_ERR_VALUE_NOT_ALLOWED);
    atomic_clear(&radio_target);
    atomic_set(&fallback_sec, -1);
    shuniu_set_sleep(profile == 1 ? 0 : profile == 2 ? 3600 : 900, false);
    return len;
}
static ssize_t dynamic_write(struct bt_conn *conn, const struct bt_gatt_attr *attr,
                             const void *buf, uint16_t len, uint16_t offset, uint8_t flags) {
    if (offset || flags || len != 4) return BT_GATT_ERR(BT_ATT_ERR_INVALID_ATTRIBUTE_LEN);
    uint32_t word = sys_get_le32(buf), seconds = (word >> 11) & 0x1ffffu;
    unsigned shared = word >> 28;
    unsigned latency = (word >> 2) & 255;
    if (shared > 2 || !(word & 3) || (latency != 30 && latency != 60 && latency != 120) ||
        (seconds && (seconds < 30 || seconds > 86400)))
        return BT_GATT_ERR(BT_ATT_ERR_VALUE_NOT_ALLOWED);
    // If the receiver disappears before arming, start the normal local timer.
    atomic_set(&fallback_sec, shared ? (int)seconds : -1);
    shuniu_set_sleep(shared ? (shared == 2 ? 30 : 0) : seconds, (word & BIT(10)) != 0);
    atomic_set(&radio_target, latency);
    k_work_reschedule(&timing_work, K_MSEC(100));
    return len;
}

BT_GATT_SERVICE_DEFINE(
    split_svc,''')
    anchor = '    BT_GATT_CHARACTERISTIC(BT_UUID_DECLARE_128(ZMK_SPLIT_BT_SELECT_PHYS_LAYOUT_UUID),'
    service = replace(service, anchor, '''    BT_GATT_CHARACTERISTIC(BT_UUID_DECLARE_128(BT_UUID_128_ENCODE(
        0x7d8238b6, 0x49cb, 0x46c9, 0xa051, 0x98b164503002)),
        BT_GATT_CHRC_WRITE, BT_GATT_PERM_WRITE_ENCRYPT, NULL, dynamic_write, NULL),
    BT_GATT_CHARACTERISTIC(BT_UUID_DECLARE_128(BT_UUID_128_ENCODE(
        0x7d8238b6, 0x49cb, 0x46c9, 0xa051, 0x98b164503001)),
        BT_GATT_CHRC_WRITE, BT_GATT_PERM_WRITE_ENCRYPT, NULL, profile_write, NULL),
''' + anchor)
    activity = replace(activity, '#define MAX_IDLE_MS CONFIG_ZMK_IDLE_TIMEOUT', '''#if !IS_ENABLED(CONFIG_ZMK_SLEEP)
#error Shuniu sleep profile requires ZMK_SLEEP
#endif
#define MAX_IDLE_MS CONFIG_ZMK_IDLE_TIMEOUT''')
    activity = replace(activity, '            zmk_pm_resume_devices();', '            zmk_pm_resume_devices();\n            note_activity();')
    activity = replace(activity, '#define MAX_SLEEP_MS CONFIG_ZMK_IDLE_SLEEP_TIMEOUT', '''// Default to awake until the receiver sets policy. Never sleep through a held key.
static atomic_t sleep_ms, temporary_policy;
extern atomic_t shuniu_matrix_ready;
extern bool shuniu_matrix_can_wake(void);
static atomic_t policy_since;
void shuniu_set_sleep(uint32_t seconds, bool temporary) {
    uint32_t timeout = seconds * 1000u;
    unsigned key = irq_lock();
    if (atomic_get(&sleep_ms) != timeout || atomic_get(&temporary_policy) != temporary) {
        atomic_set(&policy_since, k_uptime_get_32());
        atomic_set(&sleep_ms, timeout);
        atomic_set(&temporary_policy, temporary);
    }
    irq_unlock(key);
}
static bool sleep_due(uint32_t now, uint32_t idle) {
    uint32_t timeout = atomic_get(&sleep_ms);
    if (!timeout || atomic_get(&shuniu_matrix_ready) != 1 || !shuniu_matrix_can_wake()) return false;
    return idle >= timeout && now - (uint32_t)atomic_get(&policy_since) >= timeout;
}''')
    # Single interrupt-driven matrix. An ISR during rearming must win the race.
    matrix = (app/'module/drivers/kscan/kscan_gpio_matrix.c').read_text()
    matrix = replace(matrix, '#define USE_INTERRUPTS (!USE_POLLING)', '''#define USE_INTERRUPTS (!USE_POLLING)
#if !USE_INTERRUPTS || DT_NUM_INST_STATUS_OKAY(DT_DRV_COMPAT) != 1 || !DT_INST_PROP(0, wakeup_source)
#error Expected one wake-capable interrupt matrix
#endif''')
    anchor = 'static int kscan_matrix_interrupt_enable(const struct device *dev) {'
    matrix = replace(matrix, anchor, 'atomic_t shuniu_matrix_ready;\n'+anchor+'\n    atomic_set(&shuniu_matrix_ready, 2);')
    matrix = replace(matrix, 'return kscan_matrix_set_all_outputs(dev, 1);', """err = kscan_matrix_set_all_outputs(dev, 1);
    if (!err) atomic_cas(&shuniu_matrix_ready, 2, 1);
    return err;""")
    anchor = 'static int kscan_matrix_interrupt_disable(const struct device *dev) {'
    matrix = replace(matrix, anchor, anchor+'\n    atomic_set(&shuniu_matrix_ready, 0);')
    activity = replace(activity, '        sys_poweroff();', """        // Single-core nRF: don't let the scanner disarm wake between check and OFF.
        unsigned int key = irq_lock();
        uint32_t now = k_uptime_get_32();
        if (sleep_due(now, now - activity_last_uptime) && !is_usb_power_present())
            sys_poweroff();
        irq_unlock(key);
        zmk_pm_resume_devices();
        note_activity();
        return;""")
    activity = replace(activity, 'int32_t current = k_uptime_get();','uint32_t current = k_uptime_get_32();')
    activity = replace(activity, 'int32_t inactive_time = current', 'uint32_t inactive_time = current')
    activity = replace(activity, 'inactive_time > MAX_SLEEP_MS', 'sleep_due(current, inactive_time)')
    if timed:
        from timed_half import instrument
        service = instrument(service, replace)
    out.mkdir(parents=True, exist_ok=True)
    matrix += '''
// A wakeup-source node is only a capability. Require runtime enablement too.
bool shuniu_matrix_can_wake(void) {
    return pm_device_wakeup_is_enabled(DEVICE_DT_INST_GET(0));
}
'''
    (out/'matrix.c').write_text(matrix)
    (out/'activity.c').write_text(activity)
    (out/'service.c').write_text(service)


if __name__ == '__main__':
    if len(sys.argv) not in (3, 4) or (len(sys.argv) == 4 and sys.argv[3] != "--timing"):
        sys.exit("usage: power_overlay.py APP OUT [--timing]")
    generate(Path(sys.argv[1]), Path(sys.argv[2]), len(sys.argv) == 4)
