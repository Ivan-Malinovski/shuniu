#include "dashboard_state.h"
#include "snapshot.h"
#include "storage.inc"
#include <soc/rtc_cntl_reg.h>
#include <zephyr/sys/byteorder.h>
extern unsigned panel_links(void);
extern int panel_battery(unsigned side), panel_signal(int i);
extern atomic_t radio_init, scan_error, link_error, scan_stage, left_attempts,
    first_drop;
static void enter_download(struct k_work *work) {
  usbd_disable(ctx);
  k_msleep(100);
  sys_clear_bit(RTC_CNTL_USB_CONF_REG, RTC_CNTL_SW_HW_USB_PHY_SEL_S);
  sys_set_bit(RTC_CNTL_OPTION1_REG, RTC_CNTL_FORCE_DOWNLOAD_BOOT_S);
  sys_set_bit(RTC_CNTL_OPTIONS0_REG, RTC_CNTL_SW_SYS_RST_S);
}
static K_WORK_DELAYABLE_DEFINE(download_work, enter_download);
static uint16_t offset;
#ifdef CONFIG_SHUNIU_COLOUR
#include "snapshot_runs.h"
static bool run_capture;
static unsigned run_pixel;
#endif
atomic_t agent_bits, agent_stamp, dashboard_stamp, page_request;
// One report, copied under a short lock; no SPI or drawing inside the lock.
static struct k_spinlock host_lock;
static uint8_t host_data[DASHBOARD_BYTES];
static char home_card[46];
static uint32_t card_stamp;
void panel_card(char *dst) {
  k_spinlock_key_t key = k_spin_lock(&host_lock);
  if (k_uptime_get_32() - card_stamp >= 9000) home_card[0] = 0;
  memcpy(dst, home_card, sizeof home_card);
  k_spin_unlock(&host_lock, key);
}
void panel_host(uint8_t *dst) {
  k_spinlock_key_t key = k_spin_lock(&host_lock);
  memcpy(dst, host_data, sizeof(host_data));
  k_spin_unlock(&host_lock, key);
}
atomic_t clock_data, clock_stamp, tray_request, pet_request;
static bool screen_mode, metadata, perf, query_latency, query_orbit, orbit_timing_page;
extern atomic_t link_timing[2];
static atomic_t usb_retries;
int panel_counter(unsigned index) {
  extern atomic_t key_sub[2];
  static atomic_t *const counters[] = {
      &usb_retries, &radio_init, &scan_stage, &scan_error, &link_error, &first_drop,
      &left_attempts, &key_sub[0], &key_sub[1], &records, &malformed, &loaded,
      &persisted, &saves_retried, &load_rc, &probe_rc, &store_rc, &retry_rc};
  return index < ARRAY_SIZE(counters) ? atomic_get(counters[index]) : 0;
}
#include "adaptive.h"
extern atomic_t power_mode, power_ack[2], power_request, power_receipt;
extern atomic_t sleep_request, sleep_receipt, adaptive_seconds, dynamic_half[2];
static bool query_sleep, query_power, query_pad_stats, query_pad_compare, query_quiet;
static unsigned query_touch;
#ifdef CONFIG_SHUNIU_GT_MATRIX
static bool query_matrix;
static uint8_t matrix_page;
#endif
static bool query_usage, query_timer;
static uint8_t timer_reply[10];
extern bool timer_report(unsigned op, unsigned seconds, uint8_t *dst);
extern bool timer_notice(void);
extern atomic_t usage_mode, usage_tap, usage_active, host_providers, local_providers;
static bool clock_ack;
static bool set_host_time(const uint8_t *t) {
  if (t[0] > 23 || t[1] > 59 || t[2] > 6 || !t[3] || t[3] > 31 || !t[4] || t[4] > 12)
    return false;
  atomic_set(&clock_data, t[0] * 60 + t[1] + (t[2] << 11) + (t[3] << 14) + (t[4] << 19));
  atomic_set(&clock_stamp, k_uptime_get_32());
  return true;
}
static int control_write(const uint8_t *buf, uint16_t len) {
  if (len != 64 || buf[0] != 7 || memcmp(buf + 1, "L58S3:", 6))
    return -EINVAL;
  query_touch = 0;
  query_usage = query_timer = false;
  query_sleep = buf[7] == 'N';
  query_power = buf[7] == 'Q';
  metadata = buf[7] == 'M';
  query_latency = buf[7] == 'Z';
  query_pad_stats = buf[7] == 'd';
  query_pad_compare = query_pad_stats && buf[8] == 1;
  query_quiet = query_pad_compare && buf[9] == 'Q';
  perf = buf[7] == 'F';
  query_orbit = buf[7] == 'E';
  orbit_timing_page = query_orbit && buf[8] == 1;
#ifdef CONFIG_SHUNIU_GT_MATRIX
  query_matrix = buf[7] == 'm';
  if (query_matrix) {
    extern int gt_matrix_start(unsigned op);
    if (memcmp(buf + 8, "MATRIX02", 8) || buf[17] >= 4) return -EINVAL;
    matrix_page = buf[17];
    return gt_matrix_start(buf[16]);
  }
#endif
  switch (buf[7]) {
  case 'O': {
    unsigned seconds = sys_get_le16(buf + 10);
    if (buf[8] != 1 || buf[9] > 7 || (buf[9] != 1 && seconds)) return -EINVAL;
    timer_report(buf[9], seconds, timer_reply);
    query_timer = true;
    break;
  }
  case 'i': {
    extern int gt_request(unsigned mode, uint32_t generation);
    if (memcmp(buf + 8, "GT911-V1", 8)) return -EINVAL;
    return gt_request(buf[16], sys_get_le32(buf + 17));
  }
  case 'I':
    if (buf[8] >= 4) return -EINVAL;
    query_touch = buf[8] + 1;
    break;
  case 'C': {
    bool media = buf[8] == 2;
    int end = media ? 53 : 29;
    if ((!media && buf[8] != 1) || buf[end]) return -EINVAL;
    if (media) {
      const char *line = (const char *)buf + 9;
      const char *sep = strchr(line, ':');
      if (!sep || sep == line || sep - line > 9 || !sep[1] || strlen(sep + 1) > 34)
        return -EINVAL;
    }
    for (int i = 9; i < end && buf[i]; i++) {
      uint8_t c = buf[i];
      if (!(c >= 'A' && c <= 'Z') && !(c >= '0' && c <= '9') &&
          !strchr(" .:%+-", c)) return -EINVAL;
    }
    k_spinlock_key_t key = k_spin_lock(&host_lock);
    // Marker is internal and cannot appear in the v1 alphabet.
    if (media) home_card[0] = '>';
    memcpy(home_card + media, buf + 9, end - 8);
    card_stamp = k_uptime_get_32();
    k_spin_unlock(&host_lock, key);
    break;
  }
  case 'z':
    if (buf[8] > 1) return -EINVAL;
    lat_run(buf[8] != 0);
    break;
  case 'd':
  case 'Z':
  case 'E':
  case 'F':
    screen_mode = false;
    break;
  case 'L': {
    extern void panel_set_latency(unsigned latency);
    extern void panel_override_skip(bool enabled);
    extern bool panel_testing(void);
    if (buf[8] == 120 || buf[8] == 0) {
      if (atomic_get(&power_mode) != ADAPTIVE || panel_testing()) return -EBUSY;
      panel_override_skip(buf[8] == 120);
      break;
    }
    if (buf[8] != 30 && buf[8] != 60) return -EINVAL;
    if (atomic_get(&power_mode) == ADAPTIVE) return -EBUSY;
    panel_set_latency(buf[8]);
    break;
  }
  case 'G': {
    extern atomic_t rotate_request;
    if (!buf[8] || buf[8] > 15) return -EINVAL;
    atomic_set(&rotate_request, 16 + buf[8]);
    break;
  }
  case 'R': {
    extern atomic_t rotate_request;
    if (buf[8] > 3 || buf[9] > 1)
      return -EINVAL;
    atomic_set(&rotate_request, 1 + buf[8] + 4 * buf[9]);
    break;
  }
  case 'T':
    if (!set_host_time(buf + 8)) return -EINVAL;
    break;
  case 'V':
    if (buf[8] > 1)
      return -EINVAL;
    atomic_set(&tray_request, 1 + buf[8]);
    break;
  case 'K':
    if (buf[8] > 1)
      return -EINVAL;
    atomic_set(&pet_request, 1 + buf[8]);
    break;
  case 'P':
    if (buf[8] > 5)
      return -EINVAL;
    atomic_set(&page_request, buf[8] + 1);
    break;
  case 'H': {
    if (buf[8] != 1 || buf[9] > 1)
      return -EINVAL;
    k_spinlock_key_t key = k_spin_lock(&host_lock);
    memcpy(host_data, buf + 9, sizeof(host_data));
    query_usage = host_data[USAGE_VERSION] == 1 &&
                  (host_data[USAGE_BUSY] == 1 || host_data[USAGE_BUSY] == 2);
    unsigned providers = provider_mask(host_data[PROVIDERS]);
    atomic_set(&host_providers, providers);
    atomic_set(&usage_active, query_usage);
    if (!query_usage) atomic_set(&usage_tap, 0);
    query_usage |= (host_data[PROVIDERS] & 0xf8) == 0x80;
    providers &= atomic_get(&local_providers);
    for (int i = 0; i < 3; i++)
      if (!(providers & BIT(i))) memset(host_data + 1 + 6*i, 0, 6);
    k_spin_unlock(&host_lock, key);
    // Dashboard v1 leaves bytes 55..63 unused. Confirm this specific
    // extension in the existing reply; old hosts simply leave it zero.
    BUILD_ASSERT(9 + DASHBOARD_BYTES == 55);
    clock_ack = !memcmp(buf + 55, "T1", 2) && set_host_time(buf + 57);
    int bits = 0;
    for (int i = 0; i < 3; i++) {
      if (!(providers & BIT(i))) continue;
      const uint8_t *r = buf + 10 + 6 * i;
      int state = r[2] ? 3 : r[1] ? 2 : r[0] ? 1 : MIN(r[5], 2);
      bits |= state << (2 * i);
    }
    atomic_set(&agent_bits, bits);
    uint32_t now = k_uptime_get_32();
    atomic_set(&agent_stamp, now);
    atomic_set(&dashboard_stamp, now);
    break;
  }
  case 'A':
    if (buf[8] > 2 || buf[9] > 2 || buf[10] > 2)
      return -EINVAL;
    atomic_set(&agent_bits, buf[8] | (buf[9] << 2) | (buf[10] << 4));
    atomic_set(&agent_stamp, k_uptime_get_32());
    break;
  case 'M':
    screen_mode = false;
    break;
  case 'B':
    if (memcmp(buf + 8, "DOWNLOAD", 8))
      return -EINVAL;
    k_work_reschedule(&download_work, K_MSEC(250));
    break;
  case 'N':
    screen_mode = false;
    break;
  case 'Y': {
    uint32_t req = sys_get_le32(buf + 8);
    if (!(req >> 17) || (req & BIT(31)) || !valid_sleep(req & 0x1ffffu)) return -EINVAL;
    atomic_set(&sleep_request, req);
    break;
  }
  case 'X': {
    extern bool wake_trial_set(bool enable);
    if (buf[8] > 1 || !wake_trial_set(buf[8])) return -EINVAL;
    break;
  }
  case 'J': {
    extern void panel_test(bool enable);
    if (buf[8] > 1 || (buf[8] && atomic_get(&power_mode) != ADAPTIVE)) return -EINVAL;
    panel_test(buf[8] != 0);
    break;
  }
  case 'Q':
    screen_mode = false;
    break;
  case 'W':
    if (!buf[8] || buf[8] > ADAPTIVE) return -EINVAL;
    atomic_set(&power_request, sys_get_le32(buf + 8));
    break;
  case 'U': {
    extern atomic_t menu_request;
    if (buf[8] > 10) return -EINVAL;
    atomic_set(&menu_request, buf[8] == 10 ? 14 : 1 + buf[8]);
    break;
  }
  case 'S': {
    // Older receivers ignore the tag and still return RGB5 with the palette.
    atomic_set(&snapshot_palette, buf[8] != 1 ? 0 : memcmp(buf + 9, "RGB6", 4) ? 1 : 2);
#ifdef CONFIG_SHUNIU_COLOUR
    run_capture = !memcmp(buf + 9, "RGB6R1", 6);
    run_pixel = 0;
#endif
    screen_mode = true;
    offset = 0;
    atomic_set(&snapshot_state, 1);
    break;
  }
  case 'D':
    screen_mode = false;
    break;
  default:
    return -EINVAL;
  }
  return 0;
}
static int control_read(uint8_t *buf, uint16_t len) {
  if (len < 64)
    return -EINVAL;
  memset(buf, 0, 64);
  buf[0] = 7;
#ifdef CONFIG_SHUNIU_GT_MATRIX
  if (query_matrix) {
    extern void gt_matrix_report(unsigned page_no, uint8_t *dst);
    memcpy(buf + 1, "L58S3:m", 7);
    gt_matrix_report(matrix_page, buf + 8);
    return 64;
  }
#endif
  if (query_timer) {
    memcpy(buf + 1, "L58S3:O", 7);
    memcpy(buf + 8, timer_reply, sizeof timer_reply);
  } else if (query_usage) {
    memcpy(buf + 1, "L58S3:H", 7);
    buf[8] = 1;
    buf[9] = atomic_get(&usage_mode);
    buf[10] = atomic_set(&usage_tap, 0);
    buf[11] = 0x80 | atomic_get(&local_providers);
    buf[12] = timer_notice();
    if (clock_ack) memcpy(buf + 13, "T1", 2);
  } else if (query_touch) {
    extern bool gt_config_page(unsigned page, uint8_t *dst);
    memcpy(buf + 1, "L58S3:I", 7);
    buf[8] = query_touch - 1;
    buf[9] = gt_config_page(buf[8], buf + 10);
    extern void gt_counts(uint8_t *dst);
    if (buf[8] == 3) gt_counts(buf + 52);
  } else if (query_sleep) {
    memcpy(buf + 1, "L58S3:N", 7);
    buf[8] = 1;
    sys_put_le32(atomic_get(&adaptive_seconds), buf + 9);
    sys_put_le32(atomic_get(&sleep_receipt), buf + 13);
    extern bool wake_trial_armed(void);
    extern atomic_t trial_stamp[5];
    extern void wake_report(uint8_t *out);
    wake_report(buf + 38);
    buf[17] = 0xa0 | wake_trial_armed();
    for (int j = 0; j < 5; j++) sys_put_le32(atomic_get(&trial_stamp[j]), buf + 18 + 4*j);
  } else if (query_power) {
    memcpy(buf + 1, "L58S3:Q", 7);
    buf[8] = 1;
    buf[14] = ADAPTIVE; // highest supported profile
    buf[15] = atomic_get(&power_mode);
    extern unsigned panel_half_policy(unsigned mode);
    buf[9] = panel_half_policy(buf[15]); // legacy hosts see the actual sleep policy
    buf[10] = atomic_get(&power_ack[0]);
    buf[11] = atomic_get(&power_ack[1]);
    extern unsigned panel_latency(void);
    buf[12] = panel_latency();
    buf[13] = 1; // receipt support
    sys_put_le32(atomic_get(&power_receipt), buf + 28);
    for (int i = 0; i < 2; i++) sys_put_le32(atomic_get(&link_timing[i]), buf + 16 + 4*i);
    extern bool panel_testing(void);
    // Low bits remain the two link flags; high bits mark test support and state.
    extern bool panel_fixed_skip(void);
    buf[24] = panel_links() | (panel_fixed_skip() ? 0x20 : 0) | 0x90 | (atomic_get(&dynamic_half[0]) ? 4 : 0) |
              (atomic_get(&dynamic_half[1]) ? 8 : 0) | (panel_testing() ? 0x40 : 0);
    extern atomic_t connect_ms[2], ready_ms[2], timing_requests[2], timing_rc[2];
    buf[25] = 1;
    extern atomic_t wake_hits, wake_probes;
    buf[26] = atomic_get(&wake_hits);
    buf[27] = atomic_get(&wake_probes);
    for (int i = 0; i < 2; i++) {
      sys_put_le32(atomic_get(&connect_ms[i]), buf + 32 + 16*i);
      sys_put_le32(atomic_get(&ready_ms[i]), buf + 36 + 16*i);
      sys_put_le32(atomic_get(&timing_requests[i]), buf + 40 + 16*i);
      sys_put_le32(atomic_get(&timing_rc[i]), buf + 44 + 16*i);
    }
  } else if (query_pad_stats) {
    if (query_pad_compare) mt_compare(buf, query_quiet);
    else mt_stats(buf);
  } else if (query_latency) {
    lat_report(buf);
  } else if (query_orbit) {
    extern void orbit_report(uint8_t *buf, bool timing);
    memcpy(buf + 1, "L58S3:E", 7);
    orbit_report(buf, orbit_timing_page);
  } else if (perf) {
    extern atomic_t transfer_px, transfer_us, transfer_count;
    memcpy(buf + 1, "L58S3:", 6);
    buf[7] = 'F';
    sys_put_le32(atomic_get(&transfer_px), buf + 8);
    sys_put_le32(atomic_get(&transfer_us), buf + 12);
    sys_put_le32(atomic_get(&transfer_count), buf + 16);
    extern atomic_t lcd_peak_us, lcd_bursts, lcd_replays, lcd_skips, touch_polls;
    buf[20] = 1; // diagnostic extension; legacy clients ignore this tail
    sys_put_le32(atomic_get(&lcd_peak_us), buf + 24);
    sys_put_le32(atomic_get(&lcd_bursts), buf + 28);
    sys_put_le32(atomic_get(&lcd_replays), buf + 32);
    sys_put_le32(atomic_get(&lcd_skips), buf + 36);
    sys_put_le32(atomic_get(&touch_polls), buf + 40);
    extern atomic_t secure_ms[2], discover_ms[2], subscribe_ms[2];
    buf[21] = 1;
    buf[22] = 1;
    extern atomic_t lcd_path;
    buf[23] = atomic_get(&lcd_path);
    extern atomic_t connect_failures[2], last_connect_error[2];
    for (int i = 0; i < 2; i++) {
      unsigned failures = atomic_get(&connect_failures[i]);
      sys_put_le16(failures > 65535 ? 65535 : failures, buf + 56 + 4*i);
      sys_put_le16((uint16_t)atomic_get(&last_connect_error[i]), buf + 58 + 4*i);
    }
    atomic_t *phases[] = {secure_ms, discover_ms, subscribe_ms};
    for (int i = 0; i < 2; i++) for (int j = 0; j < 3; j++) {
      unsigned ms = atomic_get(&phases[j][i]);
      sys_put_le16(ms < 65535 ? ms : 65535, buf + 44 + 6*i + 2*j);
    }
  } else if (metadata) {
    memcpy(buf + 1, "L58S3:", 6);
    sys_put_le32(atomic_get(&link_timing[0]), buf + 56);
    sys_put_le32(atomic_get(&link_timing[1]), buf + 60);
    atomic_t *fields[] = {&records,     &malformed,  &loaded,
                          &load_rc,     &probe_rc,   &store_rc,
                          &usb_retries, &agent_bits, &agent_stamp,
                          &persisted,   &retry_rc,   &saves_retried};
    for (int i = 0; i < ARRAY_SIZE(fields); i++)
      sys_put_le32(atomic_get(fields[i]), buf + 8 + 4 * i);
  } else if (screen_mode) {
    buf[1] = atomic_get(&snapshot_state);
#ifdef CONFIG_SHUNIU_COLOUR
    if (buf[1] == 4 && run_capture) {
      if (run_pixel >= SNAPSHOT_BYTES / 2) return -EINVAL;
      run_pixel = snapshot_runs(buf, snapshot_rgb, run_pixel, SNAPSHOT_BYTES / 2);
    } else if (buf[1] == 4 && offset < SNAPSHOT_PACKETS) {
      sys_put_le16(offset, buf + 2);
      sys_put_le16(SNAPSHOT_PACKETS, buf + 4);
      unsigned pos = 58u * offset++;
      memcpy(buf + 6, snapshot_rgb + pos, MIN(58u, SNAPSHOT_BYTES - pos));
    }
#endif
    if (buf[1] == 2 && offset < snapshot_size) {
      sys_put_le16(offset, buf + 2);
      sys_put_le16(snapshot_size, buf + 4);
      int n = MIN(58, snapshot_size - offset);
      memcpy(buf + 6, snapshot_data + offset, n);
      offset += n;
    }
  } else {
    memcpy(buf + 1, "L58S3:", 6);
    buf[7] = panel_links();
    for (int i = 0; i < 2; i++) {
      buf[8 + i] = panel_battery(BIT(i));
      buf[10 + i] = panel_signal(i);
    }
    sys_put_le32(k_uptime_get_32(), buf + 12);
    extern atomic_t key_sub[2], frames[2], presses_by_side[2];
    extern atomic_t remembered[2];

    atomic_t *fields[] = {
        &radio_init, &scan_stage,    &scan_error,         &link_error,
        &first_drop, &left_attempts, &key_sub[0],         &key_sub[1],
        &frames[0],  &frames[1],     &presses_by_side[0], &presses_by_side[1]};
    for (int i = 0; i < ARRAY_SIZE(fields); i++)
      sys_put_le32(atomic_get(fields[i]), buf + 16 + 4 * i);
    buf[16] = atomic_get(&remembered[0]);
    buf[17] = atomic_get(&remembered[1]);
    sys_put_le16(atomic_get(&radio_init), buf + 18);
  }
  return 64;
}
