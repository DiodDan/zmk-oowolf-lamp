/*
 * OOWOLF TL03 lamp control for the peripheral half of a split ZMK keyboard.
 *
 * Contexts:
 *  - zmk_oowolf_lamp_key(): ZMK event context, called from split/peripheral.c
 *    before a key position is sent to the central half.
 *  - zmk_oowolf_lamp_radio_slot(): radio ISR, from lll_isr_cleanup() after the
 *    BLE event stopped the radio and before HFCLK is released.
 *  - zmk_oowolf_lamp_busy(): BLE controller ULL, while computing peripheral latency.
 * The single tl03_state is shared between them under irq_lock(). Nothing here
 * touches the display, flash, blocking queues or the heap from the ISR.
 */
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/devicetree.h>
#include <zephyr/init.h>
#include <zephyr/sys/util.h>
#include <zephyr/drivers/timer/nrf_rtc_timer.h>
#include <zephyr/logging/log.h>
#include <nrf.h>

#include <zmk/event_manager.h>
#include <zmk/events/activity_state_changed.h>
#include <zmk/events/split_peripheral_status_changed.h>

#include <dt-bindings/zmk/oowolf_lamp.h>
#include "tl03.h"
#include "tl03_nrf52840.h"
#include "lamp.h"
#include "gesture.h"

LOG_MODULE_REGISTER(oowolf_lamp, CONFIG_ZMK_LOG_LEVEL);

BUILD_ASSERT(CONFIG_BT_MAX_CONN == 1, "zmk-oowolf-lamp expects a single BLE connection");

#define TXP CONFIG_ZMK_OOWOLF_TX_DBM
BUILD_ASSERT((TXP >= 2 && TXP <= 8) || TXP == 0 || TXP == -4 || TXP == -8 || TXP == -12 ||
                 TXP == -16 || TXP == -20 || TXP == -40,
             "CONFIG_ZMK_OOWOLF_TX_DBM is not a TXPOWER value of the nRF52840");

#define LAMP_NODE DT_INST(0, oowolf_tl03_lamp)
#define TRIGGER DT_PROP(LAMP_NODE, trigger_key_position)

#define ACTION_ENTRY(node)                                                                         \
    {                                                                                              \
        .position = DT_PROP(node, key_position),                                                   \
        .command = DT_PROP(node, command),                                                         \
        .key = DT_PROP(node, key_label),                                                           \
    },

#define ACTION_CHECK(node)                                                                         \
    BUILD_ASSERT(DT_PROP(node, command) >= OOWOLF_BRIGHTER &&                                      \
                     DT_PROP(node, command) <= OOWOLF_UNPAIR,                                      \
                 "oowolf,tl03-lamp: command must be one of OOWOLF_*");                              \
    BUILD_ASSERT(IS_ENABLED(CONFIG_ZMK_OOWOLF_SERVICE) ||                                          \
                     (DT_PROP(node, command) != OOWOLF_PAIR &&                                     \
                      DT_PROP(node, command) != OOWOLF_UNPAIR),                                    \
                 "oowolf,tl03-lamp: PAIR/UNPAIR keys need CONFIG_ZMK_OOWOLF_SERVICE=y");

DT_FOREACH_CHILD(LAMP_NODE, ACTION_CHECK)

const struct oowolf_action oowolf_actions[] = {DT_FOREACH_CHILD(LAMP_NODE, ACTION_ENTRY)};
const uint8_t oowolf_action_count = ARRAY_SIZE(oowolf_actions);
BUILD_ASSERT(ARRAY_SIZE(oowolf_actions) >= 1 && ARRAY_SIZE(oowolf_actions) <= 32,
             "oowolf,tl03-lamp needs 1 to 32 actions");

/* Duplicate key positions, including the trigger, fail to compile here with
 * "duplicate case value": one key cannot carry two lamp assignments. */
#define ACTION_CASE(node)                                                                          \
    case DT_PROP(node, key_position):                                                              \
        return DT_NODE_CHILD_IDX(node);
