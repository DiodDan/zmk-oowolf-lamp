/* Lamp mode gesture: tap the trigger, then press it again and hold.
 * Pure logic, no Zephyr dependency. */
#pragma once
#include <stdbool.h>
#include <stdint.h>

struct oowolf_gesture {
    bool tapping, armed, mode;
    int64_t start, released;
    uint32_t held; /* action indexes whose press was consumed */
    uint16_t tap_ms, double_ms;
};

struct oowolf_gesture_out {
    bool enter, exit;
    int press;   /* action index to start, -1 none */
    int release; /* action index released, -1 none */
};

/* index: -2 trigger key, -1 unrelated key, >= 0 action. enabled: the action may transmit.
 * Returns true when the event must not reach the central half. */
bool oowolf_gesture_key(struct oowolf_gesture *g, int index, bool pressed, int64_t ms,
                        bool enabled, struct oowolf_gesture_out *out);
/* Sleep or lost link: forget a pending tap and leave the mode. */
void oowolf_gesture_reset(struct oowolf_gesture *g, struct oowolf_gesture_out *out);
