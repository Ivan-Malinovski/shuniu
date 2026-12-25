/*
 * Copyright (c) 2024 Nordic Semiconductor ASA
 * Modified for Shuniu: composite keyboard, dashboard and touchpad USB support.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <zephyr/usb/usbd.h>
struct usbd_context *shuniu_usbd_init_device(usbd_msg_cb_t msg_cb);

#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/usb/usbd.h>
#include <zephyr/usb/class/usbd_hid.h>

#include <zephyr/logging/log.h>
LOG_MODULE_REGISTER(main, LOG_LEVEL_INF);

#include <zmk/usb.h>
#include <zmk/usb_hid.h>
#include <zmk/events/usb_conn_state_changed.h>

static atomic_t kb_ready, mt_epoch;
uint32_t mt_usb_epoch(void) { return atomic_get(&mt_epoch); }
static void sync_reports(void);
static uint32_t kb_duration;
static struct usbd_context *ctx;
bool zmk_usb_is_hid_ready(void) { return atomic_get(&kb_ready) != 0; }
enum zmk_usb_conn_state zmk_usb_get_conn_state(void) {
    return zmk_usb_is_hid_ready() ? ZMK_USB_CONN_HID : ZMK_USB_CONN_NONE;
}
static void notify(struct k_work *work) {
    raise_zmk_usb_conn_state_changed((struct zmk_usb_conn_state_changed){.conn_state=zmk_usb_get_conn_state()});
}
static K_WORK_DEFINE(status_work, notify);
static void kb_iface_ready(const struct device *dev, const bool ready)
{
	LOG_INF("HID device %s interface is %s",
		dev->name, ready ? "ready" : "not ready");
	atomic_set(&kb_ready, ready);
	atomic_inc(&mt_epoch);
	sync_reports();
	k_work_submit(&status_work);
}

#include <zephyr/sys/byteorder.h>
#include "latency.inc"
#include "control.inc"
#include "digitizer.inc"
static int kb_get_report(const struct device *dev,
			 const uint8_t type, const uint8_t id, const uint16_t len,
			 uint8_t *const buf)
{
	if (id == 7 && type == HID_REPORT_TYPE_FEATURE) return control_read(buf,len);
	LOG_WRN("Get Report not implemented, Type %u ID %u", type, id);

	return 0;
}

static int kb_set_report(const struct device *dev,
			 const uint8_t type, const uint8_t id, const uint16_t len,
			 const uint8_t *const buf)
{
	if (id == 7 && type == HID_REPORT_TYPE_FEATURE) return control_write(buf,len);
	if (type != HID_REPORT_TYPE_OUTPUT) {
		LOG_WRN("Unsupported report type");
		return -ENOTSUP;
	}
	return 0;
}

/* Idle duration is stored but not used to calculate idle reports. */
static void kb_set_idle(const struct device *dev,
			const uint8_t id, const uint32_t duration)
{
	LOG_INF("Set Idle %u to %u", id, duration);
	kb_duration = duration;
}

static uint32_t kb_get_idle(const struct device *dev, const uint8_t id)
{
	LOG_INF("Get Idle %u to %u", id, kb_duration);
	return kb_duration;
}

static void kb_set_protocol(const struct device *dev, const uint8_t proto)
{
	LOG_INF("Protocol changed to %s",
		proto == 0U ? "Boot Protocol" : "Report Protocol");
}

static void kb_output_report(const struct device *dev, const uint16_t len,
			     const uint8_t *const buf)
{
	LOG_HEXDUMP_DBG(buf, len, "o.r.");
	kb_set_report(dev, HID_REPORT_TYPE_OUTPUT, 0U, len, buf);
}

struct hid_device_ops kb_ops = {
	.iface_ready = kb_iface_ready,
	.get_report = kb_get_report,
	.set_report = kb_set_report,
	.set_idle = kb_set_idle,
	.get_idle = kb_get_idle,
	.set_protocol = kb_set_protocol,
	.output_report = kb_output_report,
};

/* doc device msg-cb start */
static void msg_cb(struct usbd_context *const usbd_ctx,
		   const struct usbd_msg *const msg)
{
	LOG_INF("USBD message: %s", usbd_msg_type_string(msg->type));

	if (msg->type == USBD_MSG_RESUME || msg->type == USBD_MSG_SUSPEND) {
		atomic_inc(&mt_epoch);
		sync_reports();
	}
	if (msg->type == USBD_MSG_CONFIGURATION) {
		LOG_INF("\tConfiguration value %d", msg->status);
	}

	if (usbd_can_detect_vbus(usbd_ctx)) {
		if (msg->type == USBD_MSG_VBUS_READY) {
			if (usbd_enable(usbd_ctx)) {
				LOG_ERR("Failed to enable device support");
			}
		}

		if (msg->type == USBD_MSG_VBUS_REMOVED) {
			if (usbd_disable(usbd_ctx)) {
				LOG_ERR("Failed to disable device support");
			}
		}
	}
}
/* doc device msg-cb end */