static int action_index(uint32_t position) {
    switch (position) {
    case TRIGGER:
        return -2;
        DT_FOREACH_CHILD(LAMP_NODE, ACTION_CASE)
    default:
        return -1;
    }
}

/* --- time --------------------------------------------------------------- */

/* Microseconds modulo 2^32 from the 64-bit RTC counter; ISR-safe. */
static uint32_t now_us(void) {
    uint64_t ticks = z_nrf_rtc_timer_read();
    BUILD_ASSERT(CONFIG_SYS_CLOCK_HW_CYCLES_PER_SEC == 32768, "expects the 32768 Hz RTC");
    return (uint32_t)((ticks * 15625U) >> 9);
}

/* --- radio state, shared with the ISR ------------------------------------ */

static tl03_state lamp;
static uint8_t active; /* command owning `lamp`, 0 none */
static tl03_packet tx_packet;

static int hexval(char c) {
    if (c >= '0' && c <= '9')
        return c - '0';
    c |= 0x20;
    return (c >= 'a' && c <= 'f') ? c - 'a' + 10 : -1;
}

static bool parse_profile(const char *s, tl03_profile *out) {
    if (strlen(s) != 6)
        return false;
    for (int i = 0; i < 3; i++) {
        int hi = hexval(s[2 * i]), lo = hexval(s[2 * i + 1]);
        if (hi < 0 || lo < 0)
            return false;
        out->id[i] = (uint8_t)(hi << 4 | lo);
    }
    return true;
}

/* A stable identity of this chip, unchanged across builds, resets and power loss. */
static tl03_profile derived_profile(void) {
    uint32_t h = 2166136261u;
    for (int w = 0; w < 2; w++) {
        uint32_t v = NRF_FICR->DEVICEID[w];
        for (int b = 0; b < 4; b++) {
            h ^= (v >> (8 * b)) & 0xff;
            h *= 16777619u;
        }
    }
    /* Byte 2 stays 1 as in the tested lamp family. */
    return (tl03_profile){{(uint8_t)h, (uint8_t)(h >> 8), 1}};
}

static tl03_profile configured_profile(void) {
    tl03_profile p;
    const char *cfg = CONFIG_ZMK_OOWOLF_PROFILE;
    if (cfg[0] && parse_profile(cfg, &p))
        return p;
    if (cfg[0])
        LOG_ERR("CONFIG_ZMK_OOWOLF_PROFILE must be six hex digits, using the chip identity");
    return derived_profile();
}

static void lamp_cancel(void) {
    unsigned int key = irq_lock();
    tl03_cancel(&lamp);
    active = 0;
    irq_unlock(key);
}

static bool lamp_press(uint8_t command) {
    uint32_t now = now_us();
    unsigned int key = irq_lock();
    bool ok = tl03_press(&lamp, (tl03_cmd)command, now);
    if (ok)
        active = command;
    irq_unlock(key);
    return ok;
}

/* Hold commands finish their last group; pairing and unpairing stop at once. */
static void lamp_release(uint8_t command) {
    unsigned int key = irq_lock();
    if (command && command == active)
        tl03_release(&lamp, (tl03_cmd)command, now_us());
    irq_unlock(key);
}

/* &lamp behavior, run on this half for a key of either half. */
int zmk_oowolf_lamp_command(uint8_t command, bool pressed) {
    if (command < OOWOLF_BRIGHTER || command > OOWOLF_UNPAIR)
        return -EINVAL;
    bool service = command == OOWOLF_PAIR || command == OOWOLF_UNPAIR;
    if (service && !IS_ENABLED(CONFIG_ZMK_OOWOLF_SERVICE)) {
        LOG_WRN("pairing disabled, set CONFIG_ZMK_OOWOLF_SERVICE=y");
        return -EPERM;
    }
    bool ok = false;
    if (pressed)
        ok = lamp_press(command);
    else
        lamp_release(command);
#if IS_ENABLED(CONFIG_ZMK_OOWOLF_HINTS)
    oowolf_hints_command(command, pressed, ok);
#else
    ARG_UNUSED(ok);
#endif
    return 0;
}

