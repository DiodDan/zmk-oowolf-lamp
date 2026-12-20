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

#define IS_SERVICE(node)                                                                           \
    (DT_PROP(node, command) == OOWOLF_PAIR || DT_PROP(node, command) == OOWOLF_UNPAIR)

#define ACTION_ENTRY(node)                                                                         \
    {                                                                                              \
        .position = DT_PROP(node, key_position),                                                   \
        .command = DT_PROP(node, command),                                                         \
        .profile = DT_PROP(node, profile),                                                         \
        .enabled = !IS_SERVICE(node) || IS_ENABLED(CONFIG_ZMK_OOWOLF_SERVICE),                     \
        .key = DT_PROP(node, key_label),                                                           \
        .hint = DT_PROP_OR(node, hint, NULL),                                                      \
    },

#define ACTION_CHECK(node)                                                                         \
    BUILD_ASSERT(DT_PROP(node, command) >= OOWOLF_BRIGHTER &&                                      \
                     DT_PROP(node, command) <= OOWOLF_UNPAIR,                                      \
                 "oowolf,tl03-lamp: unknown command");                                             \
    BUILD_ASSERT(DT_PROP(node, profile) == 0 || DT_PROP(node, profile) == 1,                       \
                 "oowolf,tl03-lamp: profile must be OOWOLF_PROFILE_A or OOWOLF_PROFILE_B");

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
static tl03_profile profiles[2];
static int active = -1; /* action index owning `lamp`, -1 none */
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
static tl03_profile derived_profile(uint8_t salt) {
    uint32_t h = 2166136261u ^ salt;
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

static void setup_profiles(void) {
    const char *cfg[2] = {CONFIG_ZMK_OOWOLF_PROFILE_A, CONFIG_ZMK_OOWOLF_PROFILE_B};
    for (int p = 0; p < 2; p++) {
        if (cfg[p][0] && parse_profile(cfg[p], &profiles[p]))
            continue;
        if (cfg[p][0])
            LOG_ERR("CONFIG_ZMK_OOWOLF_PROFILE_%c must be six hex digits, using derived id",
                    'A' + p);
        profiles[p] = derived_profile('A' + p);
    }
    if (!memcmp(&profiles[0], &profiles[1], sizeof(profiles[0])))
        profiles[1].id[0] ^= 0x5a;
}

static void lamp_cancel(void) {
    unsigned int key = irq_lock();
    tl03_cancel(&lamp);
    active = -1;
    irq_unlock(key);
}

static bool lamp_press(int index) {
    const struct oowolf_action *a = &oowolf_actions[index];
    uint32_t now = now_us();
    unsigned int key = irq_lock();
    if (memcmp(&lamp.profile, &profiles[a->profile], sizeof(lamp.profile))) {
        /* One shared counter as in v9; switch profile only between commands. */
        tl03_cancel(&lamp);
        lamp.profile = profiles[a->profile];
        lamp.prev = 0;
    }
    bool ok = tl03_press(&lamp, (tl03_cmd)a->command, now);
    if (ok)
        active = index;
    irq_unlock(key);
    return ok;
}

static void lamp_release(int index) {
    unsigned int key = irq_lock();
    if (index == active)
        tl03_release(&lamp, (tl03_cmd)oowolf_actions[index].command, now_us());
    irq_unlock(key);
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
    if (o->exit && active >= 0)
        lamp_release(active); /* finish the last group, or cancel a service command */
    if (o->release >= 0)
        lamp_release(o->release);
    bool ok = o->press >= 0 && lamp_press(o->press);
#if IS_ENABLED(CONFIG_ZMK_OOWOLF_HINTS)
    if (o->enter)
        oowolf_hints_mode(true);
    if (o->press >= 0)
        oowolf_hints_action(o->press, true, ok);
    if (o->release >= 0)
        oowolf_hints_action(o->release, false, false);
    if (o->exit)
        oowolf_hints_mode(false);
#else
    ARG_UNUSED(ok);
#endif
}

/* Called by split/peripheral.c. Returns true when the key event must not reach
 * the central half. */
bool zmk_oowolf_lamp_key(uint32_t position, bool pressed, int64_t timestamp) {
    int index = action_index(position);
    struct oowolf_gesture_out o;
    bool consume = oowolf_gesture_key(&g, index, pressed, timestamp,
                                      index >= 0 && oowolf_actions[index].enabled, &o);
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
    setup_profiles();
    tl03_init(&lamp, profiles[0], CONFIG_ZMK_OOWOLF_COUNTER_SEED);
    LOG_INF("lamp ready, %d actions, trigger %d", oowolf_action_count, TRIGGER);
    return 0;
}

SYS_INIT(oowolf_lamp_init, APPLICATION, CONFIG_APPLICATION_INIT_PRIORITY);
