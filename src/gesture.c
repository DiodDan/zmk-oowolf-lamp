#include "gesture.h"

static void clear(struct oowolf_gesture_out *out) {
    out->enter = out->exit = false;
    out->press = out->release = -1;
}

bool oowolf_gesture_key(struct oowolf_gesture *g, int index, bool pressed, int64_t ms,
                        bool enabled, struct oowolf_gesture_out *out) {
    clear(out);
    if (index == -2) {
        if (pressed) {
            g->mode = g->armed && ms - g->released <= g->double_ms;
            g->start = ms;
            g->tapping = !g->mode;
            g->armed = false;
            out->enter = g->mode;
        } else {
            g->armed = g->tapping && ms - g->start <= g->tap_ms;
            g->released = ms;
            g->tapping = false;
            out->exit = g->mode;
            g->mode = false;
        }
        return false; /* both edges of the trigger always reach the central */
    }
    if (pressed)
        g->tapping = g->armed = false; /* another key between the taps */
    if (index < 0 || index >= 32)
        return false;
    uint32_t bit = 1u << index;
    if (g->held & bit) {
        /* Consume the release of a key pressed in lamp mode, even after leaving it. */
        if (!pressed) {
            g->held &= ~bit;
            out->release = index;
        }
        return true;
    }
    /* Keys pressed before the mode keep their normal release. */
    if (!pressed || !g->mode || !enabled)
        return false;
    g->held |= bit;
    out->press = index;
    return true;
}

void oowolf_gesture_reset(struct oowolf_gesture *g, struct oowolf_gesture_out *out) {
    clear(out);
    g->armed = g->tapping = false;
    out->exit = g->mode;
    g->mode = false;
}
