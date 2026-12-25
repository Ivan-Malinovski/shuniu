// Separate HID interface so hid-multitouch never claims the keyboard.
#include "multitouch.h"
#define MT_DEVICE DEVICE_DT_GET(DT_NODELABEL(hid_dev_1))
// One finger: tip, padding, contact ID, X/Y. Physical dimensions in 0.1 mm.
#define MT_RANGE 0x26,(MT_MAX & 255),MT_MAX >> 8, 0x46,(MT_MM10 & 255),MT_MM10 >> 8
#define FINGER_FIELDS                                                        \
  0x05,0x0d, 0x09,0x22, 0xa1,2,                                             \
  0x15,0, 0x25,1, 0x75,1, 0x95,1, 0x09,0x42, 0x81,2,                       \
  0x75,7, 0x81,3,                                                           \
  0x75,8, 0x25,4, 0x09,0x51, 0x81,2,                                       \
  0xa4, 0x05,1, 0x55,0x0e, 0x65,0x11, 0x75,16,                             \
  MT_RANGE, 0x09,0x30, 0x81,2,                             \
  MT_RANGE, 0x09,0x31, 0x81,2, 0xb4, 0xc0
static const uint8_t digitizer_desc[] = {
  0x05,0x0d, 0x09,5, 0xa1,1, 0x85,1, // Digitizers / Touch Pad
  FINGER_FIELDS, FINGER_FIELDS, FINGER_FIELDS, FINGER_FIELDS, FINGER_FIELDS,
  0x25,MT_SLOTS, 0x09,0x54, 0x81,2, // Contact Count (including lifts)
  0x85,2, 0x09,0x55, 0xb1,2,        // Contact Count Maximum
  0xc0
};
#undef FINGER_FIELDS
#undef MT_RANGE
static int mt_get(const struct device *dev, uint8_t type, uint8_t id,
                  uint16_t len, uint8_t *buf) {
  if (type != HID_REPORT_TYPE_FEATURE || id != 2 || len < 2) return -ENOTSUP;
  buf[0] = 2;
  buf[1] = MT_SLOTS;
  return 2;
}
// Do not block the display or the keyboard queue waiting for a host poll.
static atomic_t mt_busy;
UDC_STATIC_BUF_DEFINE(mt_tx, sizeof(struct mt_report));
static void mt_done(const struct device *dev, const uint8_t *report) {
  atomic_clear(&mt_busy);
}
static const struct hid_device_ops mt_ops = {
  .get_report = mt_get, .input_report_done = mt_done,
};
int mt_submit(const struct mt_report *report) {
  if (!ctx || usbd_is_suspended(ctx)) return -EAGAIN;
  if (!atomic_cas(&mt_busy, 0, 1)) return -EBUSY;
  memcpy(mt_tx, report, sizeof(*report));
  int rc = hid_device_submit_report(MT_DEVICE, sizeof(*report), mt_tx);
  if (rc) atomic_clear(&mt_busy);
  return rc;
}