static void usb_recover(void *a,void *b,void *c) {
    for(int i=0;i<2 && ctx && !zmk_usb_is_hid_ready();i++) {
        if(usbd_disable(ctx)) return;
        atomic_inc(&usb_retries);
        k_msleep(350);
        if(usbd_enable(ctx)) return;
        k_msleep(2500);
    }
}
K_THREAD_DEFINE(recovery, 2304,usb_recover,NULL,NULL,NULL,9,0,2000);
static int receiver_init(void)
{
	const struct device *hid = DEVICE_DT_GET(DT_NODELABEL(hid_dev_0));
	if (!device_is_ready(hid)) return -ENODEV;
	int rc = hid_device_register(hid, zmk_hid_report_desc, sizeof(zmk_hid_report_desc), &kb_ops);
	if (rc) return rc;
	rc = hid_device_register(MT_DEVICE, digitizer_desc, sizeof(digitizer_desc), &mt_ops);
	if (rc) return rc;
	ctx = shuniu_usbd_init_device(msg_cb);
	if (!ctx) return -ENODEV;
	if (!usbd_can_detect_vbus(ctx)) {
		rc = usbd_enable(ctx);
		if (rc) return rc;
	}
	return 0;
}
SYS_INIT(receiver_init, APPLICATION, CONFIG_ZMK_USB_INIT_PRIORITY);

struct packet { uint32_t arrival; bool timed; uint8_t len, data[64]; };
#include "state_queue.h"
STATE_QUEUE(reports, struct packet, 32, 3)
static struct reports outgoing;
static struct k_spinlock report_lock;
K_SEM_DEFINE(report_ready, 0, 1);
UDC_STATIC_BUF_DEFINE(tx, 64);
static void sync_reports(void) {
    k_spinlock_key_t key = k_spin_lock(&report_lock);
    reports_sync(&outgoing);
    k_spin_unlock(&report_lock, key);
    k_sem_give(&report_ready);
}
static void send_thread(void *a, void *b, void *c) {
    struct packet p;
    for (;;) {
        k_sem_take(&report_ready, K_FOREVER);
        while (ctx && zmk_usb_is_hid_ready() && !usbd_is_suspended(ctx)) {
            k_spinlock_key_t key = k_spin_lock(&report_lock);
            bool more = reports_get(&outgoing, &p);
            k_spin_unlock(&report_lock, key);
            if (!more) break;
            if (!p.len) continue; // This report ID has never been used.
            memcpy(tx, p.data, p.len);
            uint32_t start = p.timed ? k_cycle_get_32() : 0;
            int rc = hid_device_submit_report(DEVICE_DT_GET(DT_NODELABEL(hid_dev_0)), p.len, tx);
            // kb_ops has no input_report_done callback: Zephyr waits on in_sem.
            if (!rc && p.timed) {
                uint32_t end = k_cycle_get_32();
                lat_record(LAT_RX, (k_cyc_to_us_floor32(start-p.arrival)+50)/100, 0);
                lat_record(LAT_USB, (k_cyc_to_us_floor32(end-start)+50)/100, 0);
            }
            if (rc) {
                k_msleep(10);
                sync_reports();
                break;
            }
        }
    }
}
K_THREAD_DEFINE(usb_sender, 2048, send_thread, NULL, NULL, NULL, 5, 0, 0);
static int enqueue(const void *src, size_t len) {
    if (!len || len > 64) return -EMSGSIZE;
    struct packet p = {.len = len};
    memcpy(p.data, src, len);
    unsigned id = p.data[0] - 1u;
    if (id >= ARRAY_SIZE(outgoing.latest)) return -EINVAL;
    k_spinlock_key_t key = k_spin_lock(&report_lock);
    if (p.data[0] == ZMK_HID_REPORT_ID_KEYBOARD && atomic_ptr_get(&lat_owner) == k_current_get()
        && !outgoing.pending && outgoing.count < ARRAY_SIZE(outgoing.fifo)) {
        p.arrival = lat_start;
        p.timed = true;
    }
    reports_put(&outgoing, id, p);
    outgoing.latest[id].timed = false; // never count replayed reports
    // Reconciliation may replay button state, never motion or scroll.
    if (p.data[0] == ZMK_HID_REPORT_ID_MOUSE) {
        size_t offset = offsetof(struct zmk_hid_mouse_report, body.d_x);
        memset(outgoing.latest[id].data + offset, 0, sizeof(p.data) - offset);
    }
    k_spin_unlock(&report_lock, key);
    k_sem_give(&report_ready);
    return 0;
}
int zmk_usb_hid_send_keyboard_report(void) {
    return enqueue(zmk_hid_get_keyboard_report(), sizeof(struct zmk_hid_keyboard_report));
}
int zmk_usb_hid_send_consumer_report(void) {
    return enqueue(zmk_hid_get_consumer_report(), sizeof(struct zmk_hid_consumer_report));
}

#if IS_ENABLED(CONFIG_ZMK_POINTING)
int zmk_usb_hid_send_mouse_report(void) {
    return enqueue(zmk_hid_get_mouse_report(), sizeof(struct zmk_hid_mouse_report));
}
#endif
