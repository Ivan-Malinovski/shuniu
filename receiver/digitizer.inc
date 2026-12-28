// Separate HID interface so hid-multitouch never claims the keyboard.
#include "mt_onset.h"
#define MT_DEVICE DEVICE_DT_GET(DT_NODELABEL(hid_dev_1))
// One finger: tip, padding, contact ID, X/Y. Physical dimensions in 0.1 mm.
#define MT_RANGE 0x26,(MT_USB_MAX & 255),MT_USB_MAX >> 8, 0x46,(MT_MM10 & 255),MT_MM10 >> 8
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
// The sole in-flight buffer also owns its sample time. Exclude synthetic
// reports and completions across USB suspend or reconfiguration.
static uint32_t mt_started, mt_generation;
static struct lat_window mt_latency;
static uint32_t mt_completed;
static struct mt_onset onset;
static struct mt_restart restart;
#ifdef CONFIG_SHUNIU_PAD_SOFTSTART
static unsigned midpoints;
void mt_midpoint_sent(void) {
  k_spinlock_key_t key = k_spin_lock(&lat_lock);
  ++midpoints;
  k_spin_unlock(&lat_lock, key);
}
#endif
// The S3 cycle counter wraps in ~17.9 s at 240 MHz. Only tag early
// samples inside a short, unambiguous window; ordinary reports never stop.
static uint32_t onset_begin_ms;
void mt_onset_reset(void) {
  k_spinlock_key_t key = k_spin_lock(&lat_lock);
  onset = (struct mt_onset){0};
  restart = (struct mt_restart){0};
  k_spin_unlock(&lat_lock, key);
}
void mt_onset_input(const struct mt_report *prev, const struct mt_report *next,
                    uint32_t cycles, int gain) {
  k_spinlock_key_t key = k_spin_lock(&lat_lock);
  uint32_t now = k_uptime_get_32();
  if (!onset.held) {
    onset_begin_ms = now;
#ifdef CONFIG_SHUNIU_PAD_SOFTSTART
    midpoints = 0;
#endif
  }
  if (!mt_mask(next) || now - onset_begin_ms < 8000) {
    onset_sample(&onset, prev, next, cycles, gain);
    restart_sample(&restart, &onset, prev, next, cycles, gain,
                   k_us_to_cyc_ceil32(600000), k_us_to_cyc_ceil32(50000));
  } else if (mt_mask(next) != mt_mask(prev)) {
    onset.mixed = true;
  }
  k_spin_unlock(&lat_lock, key);
}
// Atomic paired snapshot. Both timelines use the same touchdown as t=0.
static void mt_compare(uint8_t *buf, bool quiet) {
  k_spinlock_key_t key = k_spin_lock(&lat_lock);
  struct mt_onset first = onset, second = restart.burst;
  uint16_t still = restart.captured_still;
  bool confirmed = restart.confirmed;
  uint8_t gaps = restart.gaps;
  uint32_t tail = restart.travel >= 8 && !confirmed ? restart.last_read - restart.last_change : 0;
  k_spin_unlock(&lat_lock, key);
  memcpy(buf + 1, "L58S3:d", 7);
  buf[8] = 2;
  if (!first.samples || first.mixed) return;
  buf[9] = first.held ? 1 : 2;
  sys_put_le16(first.samples, buf + 10);
  if (quiet) {
    // Two spare bytes per stroke. Old readers see only strict restarts.
    buf[38] = confirmed ? 'R' : second.changes ? 'C' : 'N';
    buf[39] = gaps;
    sys_put_le16(k_cyc_to_ms_floor32(tail), buf + 62);
  } else if (!confirmed) second.changes = 0;
  if (second.changes) {
    sys_put_le16(still, buf + 12);
    sys_put_le16(k_cyc_to_ms_floor32(second.tag[1] - second.tag[0]), buf + 14);
  }
  for (int j = 0; j < 2; ++j) {
    const struct mt_onset *s = j ? &second : &first;
    uint8_t *out = buf + 16 + 24*j;
    out[0] = s->completed >> 1;
    for (unsigned i = 0; i < s->changes; ++i) {
      // A very short first stroke may not have filled its seven slots.
      if (!j && confirmed && s->tag[i+1] == second.tag[1]) break;
      out[1 + i*3] = s->step[i];
      sys_put_le16(k_cyc_to_ms_floor32(s->tag[i+1] - first.tag[0]), out + 2 + i*3);
    }
  }
}
static void mt_stats(uint8_t *buf) {
  k_spinlock_key_t key = k_spin_lock(&lat_lock);
  struct lat_window copy = mt_latency;
  uint32_t total = mt_completed;
  struct mt_onset start = onset;
#ifdef CONFIG_SHUNIU_PAD_SOFTSTART
  buf[9] = 0x80 | MIN(midpoints, 127u);
#endif
  k_spin_unlock(&lat_lock, key);
  struct lat_summary s = lat_summarize(&copy);
  memcpy(buf + 1, "L58S3:d", 7);
  buf[8] = 1;
  const uint16_t fields[] = {s.count, s.last, s.median, s.p95, s.p99, s.worst};
  for (unsigned j = 0; j < ARRAY_SIZE(fields); ++j) sys_put_le16(fields[j], buf + 10 + 2*j);
  sys_put_le32(total, buf + 22);
  if (!start.samples || start.mixed) return;
  memcpy(buf + 26, "F1", 2);
  buf[28] = start.held;
  buf[29] = start.completed;
  sys_put_le16(start.samples, buf + 30);
  for (int i = 0; i < start.changes; ++i) {
    uint8_t *step = buf + 32 + 4*i;
    uint32_t ms = k_cyc_to_ms_floor32(start.tag[i+1] - start.tag[0]);
    sys_put_le16(MIN(ms, UINT16_MAX), step);
    step[2] = start.sample[i];
    step[3] = start.step[i];
  }
  sys_put_le16(start.delay[0], buf + 60);
  sys_put_le16(start.delay[1], buf + 62);
}
UDC_STATIC_BUF_DEFINE(mt_tx, sizeof(struct mt_report));
static void mt_done(const struct device *dev, const uint8_t *report) {
  if (mt_started && mt_generation == mt_usb_epoch()) {
    uint32_t us = k_cyc_to_us_floor32(k_cycle_get_32() - mt_started);
    k_spinlock_key_t key = k_spin_lock(&lat_lock);
    lat_push(&mt_latency, MIN(us / 100u, UINT16_MAX));
    if (k_uptime_get_32() - onset_begin_ms < 9000) {
      onset_done(&onset, mt_started, MIN(us / 100u, UINT16_MAX));
      if (restart.burst.changes) onset_done(&restart.burst, mt_started, 0);
    }
    ++mt_completed;
    k_spin_unlock(&lat_lock, key);
  }
  atomic_clear(&mt_busy);
  panel_signal_work();
}
static const struct hid_device_ops mt_ops = {
  .get_report = mt_get, .input_report_done = mt_done,
};
int mt_submit(const struct mt_report *report, uint32_t cycles) {
  if (!ctx || usbd_is_suspended(ctx)) return -EAGAIN;
  if (!atomic_cas(&mt_busy, 0, 1)) return -EBUSY;
  mt_generation = mt_usb_epoch();
  mt_started = cycles;
  memcpy(mt_tx, report, sizeof(*report));
  int rc = hid_device_submit_report(MT_DEVICE, sizeof(*report), mt_tx);
  if (rc) atomic_clear(&mt_busy);
  return rc;
}
