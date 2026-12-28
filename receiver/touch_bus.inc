// GPIO3 selects the GT911 address during reset. Install the IRQ only after
// address selection and identification. The IRQ only signals the reader.
static bool touch_irq, touch_fast;
static K_SEM_DEFINE(touch_event, 0, 1);
// Keep the GPIO token independent: a key or host command can wake the panel
// without pretending to be a touch. Both semaphores coalesce bursts.
static K_SEM_DEFINE(panel_event, 0, 1);
void panel_signal_work(void) { k_sem_give(&panel_event); }
static struct gpio_callback touch_cb;
static void touch_edge(const struct device *dev, struct gpio_callback *cb, uint32_t pins) {
  k_sem_give(&touch_event);
}
static void touch_listen(void) {
  if (!IS_ENABLED(CONFIG_SHUNIU_TOUCH_IRQ)) return;
  gpio_init_callback(&touch_cb, touch_edge, BIT(3));
  if (gpio_add_callback(bank(3), &touch_cb)) return;
  // Both edges tolerate either GT911 trigger polarity. The event coalesces.
  if (gpio_pin_interrupt_configure(bank(3), 3, GPIO_INT_EDGE_BOTH)) {
    gpio_remove_callback(bank(3), &touch_cb);
    return;
  }
  touch_irq = true;
  k_sem_give(&touch_event);
}
static bool touch_rate(bool fast) {
  if (fast == touch_fast) return true;
  unsigned speed = fast ? I2C_SPEED_FAST : I2C_SPEED_STANDARD;
  if (i2c_configure(bus, I2C_MODE_CONTROLLER | I2C_SPEED_SET(speed))) return false;
  touch_fast = fast;
  return true;
}
static void touch_try_fast(void) {
  if (!IS_ENABLED(CONFIG_SHUNIU_TOUCH_FAST)) return;
  uint8_t id[4];
  if (touch_rate(true) && (read_gt(0x8140, id, sizeof id) || memcmp(id, "911", 3)))
    touch_rate(false);
}
struct touch_info {
  uint32_t stamp, cycles;
  bool forwarded;
#ifdef CONFIG_SHUNIU_PAD_EARLY
  bool hint;
  int8_t early_x, early_y;
#endif
};
#ifdef CONFIG_SHUNIU_TOUCH_IRQ
struct touch_packet {
  struct touch_info info;
  uint8_t raw[41];
};
K_MSGQ_DEFINE(touch_packets, sizeof(struct touch_packet), 24, 4);
static K_MUTEX_DEFINE(touch_bus_lock);
static K_SEM_DEFINE(touch_start, 0, 1);
#else
static bool contact_due(bool active) {
  static uint32_t last;
  uint32_t now = k_uptime_get_32();
  if (touch_irq && k_sem_take(&touch_event, K_NO_WAIT) != 0 && !active && now - last < 40)
    return false;
  last = now;
  return true;
}
#endif
static void panel_wait(unsigned ms) {
#ifdef CONFIG_SHUNIU_TOUCH_IRQ
  if (k_msgq_num_used_get(&touch_packets)) return;
#endif
  k_sem_take(&panel_event, K_MSEC(ms));
}