/* Radio ISR, BLE event finished, radio stopped, HFCLK still on. */
void zmk_oowolf_lamp_radio_slot(void) {
    if (lamp.mode == 0)
        return;
    if (tl03_next(&lamp, now_us(), &tx_packet) &&
        !tl03_transmit_power(&tx_packet, CONFIG_ZMK_OOWOLF_TX_DBM))
        tl03_cancel(&lamp);
}

/* While a command needs slots, attend every BLE event instead of skipping by latency. */
bool zmk_oowolf_lamp_busy(void) { return lamp.mode != 0 && tl03_active(&lamp, now_us()); }

/* --- gesture --------------------------------------------------------------- */

static struct oowolf_gesture g = {
    .tap_ms = CONFIG_ZMK_OOWOLF_TAP_MS,
    .double_ms = CONFIG_ZMK_OOWOLF_DOUBLE_MS,
};

static void apply(const struct oowolf_gesture_out *o) {
    /* Leaving lamp mode finishes the last command. For pairing this is the
     * same as letting go of O/Y: before the special packet it is cancelled. */
    uint8_t finished = o->exit ? active : 0;
    if (finished)
        lamp_release(finished);
    if (o->release >= 0 && oowolf_actions[o->release].command != finished)
        lamp_release(oowolf_actions[o->release].command);
    bool ok = o->press >= 0 && lamp_press(oowolf_actions[o->press].command);
#if IS_ENABLED(CONFIG_ZMK_OOWOLF_HINTS)
    if (o->enter)
        oowolf_hints_mode(true);
    if (o->press >= 0)
        oowolf_hints_command(oowolf_actions[o->press].command, true, ok);
    if (o->release >= 0 && oowolf_actions[o->release].command != finished)
        oowolf_hints_command(oowolf_actions[o->release].command, false, false);
    if (finished)
        oowolf_hints_command(finished, false, false);
    if (o->exit)
        oowolf_hints_mode(false);
#else
    ARG_UNUSED(ok);
    ARG_UNUSED(finished);
#endif
}

/* Called by split/peripheral.c. Returns true when the key event must not reach
 * the central half. */
bool zmk_oowolf_lamp_key(uint32_t position, bool pressed, int64_t timestamp) {
    int index = action_index(position);
    struct oowolf_gesture_out o;
    bool consume = oowolf_gesture_key(&g, index, pressed, timestamp,
                                      index >= 0, &o);
    apply(&o);
    return consume;
}

/* --- cancel on sleep and lost link ----------------------------------------- */

static int lamp_listener(const zmk_event_t *eh) {
    const struct zmk_activity_state_changed *act = as_zmk_activity_state_changed(eh);
    if (act && act->state != ZMK_ACTIVITY_ACTIVE) {
        struct oowolf_gesture_out o;
        lamp_cancel();
        oowolf_gesture_reset(&g, &o);
        apply(&o);
    }
    const struct zmk_split_peripheral_status_changed *st =
        as_zmk_split_peripheral_status_changed(eh);
    if (st && !st->connected)
        lamp_cancel();
    return ZMK_EV_EVENT_BUBBLE;
}

ZMK_LISTENER(oowolf_lamp, lamp_listener);
ZMK_SUBSCRIPTION(oowolf_lamp, zmk_activity_state_changed);
ZMK_SUBSCRIPTION(oowolf_lamp, zmk_split_peripheral_status_changed);

static int oowolf_lamp_init(void) {
    tl03_init(&lamp, configured_profile(), CONFIG_ZMK_OOWOLF_COUNTER_SEED);
    LOG_INF("lamp ready, %d actions, trigger %d", oowolf_action_count, TRIGGER);
    return 0;
}

SYS_INIT(oowolf_lamp_init, APPLICATION, CONFIG_APPLICATION_INIT_PRIORITY);
