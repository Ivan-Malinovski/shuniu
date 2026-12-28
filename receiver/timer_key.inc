#include <drivers/behavior.h>
#include <zmk/behavior.h>
static int timer_pressed(struct zmk_behavior_binding *binding,
                         struct zmk_behavior_binding_event event) {
  focus_control(FT_TOGGLE, 0, NULL);
  atomic_set(&activity, k_uptime_get_32());
  panel_signal_work();
  return ZMK_BEHAVIOR_OPAQUE;
}
static int timer_released(struct zmk_behavior_binding *binding,
                          struct zmk_behavior_binding_event event) {
  return ZMK_BEHAVIOR_OPAQUE;
}
static const struct behavior_driver_api timer_api = {
    .binding_pressed = timer_pressed,
    .binding_released = timer_released,
#if IS_ENABLED(CONFIG_ZMK_BEHAVIOR_METADATA)
    .get_parameter_metadata = zmk_behavior_get_empty_param_metadata,
#endif
};
BEHAVIOR_DT_DEFINE(DT_NODELABEL(shuniu_timer), NULL, NULL, NULL, NULL,
                   POST_KERNEL, CONFIG_KERNEL_INIT_PRIORITY_DEFAULT,
                   &timer_api);
