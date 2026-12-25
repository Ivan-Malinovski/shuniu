# SPDX-License-Identifier: MIT
"""Optional position timestamps for Shuniu. Keep the standard 16-byte bitmap."""

def instrument(service, replace):
    marker = 'BT_GATT_SERVICE_DEFINE(\n    split_svc,'
    service = replace(service, marker, '''
#include <zephyr/sys/byteorder.h>
static atomic_t clock_start, clock_active;
static uint32_t clock_units(void) { return k_ticks_to_us_floor64(k_uptime_ticks()) / 100; }
static ssize_t clock_read(struct bt_conn *conn, const struct bt_gatt_attr *attr,
                          void *buf, uint16_t len, uint16_t offset) {
    uint8_t stamp[4];
    sys_put_le32(clock_units(), stamp);
    atomic_set(&clock_start,k_uptime_get_32());
    atomic_set(&clock_active,1);
    return bt_gatt_attr_read(conn,attr,buf,len,offset,stamp,sizeof(stamp));
}
''' + marker)
    anchor = '    BT_GATT_CHARACTERISTIC(BT_UUID_DECLARE_128(ZMK_SPLIT_BT_SELECT_PHYS_LAYOUT_UUID),'
    service = replace(service, anchor, '''    BT_GATT_CHARACTERISTIC(BT_UUID_DECLARE_128(BT_UUID_128_ENCODE(
        0x7d8238b6, 0x49cb, 0x46c9, 0xa051, 0x98b164503003)),
        BT_GATT_CHRC_READ, BT_GATT_PERM_READ_ENCRYPT, clock_read, NULL, NULL),
''' + anchor)
    service = replace(service,'sizeof(char[POS_STATE_LEN])','sizeof(char[POS_STATE_LEN + 4])')
    service = replace(service,'uint8_t discarded_state[POS_STATE_LEN];','uint8_t discarded_state[POS_STATE_LEN + 4];')
    if 'static atomic_t lily58_mv;' in service:
        service = replace(service, '        uint16_t mv = atomic_get(&lily58_mv);',
                          '        if (state[POS_STATE_LEN] != 0x59) {\n            uint16_t mv = atomic_get(&lily58_mv);')
        service = replace(service, '        state[POS_STATE_LEN+3] = mv >> 8;',
                          '            state[POS_STATE_LEN+3] = mv >> 8;\n        }')
    else:
        service = replace(service,'uint8_t state[POS_STATE_LEN];','uint8_t state[POS_STATE_LEN + 4];')
        service = replace(service,'&split_svc.attrs[1], &state, sizeof(state)',
                          '&split_svc.attrs[1], &state, state[POS_STATE_LEN] == 0x59 ? sizeof(state) : POS_STATE_LEN')
    return replace(service,'    int err = k_msgq_put(&position_state_msgq, position_state, K_MSEC(100));','''    uint8_t snapshot[POS_STATE_LEN + 4] = {0};
    if (atomic_get(&clock_active)) {
        if (k_uptime_get_32() - (uint32_t)atomic_get(&clock_start) < 15000) {
            snapshot[POS_STATE_LEN] = 0x59;
            sys_put_le24(clock_units(), snapshot + POS_STATE_LEN + 1);
        } else atomic_clear(&clock_active);
    }
    memcpy(snapshot, position_state, POS_STATE_LEN);
    int err = k_msgq_put(&position_state_msgq, snapshot, K_MSEC(100));''')
