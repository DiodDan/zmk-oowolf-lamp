/*
 * &lamp <command>: one lamp command while the key is held, bindable on any
 * key of either half. Global locality: the central forwards press and
 * release to the peripheral, where the radio is. On a half without
 * CONFIG_ZMK_OOWOLF_LAMP it does nothing.
 */
#define DT_DRV_COMPAT oowolf_behavior_lamp

#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/logging/log.h>
#include <drivers/behavior.h>
#include <zmk/behavior.h>
#include <dt-bindings/zmk/oowolf_lamp.h>

LOG_MODULE_REGISTER(oowolf_behavior, CONFIG_ZMK_LOG_LEVEL);

#if DT_HAS_COMPAT_STATUS_OKAY(DT_DRV_COMPAT)

#if IS_ENABLED(CONFIG_ZMK_OOWOLF_LAMP)
int zmk_oowolf_lamp_command(uint8_t command, bool pressed);
#endif

static int lamp_pressed(struct zmk_behavior_binding *binding,
                        struct zmk_behavior_binding_event event) {
#if IS_ENABLED(CONFIG_ZMK_OOWOLF_LAMP)
    zmk_oowolf_lamp_command((uint8_t)binding->param1, true);
#endif
    return ZMK_BEHAVIOR_OPAQUE;
}

static int lamp_released(struct zmk_behavior_binding *binding,
                         struct zmk_behavior_binding_event event) {
#if IS_ENABLED(CONFIG_ZMK_OOWOLF_LAMP)
    zmk_oowolf_lamp_command((uint8_t)binding->param1, false);
#endif
    return ZMK_BEHAVIOR_OPAQUE;
}

static const struct behavior_driver_api lamp_api = {
    .binding_pressed = lamp_pressed,
    .binding_released = lamp_released,
    .locality = BEHAVIOR_LOCALITY_GLOBAL,
#if IS_ENABLED(CONFIG_ZMK_BEHAVIOR_METADATA)
    .get_parameter_metadata = zmk_behavior_get_empty_param_metadata,
#endif
};

#define LAMP_INST(n)                                                                               \
    BEHAVIOR_DT_INST_DEFINE(n, NULL, NULL, NULL, NULL, POST_KERNEL,                                \
                            CONFIG_KERNEL_INIT_PRIORITY_DEFAULT, &lamp_api);

DT_INST_FOREACH_STATUS_OKAY(LAMP_INST)

#endif
